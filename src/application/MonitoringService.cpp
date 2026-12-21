/**
 * @file MonitoringService.cpp
 * @brief Implements monitoring use-case coordination and persistence.
 */

#include "application/MonitoringService.h"

#include <QtGlobal>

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
    : QObject(parent)
    , m_transport(transport)
    , m_telemetryWriter(telemetryWriter)
    , m_telemetryRepository(telemetryRepository)
    , m_alarmRepository(alarmRepository)
    , m_rules(rules)
    , m_device{std::move(config), {}}
    , m_alarmRule(std::move(alarmRule))
{
    Q_ASSERT(m_transport != nullptr);
    Q_ASSERT(m_telemetryWriter != nullptr);
    Q_ASSERT(m_telemetryRepository != nullptr);
    Q_ASSERT(m_alarmRepository != nullptr);
    Q_ASSERT(!deviceId().isNull());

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

AlarmRule MonitoringService::alarmRule() const
{
    return m_alarmRule;
}

bool MonitoringService::alarmConditionMet() const
{
    return m_lastSample && m_alarmEngine.matches(*m_lastSample, m_alarmRule);
}

const std::optional<TelemetrySample> &MonitoringService::lastSample() const noexcept
{
    return m_lastSample;
}

const std::optional<Alarm> &MonitoringService::currentAlarm() const noexcept
{
    return m_currentAlarm;
}

bool MonitoringService::restoreHistory(qsizetype maximumSamples)
{
    QString errorMessage;
    const QList<TelemetrySample> samples = m_telemetryRepository->recentSamples(
        deviceId(),
        m_alarmRule.metricKey,
        maximumSamples,
        &errorMessage);
    if (!errorMessage.isEmpty()) {
        emit persistenceError(errorMessage);
        return false;
    }

    const qint64 totalSampleCount = m_telemetryRepository->sampleCount(
        deviceId(),
        m_alarmRule.metricKey,
        &errorMessage);
    if (!errorMessage.isEmpty()) {
        emit persistenceError(errorMessage);
        return false;
    }

    if (!samples.isEmpty()) {
        m_lastSample = samples.constLast();
    }
    emit historyRestored(samples, totalSampleCount);

    auto restoredAlarm = m_alarmRepository->activeAlarm(
        deviceId(),
        m_alarmRule.metricKey,
        &errorMessage);
    if (!errorMessage.isEmpty()) {
        emit persistenceError(errorMessage);
        return false;
    }

    m_currentAlarm = std::move(restoredAlarm);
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
        m_transport->stop();
        emit connectionChanged();
    }
}

bool MonitoringService::setAlarmRule(const AlarmRule &alarmRule)
{
    if (m_alarmRule.metricKey == alarmRule.metricKey
        && m_alarmRule.operation == alarmRule.operation
        && qFuzzyCompare(m_alarmRule.threshold, alarmRule.threshold)
        && m_alarmRule.severity == alarmRule.severity
        && m_alarmRule.enabled == alarmRule.enabled) {
        return true;
    }

    QString error;
    if (m_rules && !m_rules->save(deviceId(), alarmRule, &error)) {
        emit persistenceError(error);
        return false;
    }

    m_alarmRule = alarmRule;
    emit alarmRuleChanged();

    if (m_lastSample.has_value()) {
        evaluateAlarm(*m_lastSample);
    }
    return true;
}

void MonitoringService::acknowledgeAlarm()
{
    if (!m_currentAlarm.has_value()
        || m_currentAlarm->state != AlarmState::Active) {
        return;
    }

    m_telemetryWriter->enqueueAlarm(
        AlarmWrite{deviceId(), m_currentAlarm->metricKey, std::nullopt, m_currentAlarm->id});
}

void MonitoringService::onTelemetryReceived(const TelemetrySample &sample)
{
    if (!m_device.config.enabled || sample.deviceId != deviceId()) {
        return;
    }

    m_device.state.lastSeen = QDateTime::currentDateTimeUtc();
    emit lastSeenChanged();
    m_telemetryWriter->enqueue(sample);

    if (sample.metricKey == m_alarmRule.metricKey) {
        m_lastSample = sample;
    }
    emit sampleAccepted(sample);
    evaluateAlarm(sample);
}

void MonitoringService::onDeviceStatusChanged(DeviceStatus status)
{
    if (!m_device.config.enabled || m_device.state.status == status) {
        return;
    }

    m_device.state.status = status;
    emit statusChanged(status);
}

void MonitoringService::evaluateAlarm(const TelemetrySample &sample)
{
    if (sample.metricKey != m_alarmRule.metricKey) {
        return;
    }

    m_telemetryWriter->enqueueAlarm(
        AlarmWrite{deviceId(), sample.metricKey, m_alarmEngine.evaluate(sample, m_alarmRule), {}});
}

void MonitoringService::onAlarmPersisted(const Alarm &alarm)
{
    if (alarm.deviceId != deviceId() || alarm.metricKey != m_alarmRule.metricKey) {
        return;
    }

    if (alarm.state == AlarmState::Resolved) {
        m_currentAlarm.reset();
    } else {
        m_currentAlarm = alarm;
    }
    emit alarmChanged();
}

} // namespace equipment
