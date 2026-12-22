/**
 * @file TelemetryViewModel.cpp
 * @brief Implements the QML-facing live telemetry view model.
 */

#include "presentation/TelemetryViewModel.h"

#include <QtGlobal>

#include <optional>

namespace equipment {

TelemetryViewModel::TelemetryViewModel(MonitoringService *monitoringService, QObject *parent)
    : QObject(parent)
    , m_monitoringService(monitoringService)
{
    Q_ASSERT(m_monitoringService != nullptr);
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
        &MonitoringService::historyRestored,
        this,
        &TelemetryViewModel::onHistoryRestored);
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

double TelemetryViewModel::currentTemperature() const noexcept
{
    return m_currentTemperature;
}

QVariantList TelemetryViewModel::temperatureSeries() const
{
    return m_temperatureSeries;
}

qint64 TelemetryViewModel::sampleCount() const noexcept
{
    return m_sampleCount;
}

QString TelemetryViewModel::lastUpdate() const
{
    return m_lastUpdate;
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
    return m_monitoringService->alarmRule().threshold;
}

bool TelemetryViewModel::ruleEnabled() const
{
    return m_monitoringService->alarmRule().enabled;
}

bool TelemetryViewModel::alarmConditionMet() const
{
    return m_monitoringService->alarmConditionMet();
}

bool TelemetryViewModel::alarmActive() const noexcept
{
    const std::optional<Alarm> &alarm = m_monitoringService->currentAlarm();
    return alarm.has_value() && alarm->state != AlarmState::Resolved;
}

bool TelemetryViewModel::alarmAcknowledged() const noexcept
{
    const std::optional<Alarm> &alarm = m_monitoringService->currentAlarm();
    return alarmActive() && alarm->state == AlarmState::Acknowledged;
}

QString TelemetryViewModel::alarmMessage() const
{
    if (!alarmActive()) {
        return ruleEnabled() ? QStringLiteral("All measurements are within the permitted range")
                             : QStringLiteral("Temperature alarms are disabled.");
    }

    if (alarmAcknowledged()) {
        return QStringLiteral("Alarm acknowledged by the operator");
    }

    const Alarm &alarm = *m_monitoringService->currentAlarm();
    return QStringLiteral("Temperature %1 \u00B0C triggered the %2 \u00B0C threshold")
        .arg(alarm.measuredValue, 0, 'f', 1)
        .arg(alarm.threshold, 0, 'f', 0);
}

void TelemetryViewModel::setAlarmThreshold(double threshold)
{
    const double normalizedThreshold = qBound(40.0, threshold, 120.0);
    AlarmRule alarmRule = m_monitoringService->alarmRule();
    if (qFuzzyCompare(alarmRule.threshold, normalizedThreshold)) {
        return;
    }

    alarmRule.threshold = normalizedThreshold;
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
    m_monitoringService->acknowledgeAlarm();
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
    if (sample.metricKey != QStringLiteral("temperature")) {
        return;
    }

    m_currentTemperature = sample.value;
    m_temperatureSeries.append(sample.value);
    if (m_temperatureSeries.size() > maximumVisibleSamples) {
        m_temperatureSeries.removeFirst();
    }

    ++m_sampleCount;
    m_lastUpdate = sample.timestamp.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    emit telemetryChanged();
}

void TelemetryViewModel::onHistoryRestored(
    const QList<TelemetrySample> &samples,
    qint64 totalSampleCount)
{
    m_temperatureSeries.clear();
    for (const TelemetrySample &sample : samples) {
        if (sample.metricKey == QStringLiteral("temperature")) {
            m_temperatureSeries.append(sample.value);
        }
    }

    m_sampleCount = totalSampleCount;
    if (!samples.isEmpty()) {
        const TelemetrySample &latestSample = samples.constLast();
        m_currentTemperature = latestSample.value;
        m_lastUpdate = latestSample.timestamp.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    }
    emit telemetryChanged();
}

void TelemetryViewModel::onDeviceStatusChanged(DeviceStatus status)
{
    Q_UNUSED(status)
    emit statusChanged();
}

} // namespace equipment
