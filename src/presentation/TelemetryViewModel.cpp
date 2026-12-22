/**
 * @file TelemetryViewModel.cpp
 * @brief Implements the QML-facing live telemetry view model.
 */

#include "presentation/TelemetryViewModel.h"

#include "domain/MetricCatalog.h"

#include <QtGlobal>

#include <optional>

namespace equipment {

TelemetryViewModel::TelemetryViewModel(MonitoringService *monitoringService, QObject *parent)
    : QObject(parent)
    , m_monitoringService(monitoringService)
{
    Q_ASSERT(m_monitoringService != nullptr);
    connect(this, &TelemetryViewModel::thresholdChanged, this, &TelemetryViewModel::metricsChanged);
    connect(this, &TelemetryViewModel::alarmChanged, this, &TelemetryViewModel::metricsChanged);
    connect(m_monitoringService, &MonitoringService::configurationChanged, this, [this] {
        emit configurationChanged();
        emit statusChanged();
    });
    connect(m_monitoringService, &MonitoringService::connectionChanged,
            this, &TelemetryViewModel::connectionChanged);
    connect(this, &TelemetryViewModel::telemetryChanged, this, &TelemetryViewModel::alarmConditionChanged);
    connect(this, &TelemetryViewModel::thresholdChanged, this, &TelemetryViewModel::alarmConditionChanged);

    connect(
        m_monitoringService,
        &MonitoringService::lastSeenChanged,
        this,
        &TelemetryViewModel::lastSeenChanged);
    connect(
        m_monitoringService,
        &MonitoringService::sampleAccepted,
        this,
        &TelemetryViewModel::onSampleAccepted);
    connect(
        m_monitoringService,
        &MonitoringService::metricHistoryRestored,
        this,
        &TelemetryViewModel::notifyMetric);
    connect(
        m_monitoringService,
        &MonitoringService::statusChanged,
        this,
        &TelemetryViewModel::onDeviceStatusChanged);
    connect(
        m_monitoringService,
        &MonitoringService::alarmRuleChanged,
        this,
        &TelemetryViewModel::thresholdChanged);
    connect(
        m_monitoringService,
        &MonitoringService::alarmChanged,
        this,
        &TelemetryViewModel::alarmChanged);
    connect(
        m_monitoringService,
        &MonitoringService::persistenceError,
        this,
        &TelemetryViewModel::setPersistenceErrorMessage);
}

QUuid TelemetryViewModel::deviceId() const
{
    return m_monitoringService->device().config.id;
}

QString TelemetryViewModel::deviceName() const
{
    return m_monitoringService->device().config.name;
}

QString TelemetryViewModel::deviceType() const
{
    return m_monitoringService->device().config.type;
}

QString TelemetryViewModel::description() const
{
    return m_monitoringService->device().config.description;
}

QString TelemetryViewModel::transportType() const
{
    return m_monitoringService->device().config.transportName();
}

bool TelemetryViewModel::deviceEnabled() const noexcept
{
    return m_monitoringService->device().config.enabled;
}

QDateTime TelemetryViewModel::lastSeen() const
{
    return m_monitoringService->device().state.lastSeen;
}

QString TelemetryViewModel::selectedKey() const
{
    return metricCatalog().at(m_index).key;
}

QVariantList TelemetryViewModel::metrics() const
{
    QVariantList result;
    for (const auto &metric : metricCatalog()) {
        const auto rule = m_monitoringService->alarmRule(metric.key);
        const auto alarm = m_monitoringService->currentAlarm(metric.key);
        result.append(QVariantMap{{"key", metric.key}, {"label", metric.label}, {"unit", metric.unit},
                                  {"threshold", rule.threshold}, {"enabled", rule.enabled},
                                  {"hysteresis", rule.hysteresis}, {"delayMs", rule.delayMs},
                                  {"severity", int(rule.severity)}, {"comparison", int(rule.operation)},
                                  {"active", alarm.has_value()}});
    }
    return result;
}

void TelemetryViewModel::setMetricIndex(int index)
{
    if (index < 0 || index >= metricCatalog().size() || index == m_index)
        return;
    m_index = index;
    emit metricChanged();
    emit telemetryChanged();
    emit thresholdChanged();
    emit alarmChanged();
}

QString TelemetryViewModel::deviceAlarmState() const
{
    bool acknowledged = false;
    for (const auto &key : m_monitoringService->metricKeys()) {
        if (const auto alarm = m_monitoringService->currentAlarm(key)) {
            if (alarm->state == AlarmState::Active)
                return QStringLiteral("Active");
            acknowledged = true;
        }
    }
    return acknowledged ? QStringLiteral("Acknowledged") : QStringLiteral("Normal");
}

double TelemetryViewModel::currentValue() const
{
    const auto sample = m_monitoringService->lastSample(selectedKey());
    return sample ? sample->value : 0;
}

double TelemetryViewModel::currentTemperature() const noexcept
{
    const auto sample = m_monitoringService->lastSample(QStringLiteral("temperature"));
    return sample ? sample->value : 0;
}

QVariantList TelemetryViewModel::values(const QString &key) const
{
    QVariantList result;
    const auto samples = m_monitoringService->recentSamples(key);
    result.reserve(samples.size());
    for (const auto &sample : samples)
        result.append(sample.value);
    return result;
}

QVariantList TelemetryViewModel::series() const
{
    return values(selectedKey());
}

QVariantList TelemetryViewModel::temperatureSeries() const
{
    return values(QStringLiteral("temperature"));
}

qint64 TelemetryViewModel::sampleCount() const noexcept
{
    return m_monitoringService->sampleCount(selectedKey());
}

QString TelemetryViewModel::lastUpdate() const
{
    const auto sample = m_monitoringService->lastSample(selectedKey());
    return sample ? sample->timestamp.toLocalTime().toString(QStringLiteral("HH:mm:ss"))
                  : QStringLiteral("\u2014");
}

bool TelemetryViewModel::online() const noexcept
{
    return m_monitoringService->status() == DeviceStatus::Online;
}

bool TelemetryViewModel::monitoringActive() const noexcept
{
    return m_monitoringService->device().state.monitoringActive;
}

bool TelemetryViewModel::brokerConnected() const noexcept
{
    return m_monitoringService->device().state.broker != BrokerStatus::Disconnected;
}

QString TelemetryViewModel::statusText() const
{
    if (!deviceEnabled()) {
        return QStringLiteral("Disabled");
    }

    switch (m_monitoringService->status()) {
    case DeviceStatus::Disconnected:
        return QStringLiteral("Disconnected");
    case DeviceStatus::Connecting:
        return QStringLiteral("Connecting");
    case DeviceStatus::Online:
        return QStringLiteral("Online");
    case DeviceStatus::Stale:
        return QStringLiteral("Stale");
    case DeviceStatus::Reconnecting:
        return QStringLiteral("Reconnecting");
    case DeviceStatus::Error:
        return QStringLiteral("Error");
    }

    return QStringLiteral("Unknown");
}

double TelemetryViewModel::alarmThreshold() const noexcept
{
    return m_monitoringService->alarmRule(selectedKey()).threshold;
}

bool TelemetryViewModel::ruleEnabled() const
{
    return m_monitoringService->alarmRule(selectedKey()).enabled;
}

bool TelemetryViewModel::alarmConditionMet() const
{
    return m_monitoringService->alarmConditionMet(selectedKey());
}

bool TelemetryViewModel::alarmActive() const noexcept
{
    const std::optional<Alarm> &alarm = m_monitoringService->currentAlarm(selectedKey());
    return alarm.has_value() && alarm->state != AlarmState::Resolved;
}

bool TelemetryViewModel::alarmAcknowledged() const noexcept
{
    const std::optional<Alarm> &alarm = m_monitoringService->currentAlarm(selectedKey());
    return alarmActive() && alarm->state == AlarmState::Acknowledged;
}

QString TelemetryViewModel::alarmMessage() const
{
    if (!alarmActive()) {
        return ruleEnabled() ? QStringLiteral("No active alarm for this metric")
                             : QStringLiteral("Alarms disabled for this metric.");
    }

    if (alarmAcknowledged()) {
        return QStringLiteral("Alarm acknowledged by the operator");
    }

    const auto &alarm = m_monitoringService->currentAlarm(selectedKey());
    const auto &metric = metricCatalog().at(m_index);
    return QStringLiteral("%1 %2 %3 triggered the %4 %3 threshold")
        .arg(metric.label).arg(alarm->measuredValue, 0, 'f', metric.key == "rpm" ? 0 : 2)
        .arg(metric.unit).arg(alarm->threshold);
}

bool TelemetryViewModel::configureRule(double hysteresis, int delayMs, int severity, int comparison)
{
    if (severity < 0 || severity > 2 || comparison < 0 || comparison > 3)
        return false;
    auto rule = m_monitoringService->alarmRule(selectedKey());
    rule.hysteresis = hysteresis;
    rule.delayMs = delayMs;
    rule.severity = static_cast<AlarmSeverity>(severity);
    rule.operation = static_cast<ComparisonOperation>(comparison);
    return m_monitoringService->setAlarmRule(rule);
}

void TelemetryViewModel::setRuleEnabled(bool enabled)
{
    auto rule = m_monitoringService->alarmRule(selectedKey());
    rule.enabled = enabled;
    if (!m_monitoringService->setAlarmRule(rule))
        emit thresholdChanged();
}

void TelemetryViewModel::setAlarmThreshold(double threshold)
{
    AlarmRule alarmRule = m_monitoringService->alarmRule(selectedKey());
    if (qFuzzyCompare(alarmRule.threshold, threshold)) {
        return;
    }

    alarmRule.threshold = threshold;
    if (!m_monitoringService->setAlarmRule(alarmRule)) {
        emit thresholdChanged();
    }
}

void TelemetryViewModel::startMonitoring()
{
    m_monitoringService->start();
}

void TelemetryViewModel::stopMonitoring()
{
    m_monitoringService->stop();
}

void TelemetryViewModel::acknowledgeAlarm()
{
    m_monitoringService->acknowledgeAlarm(selectedKey());
}

QString TelemetryViewModel::persistenceErrorMessage() const
{
    return m_persistenceErrorMessage;
}

void TelemetryViewModel::dismissPersistenceError()
{
    setPersistenceErrorMessage({});
}

void TelemetryViewModel::setPersistenceErrorMessage(const QString &message)
{
    if (m_persistenceErrorMessage == message) {
        return;
    }

    m_persistenceErrorMessage = message;
    emit persistenceErrorMessageChanged();
}

void TelemetryViewModel::onSampleAccepted(const TelemetrySample &sample)
{
    notifyMetric(sample.metricKey);
}

void TelemetryViewModel::notifyMetric(const QString &key)
{
    if (key == QStringLiteral("temperature"))
        emit temperatureChanged();
    if (key == selectedKey())
        emit telemetryChanged();
}

void TelemetryViewModel::onDeviceStatusChanged(DeviceStatus status)
{
    Q_UNUSED(status)
    emit statusChanged();
}

} // namespace equipment
