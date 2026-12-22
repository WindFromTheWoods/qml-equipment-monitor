/**
 * @file MonitoringService.cpp
 * @brief Implements monitoring use-case coordination and persistence.
 */

#include "application/MonitoringService.h"

#include "domain/MetricCatalog.h"

#include <QtGlobal>
#include <cmath>

#include <utility>

namespace equipment {

MonitoringService::MonitoringService(
    IDeviceTransport *transport,
    ITelemetryWriter *telemetryWriter,
    ITelemetryRepository *telemetryRepository,
    IAlarmRepository *alarmRepository,
    DeviceConfig config,
    AlarmRule alarmRule,
    IAlarmRuleRepository *rules,
    QObject *parent)
    : MonitoringService(transport, telemetryWriter, telemetryRepository, alarmRepository,
                        std::move(config), QList<AlarmRule>{alarmRule}, rules, parent)
{
}

MonitoringService::MonitoringService(
    IDeviceTransport *transport, ITelemetryWriter *telemetryWriter,
    ITelemetryRepository *telemetryRepository, IAlarmRepository *alarmRepository,
    DeviceConfig config, const QList<AlarmRule> &initialRules,
    IAlarmRuleRepository *rules, QObject *parent)
    : QObject(parent)
    , m_transport(transport)
    , m_telemetryWriter(telemetryWriter)
    , m_telemetryRepository(telemetryRepository)
    , m_alarmRepository(alarmRepository)
    , m_rules(rules)
    , m_device{std::move(config), {}}
    , m_primary(initialRules.size() != 1 ? QStringLiteral("temperature") : initialRules.first().metricKey)
{
    Q_ASSERT(m_transport != nullptr);
    Q_ASSERT(m_telemetryWriter != nullptr);
    Q_ASSERT(m_telemetryRepository != nullptr);
    Q_ASSERT(m_alarmRepository != nullptr);
    Q_ASSERT(!deviceId().isNull());

    for (const auto &metric : metricCatalog()) {
        auto &rule = m_channels[metric.key].rule;
        rule.metricKey = metric.key;
        rule.enabled = false;
        if (metric.key == "temperature")
            rule.threshold = 80.0;
    }
    for (const auto &rule : initialRules)
        m_channels[rule.metricKey].rule = rule;

    bindTransport();
    connect(m_telemetryWriter, &ITelemetryWriter::persistenceError,
            this, &MonitoringService::persistenceError);
    connect(m_telemetryWriter, &ITelemetryWriter::alarmPersisted,
            this, &MonitoringService::onAlarmPersisted);
}

void MonitoringService::bindTransport()
{
    connect(
        m_transport,
        &IDeviceTransport::telemetryReceived,
        this,
        &MonitoringService::onTelemetryReceived);
    connect(
        m_transport,
        &IDeviceTransport::statusChanged,
        this,
        &MonitoringService::onDeviceStatusChanged);
    connect(m_transport, &IDeviceTransport::brokerStatusChanged, this, [this](BrokerStatus state) {
        if (m_device.state.broker != state) {
            m_device.state.broker = state;
            emit connectionChanged();
        }
    });
}

void MonitoringService::reconfigure(const DeviceConfig &config, IDeviceTransport *transport)
{
    Q_ASSERT(transport && config.id == deviceId());
    const bool resume = config.enabled && m_device.state.monitoringActive;
    if (!config.enabled || transport != m_transport) {
        stop();
    }
    if (transport != m_transport) {
        m_transport->disconnect(this);
        m_transport = transport;
        bindTransport();
    }
    m_device.config = config;
    emit configurationChanged();
    if (resume) {
        start();
    }
}

const Device &MonitoringService::device() const noexcept
{
    return m_device;
}

QUuid MonitoringService::deviceId() const
{
    return m_device.config.id;
}

DeviceStatus MonitoringService::status() const noexcept
{
    return m_device.state.status;
}

const MonitoringService::Channel *MonitoringService::channel(const QString &key) const
{
    const auto it = m_channels.constFind(key.isEmpty() ? m_primary : key);
    return it == m_channels.cend() ? nullptr : &it.value();
}

AlarmRule MonitoringService::alarmRule(const QString &key) const
{
    const auto *state = channel(key);
    return state ? state->rule : AlarmRule{.metricKey = key, .enabled = false};
}

bool MonitoringService::alarmConditionMet(const QString &key) const
{
    const auto *state = channel(key);
    return state && state->latest && m_alarmEngine.matches(*state->latest, state->rule)
        && (state->rule.delayMs == 0 || (state->violationSince.isValid()
            && state->violationSince.msecsTo(state->latest->timestamp) >= state->rule.delayMs));
}

const std::optional<TelemetrySample> &MonitoringService::lastSample(const QString &key) const
{
    static const std::optional<TelemetrySample> none;
    const auto *state = channel(key);
    return state ? state->latest : none;
}

QList<TelemetrySample> MonitoringService::recentSamples(const QString &key) const
{
    const auto *state = channel(key);
    return state ? state->samples : QList<TelemetrySample>{};
}

qint64 MonitoringService::sampleCount(const QString &key) const
{
    const auto *state = channel(key);
    return state ? state->count : 0;
}

const std::optional<Alarm> &MonitoringService::currentAlarm(const QString &key) const
{
    const auto *state = channel(key);
    static const std::optional<Alarm> none;
    return state ? state->alarm : none;
}

bool MonitoringService::anyAlarmActive() const
{
    for (const auto &state : m_channels) {
        if (state.alarm)
            return true;
    }
    return false;
}

bool MonitoringService::restoreHistory(qsizetype maximumSamples)
{
    // Stage reads before publishing so a failed query cannot partially replace live state.
    QMap<QString, Channel> restored;
    for (auto it = m_channels.cbegin(); it != m_channels.cend(); ++it)
        restored[it.key()].rule = it->rule;
    const auto capacity = qMax<qsizetype>(1, maximumSamples);
    QString error;
    for (auto it = restored.begin(); it != restored.end(); ++it) {
        auto &state = it.value();
        state.samples = m_telemetryRepository->recentSamples(deviceId(), it.key(), capacity, &error);
        if (!state.samples.isEmpty())
            state.latest = state.samples.last();
        if (error.isEmpty())
            state.count = m_telemetryRepository->sampleCount(deviceId(), it.key(), &error);
        if (error.isEmpty())
            state.alarm = m_alarmRepository->activeAlarm(deviceId(), it.key(), &error);
        if (!error.isEmpty()) {
            emit persistenceError(error);
            return false;
        }
    }
    // Preserve references held by readers of currentAlarm() and lastSample().
    for (auto it = restored.begin(); it != restored.end(); ++it)
        m_channels[it.key()] = std::move(it.value());
    m_capacity = capacity;
    for (const auto &key : metricKeys())
        emit metricHistoryRestored(key);
    emit historyRestored(recentSamples(m_primary), sampleCount(m_primary));
    emit alarmChanged();
    return true;
}

void MonitoringService::start()
{
    if (m_device.config.enabled && !m_device.state.monitoringActive) {
        m_device.state.monitoringActive = true;
        m_transport->start();
        emit connectionChanged();
    }
}

void MonitoringService::stop()
{
    if (m_device.state.monitoringActive) {
        m_device.state.monitoringActive = false;
        resetPending();
        m_transport->stop();
        emit connectionChanged();
    }
}

bool MonitoringService::setAlarmRule(const AlarmRule &alarmRule)
{
    const auto &key = alarmRule.metricKey;
    if (key.trimmed().isEmpty() || !std::isfinite(alarmRule.threshold)
        || !std::isfinite(alarmRule.hysteresis) || alarmRule.hysteresis < 0 || alarmRule.delayMs < 0)
        return false;
    const auto *existing = channel(key);
    if (existing && existing->rule.operation == alarmRule.operation
        && existing->rule.threshold == alarmRule.threshold
        && existing->rule.severity == alarmRule.severity
        && existing->rule.hysteresis == alarmRule.hysteresis
        && existing->rule.delayMs == alarmRule.delayMs
        && existing->rule.enabled == alarmRule.enabled)
        return true;

    QString error;
    if (m_rules && !m_rules->save(deviceId(), alarmRule, &error)) {
        emit persistenceError(error);
        return false;
    }

    m_channels[key].rule = alarmRule;
    m_channels[key].violationSince = {};
    emit alarmRuleChanged();
    if (const auto sample = lastSample(key))
        evaluateAlarm(*sample, true);
    else if (!alarmRule.enabled && currentAlarm(key))
        m_telemetryWriter->enqueueAlarm(AlarmWrite{deviceId(), key, std::nullopt, {}, QDateTime::currentDateTimeUtc()});
    return true;
}

void MonitoringService::acknowledgeAlarm(const QString &key)
{
    const auto alarm = currentAlarm(key);
    if (alarm && alarm->state == AlarmState::Active)
        m_telemetryWriter->enqueueAlarm(
            AlarmWrite{deviceId(), alarm->metricKey, std::nullopt, alarm->id, QDateTime::currentDateTimeUtc()});
}

void MonitoringService::onTelemetryReceived(const TelemetrySample &sample)
{
    if (!m_device.config.enabled || sample.deviceId != deviceId()
        || sample.metricKey.trimmed().isEmpty() || !std::isfinite(sample.value)) {
        return;
    }

    m_device.state.lastSeen = QDateTime::currentDateTimeUtc();
    emit lastSeenChanged();
    m_telemetryWriter->enqueue(sample);

    auto &state = m_channels[sample.metricKey];
    if (state.rule.metricKey.isEmpty())
        state.rule = AlarmRule{.metricKey = sample.metricKey, .enabled = false};
    state.latest = sample;
    state.samples.append(sample);
    if (state.samples.size() > m_capacity)
        state.samples.removeFirst();
    ++state.count;
    if (state.rule.enabled || state.alarm)
        evaluateAlarm(sample);
    emit sampleAccepted(sample);
}

void MonitoringService::onDeviceStatusChanged(DeviceStatus status)
{
    if (!m_device.config.enabled || m_device.state.status == status) {
        return;
    }

    if (status != DeviceStatus::Online)
        resetPending();
    m_device.state.status = status;
    emit statusChanged(status);
}

void MonitoringService::resetPending()
{
    for (auto &state : m_channels)
        state.violationSince = {};
}

void MonitoringService::evaluateAlarm(const TelemetrySample &sample, bool ruleEdited)
{
    auto &state = m_channels[sample.metricKey];
    const auto &rule = state.rule;
    const auto time = ruleEdited ? QDateTime::currentDateTimeUtc() : sample.timestamp;
    auto evaluation = m_alarmEngine.evaluate(sample, rule);
    if (!evaluation) {
        state.violationSince = {};
        // No write inside the dead band. An earlier raise may still be queued.
        if (!m_alarmEngine.clears(sample, rule))
            return;
    } else {
        if (rule.delayMs > 0) {
            // A settings change cannot turn old samples into a sustained violation.
            if (ruleEdited || !time.isValid())
                return;
            if (!state.violationSince.isValid() || time < state.violationSince)
                state.violationSince = time;
            if (state.violationSince.msecsTo(time) < rule.delayMs)
                return;
        }
        evaluation->raisedAt = time;
    }
    m_telemetryWriter->enqueueAlarm(
        AlarmWrite{deviceId(), sample.metricKey, evaluation, {}, time});
}

void MonitoringService::onAlarmPersisted(const Alarm &alarm)
{
    if (alarm.deviceId != deviceId() || !m_channels.contains(alarm.metricKey))
        return;

    auto &current = m_channels[alarm.metricKey].alarm;
    if (alarm.state == AlarmState::Resolved)
        current.reset();
    else
        current = alarm;
    emit alarmChanged();
}

} // namespace equipment
