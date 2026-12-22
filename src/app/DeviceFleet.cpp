#include "app/DeviceFleet.h"

#include "infrastructure/TransportFactory.h"

#include <QDebug>

#include <algorithm>
#include <utility>

namespace equipment {

/** @brief Owns one device pipeline in dependency order for safe reverse destruction. */
struct DeviceFleet::Session {
    QByteArray password; ///< Runtime only. Never sent to a repository.
    std::unique_ptr<IDeviceTransport> transport; ///< Sole owner of the source.
    /** @brief Credentials cannot follow a change of endpoint or login. */
    bool sameSource(const DeviceConfig &config) const
    {
        const auto &current = service.device().config;
        return config.transportType == current.transportType && config.mqtt == current.mqtt;
    }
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
    m_rules = &rules;
    m_sessions.swap(sessions);
    return true;
}

DeviceFleet::Session *DeviceFleet::findSession(const QUuid &id) const
{
    for (const auto &session : m_sessions) {
        if (session->service.deviceId() == id) {
            return session.get();
        }
    }
    return nullptr;
}

std::optional<DeviceConfig> DeviceFleet::configuration(const QUuid &id) const
{
    if (const auto *session = findSession(id)) {
        return session->service.device().config;
    }
    return std::nullopt;
}

std::unique_ptr<IDeviceTransport> DeviceFleet::probe(
    const DeviceConfig &config, const std::optional<QByteArray> &password) const
{
    const auto *session = findSession(config.id);
    return TransportFactory::create(config, password.value_or(
        session && session->sameSource(config) ? session->password : QByteArray{}));
}

bool DeviceFleet::addDevice(const DeviceConfig &config, QString &error, const QByteArray &password)
{
    if (!m_catalog || config.id.isNull()) {
        error = QStringLiteral("A valid device UUID and an initialized catalog are required.");
        return false;
    }
    const auto catalog = m_catalog->devices(&error);
    if (!error.isEmpty()) {
        return false;
    }
    if (std::any_of(catalog.begin(), catalog.end(), [&](const auto &d) { return d.id == config.id; })) {
        error = QStringLiteral("This UUID is already registered.");
        return false;
    }
    auto source = TransportFactory::create(config, password);
    if (!source) {
        error = QStringLiteral("Transport unavailable in this build.");
        return false;
    }
    const AlarmRule rule{.metricKey = QStringLiteral("temperature"), .threshold = 80.0, .enabled = false};
    auto session = std::make_unique<Session>(std::move(source), config, rule, *m_rules,
                                             m_writer, m_history, m_alarms);
    session->password = password;
    if (!session->service.restoreHistory()) {
        error = session->viewModel.persistenceErrorMessage();
        return false;
    }
    if (!m_catalog->save(config, &error)) {
        return false;
    }
    m_sessions.push_back(std::move(session));
    if (m_started) {
        m_sessions.back()->service.start();
    }
    return true;
}

bool DeviceFleet::updateDevice(const DeviceConfig &config, QString &error,
                               const std::optional<QByteArray> &password)
{
    auto *session = findSession(config.id);
    if (!session) {
        error = QStringLiteral("Unknown device.");
        return false;
    }
    std::unique_ptr<IDeviceTransport> replacement;
    if (!session->sameSource(config) || (password && *password != session->password)) {
        replacement = probe(config, password);
        if (!replacement) {
            error = QStringLiteral("Transport unavailable in this build.");
            return false;
        }
    }
    if (!m_catalog->save(config, &error)) {
        return false;
    }
    if (replacement) {
        session->password = password.value_or(QByteArray{});
        session->transport.swap(replacement);
    }
    const bool newlyEnabled = config.enabled && !session->service.device().config.enabled;
    session->service.reconfigure(config, session->transport.get());
    if (m_started && newlyEnabled) {
        session->service.start();
    }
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
    // A subsequent registration can immediately recover the last pending samples.
    if (!m_writer->flush(&error) || !m_catalog->remove(id, &error)) {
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
    m_started = false;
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
    m_started = true;
    for (const auto &session : m_sessions) {
        session->service.start();
    }
}

} // namespace equipment
