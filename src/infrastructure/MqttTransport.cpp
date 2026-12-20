#include "infrastructure/MqttTransport.h"

#include <QtMqtt/QMqttClient>
#include <QtMqtt/QMqttSubscription>

#include <cmath>

namespace equipment {

MqttTransport::MqttTransport(QUuid deviceId)
    : m_deviceId(deviceId)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { finish(DeviceStatus::Error); });
}

void MqttTransport::start()
{
    if (m_client) {
        return;
    }

    const auto host = qEnvironmentVariable("EQUIPMENT_MQTT_HOST", QStringLiteral("127.0.0.1"));
    const auto port = qEnvironmentVariable("EQUIPMENT_MQTT_PORT", QStringLiteral("1883")).toUShort();
    if (host.trimmed().isEmpty() || !port) {
        finish(DeviceStatus::Error);
        return;
    }

    m_client = new QMqttClient(this);
    m_client->setHostname(host);
    m_client->setPort(port);
    m_client->setProtocolVersion(QMqttClient::MQTT_3_1_1);
    connect(m_client, &QMqttClient::connected, this, &MqttTransport::subscribe);
    connect(m_client, &QMqttClient::disconnected, this, [this] { finish(DeviceStatus::Error); });
    connect(m_client, &QMqttClient::errorChanged, this, [this](QMqttClient::ClientError error) {
        if (error != QMqttClient::NoError) {
            finish(DeviceStatus::Error);
        }
    });
    m_timeout.start(10000);
    m_status = DeviceStatus::Connecting;
    emit statusChanged(m_status);
    if (m_client) {
        m_client->connectToHost();
    }
}

void MqttTransport::subscribe()
{
    const auto topic = QStringLiteral("equipment/%1/temperature")
                           .arg(m_deviceId.toString(QUuid::WithoutBraces));
    auto *subscription = m_client->subscribe(QMqttTopicFilter(topic));
    if (!subscription) {
        finish(DeviceStatus::Error);
        return;
    }
    m_subscriptionState = connect(subscription, &QMqttSubscription::stateChanged, this,
            [this](QMqttSubscription::SubscriptionState state) {
        if (state == QMqttSubscription::Subscribed) {
            m_timeout.stop();
            m_status = DeviceStatus::Online;
            emit statusChanged(m_status);
        } else if (state == QMqttSubscription::Error || state == QMqttSubscription::Unsubscribed) {
            finish(DeviceStatus::Error);
        }
    });
    connect(m_client, &QMqttClient::messageReceived, this,
            [this, topic](const QByteArray &payload, const QMqttTopicName &name) {
        if (m_status != DeviceStatus::Online || name.name() != topic) {
            return;
        }
        bool ok = false;
        const double value = payload.toDouble(&ok);
        if (ok && std::isfinite(value)) {
            emit telemetryReceived(TelemetrySample{
                .deviceId = m_deviceId,
                .metricKey = QStringLiteral("temperature"),
                .value = value,
                .unit = QStringLiteral("\u00b0C"),
                .timestamp = QDateTime::currentDateTimeUtc(),
            });
        }
    });
}

void MqttTransport::stop()
{
    finish(DeviceStatus::Offline);
}

void MqttTransport::finish(DeviceStatus status)
{
    m_timeout.stop();
    if (m_client) {
        m_client->disconnect(this);
        disconnect(m_subscriptionState);
        if (status == DeviceStatus::Offline) {
            m_client->disconnectFromHost();
        }
        m_client->deleteLater();
        m_client = nullptr;
    }
    if (m_status != status) {
        m_status = status;
        emit statusChanged(status);
    }
}

} // namespace equipment
