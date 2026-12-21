#include "app/DeviceManager.h"

#include "infrastructure/TransportFactory.h"
#include "presentation/DeviceListModel.h"

#include <QPointer>
#include <QUrl>

namespace equipment {
namespace {

QString parseDraft(const QVariantMap &fields, const QString &password, DeviceConfig &config)
{
    config.id = QUuid(fields.value("uuid").toString().trimmed());
    if (config.id.isNull()) {
        return QStringLiteral("Enter a valid, non-zero device UUID.");
    }
    config.name = fields.value("name").toString().trimmed();
    config.type = fields.value("category").toString().trimmed();
    config.description = fields.value("description").toString().trimmed();
    config.enabled = fields.value("enabled", true).toBool();
    const auto transport = fields.value("transport").toString();
    if (transport == "Simulator") {
        return {};
    }
    if (transport != "MQTT" || !TransportFactory::mqttAvailable()) {
        return QStringLiteral("MQTT is unavailable in this build.");
    }
    config.transportType = TransportType::MQTT;
    const auto host = fields.value("host").toString().trimmed();
    QUrl address;
    address.setHost(host, QUrl::StrictMode);
    if (!address.isValid() || address.host().isEmpty() || host.contains('@') || host.contains('/')) {
        return QStringLiteral("Enter a broker hostname or IP address without a scheme, login or port.");
    }
    const int port = fields.value("port").toString().toInt();
    if (port < 1 || port > 65535) {
        return QStringLiteral("Port must be between 1 and 65535.");
    }
    const auto user = fields.value("username").toString().trimmed();
    if ((!password.isEmpty() && user.isEmpty()) || user.contains(QChar::Null)
        || password.contains(QChar::Null)) {
        return QStringLiteral("Enter a valid username for password authentication.");
    }
    config.mqtt = {address.host(QUrl::EncodeUnicode), static_cast<quint16>(port), user};
    return {};
}

// A blank password on edit preserves credentials only for the same endpoint and user.
std::optional<QByteArray> credential(const QVariantMap &fields, const QString &password)
{
    if (fields.value("transport") != "MQTT" || fields.value("clearPassword").toBool()) {
        return QByteArray{};
    }
    return password.isEmpty() ? std::nullopt : std::optional{password.toUtf8()};
}

} // namespace

DeviceManager::DeviceManager(DeviceFleet &fleet, DeviceListModel &model)
    : m_fleet(fleet), m_model(model)
{
}

bool DeviceManager::mqttAvailable() const
{
    return TransportFactory::mqttAvailable();
}

QVariantMap DeviceManager::draft(const QString &id) const
{
    DeviceConfig config;
    if (id.isEmpty()) {
        config.id = QUuid::createUuid();
        config.type = QStringLiteral("Sensor");
    } else {
        const auto existing = m_fleet.configuration(QUuid(id));
        if (!existing) {
            return {};
        }
        config = *existing;
    }
    const bool defaults = config.mqtt.host.isEmpty();
    return {{"uuid", config.id.toString(QUuid::WithoutBraces)}, {"name", config.name},
            {"category", config.type}, {"description", config.description},
            {"transport", config.transportName()}, {"enabled", config.enabled},
            {"host", defaults ? qEnvironmentVariable("EQUIPMENT_MQTT_HOST", "127.0.0.1") : config.mqtt.host},
            {"port", defaults ? qEnvironmentVariable("EQUIPMENT_MQTT_PORT", "1883") : QString::number(config.mqtt.port)},
            {"username", config.mqtt.username}};
}

QString DeviceManager::save(const QString &originalId, const QVariantMap &fields,
                            const QString &password)
{
    cancelTest();
    DeviceConfig config;
    auto error = parseDraft(fields, password, config);
    if (!error.isEmpty()) {
        return error;
    }
    if (config.name.isEmpty() || config.type.isEmpty()) {
        return QStringLiteral("Device name and equipment type are required.");
    }
    const auto secret = credential(fields, password);
    if (originalId.isEmpty()) {
        if (m_fleet.addDevice(config, error, secret.value_or(QByteArray{}))) {
            const auto row = m_model.rowCount();
            if (!m_model.insertDevice(row, m_fleet.devices().last())) {
                return QStringLiteral("Saved, but the dashboard could not display this device.");
            }
            m_model.setCurrentIndex(row);
        }
    } else if (QUuid(originalId) != config.id) {
        return QStringLiteral("Device UUID cannot be changed.");
    } else {
        if (!m_fleet.updateDevice(config, error, secret) && error.isEmpty()) {
            return QStringLiteral("Could not update device.");
        }
    }
    return error;
}

QString DeviceManager::remove(const QString &id)
{
    cancelTest();
    QString error;
    if (!m_fleet.removeDevice(QUuid(id), error)) {
        return error;
    }
    return {};
}

void DeviceManager::cancelTest()
{
    if (m_probe) {
        m_probe->disconnect(this);
        m_probe->stop();
        m_probe.reset();
    }
}

void DeviceManager::testConnection(const QVariantMap &fields, const QString &password)
{
    cancelTest();
    DeviceConfig config;
    const auto error = parseDraft(fields, password, config);
    if (!error.isEmpty()) {
        emit testFinished(false, error);
        return;
    }
    m_probe = m_fleet.probe(config, credential(fields, password));
    if (!m_probe) {
        emit testFinished(false, QStringLiteral("Transport unavailable."));
        return;
    }
    const QPointer<IDeviceTransport> probe(m_probe.get());
    const auto finish = [this, probe](bool success, const QString &message) {
        if (probe && probe == m_probe.get()) {
            cancelTest();
            emit testFinished(success, message);
        }
    };
    connect(m_probe.get(), &IDeviceTransport::statusChanged, this, [finish](DeviceStatus state) {
        if (state == DeviceStatus::Error || state == DeviceStatus::Reconnecting) {
            finish(false, QStringLiteral("Connection failed. Check broker, credentials and topic access."));
        }
    }, Qt::QueuedConnection);
    connect(m_probe.get(), &IDeviceTransport::brokerStatusChanged, this, [finish](BrokerStatus state) {
        if (state == BrokerStatus::Subscribed) {
            finish(true, QStringLiteral("Broker connected. Both subscriptions accepted. Device activity is unverified."));
        }
    }, Qt::QueuedConnection);
    connect(m_probe.get(), &IDeviceTransport::telemetryReceived, this, [finish](const TelemetrySample &) {
        finish(true, QStringLiteral("Test measurement received."));
    }, Qt::QueuedConnection);
    m_probe->start();
}

} // namespace equipment
