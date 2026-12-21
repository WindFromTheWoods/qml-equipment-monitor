#include "app/DeviceFleet.h"

#include "infrastructure/TransportFactory.h"

#include <QDebug>

#include <algorithm>
#include <utility>

namespace equipment {

/** @brief Owns one device pipeline in dependency order for safe reverse destruction. */
struct DeviceFleet::Session {
    /** @brief Outlives the service that borrows it. */
    std::unique_ptr<IDeviceTransport> transport;
    /** @brief Coordinates persistence and alarm evaluation for this device. */
    MonitoringService service;
    /** @brief Exposes the session to the dashboard until the device is removed. */
    TelemetryViewModel viewModel;

    /** @brief Binds the owned transport and shared storage to this device. */
    Session(std::unique_ptr<IDeviceTransport> source, const DeviceConfig &config,
            const AlarmRule &rule, IAlarmRuleRepository &rules,
            ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms)
        : transport(std::move(source))
        , service(transport.get(), writer, history, alarms, config, rule, &rules)
        , viewModel(&service)
    {
    }
};

DeviceFleet::DeviceFleet(
    ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms)
    : m_writer(writer)
    , m_history(history)
    , m_alarms(alarms)
{
}

bool DeviceFleet::loadConfiguration(
    IDeviceRepository &catalog, IAlarmRuleRepository &rules, QString &error)
{
    if (m_catalog) {
        error = QStringLiteral("Device sessions already initialized.");
        return false;
    }
    const auto configs = catalog.devices(&error);
    if (!error.isEmpty()) {
        return false;
    }

    std::vector<std::unique_ptr<Session>> sessions;
    for (const auto &device : configs) {
        auto transport = TransportFactory::create(device);
        if (!transport) {
            qWarning() << "Unsupported transport for" << device.name;
            continue;
        }
        const auto metric = QStringLiteral("temperature");
        const auto rule = rules.rule(device.id, metric, &error);
        if (!error.isEmpty()) {
            return false;
        }
        // A missing rule must not silently enable alarms on the next launch.
        const AlarmRule inactive{.metricKey = metric, .threshold = 80.0, .enabled = false};
        sessions.push_back(std::make_unique<Session>(
            std::move(transport), device, rule.value_or(inactive), rules,
            m_writer, m_history, m_alarms));
    }
    m_catalog = &catalog;
    m_sessions.swap(sessions);
    return true;
}

bool DeviceFleet::removeDevice(const QUuid &id, QString &error)
{
    const auto it = std::find_if(m_sessions.begin(), m_sessions.end(), [&](const auto &session) {
        return session->service.deviceId() == id;
    });
    if (it == m_sessions.end()) {
        error = QStringLiteral("Unknown device: %1").arg(id.toString());
        return false;
    }
    if (!m_catalog->remove(id, &error)) {
        return false;
    }

    // Finish updating the fleet before QObject::destroyed notifies the list model.
    auto removed = std::move(*it);
    m_sessions.erase(it);
    removed->service.stop();
    return true;
}

DeviceFleet::~DeviceFleet()
{
    stop();
}

void DeviceFleet::stop()
{
    for (const auto &session : m_sessions) {
        session->service.stop();
    }
}

QList<TelemetryViewModel *> DeviceFleet::devices() const
{
    QList<TelemetryViewModel *> result;
    for (const auto &session : m_sessions) {
        result.append(&session->viewModel);
    }
    return result;
}

void DeviceFleet::restoreHistory()
{
    for (const auto &session : m_sessions) {
        if (!session->service.restoreHistory()) {
            qWarning().noquote() << session->viewModel.deviceName()
                                 << session->viewModel.persistenceErrorMessage();
        }
    }
}

void DeviceFleet::start()
{
    for (const auto &session : m_sessions) {
        session->service.start();
    }
}

} // namespace equipment
