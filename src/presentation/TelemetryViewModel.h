/**
 * @file TelemetryViewModel.h
 * @brief Declares the QML-facing state and commands for live telemetry.
 */

#pragma once

#include "application/MonitoringService.h"
#include "domain/TelemetrySample.h"

#include <QDateTime>
#include <QObject>
#include <QUuid>
#include <QVariantList>

namespace equipment {

/**
 * @brief Adapts monitoring use-case state for declarative QML bindings.
 *
 * The view model subscribes to MonitoringService, keeps presentation-ready
 * chart values, and exposes formatted state and commands to QML.
 */
class TelemetryViewModel final : public QObject {
    Q_OBJECT
    /// Metric definitions with per-channel rule and alarm state.
    Q_PROPERTY(QVariantList metrics READ metrics NOTIFY metricsChanged)
    /// Index of the metric selected for this device.
    Q_PROPERTY(int metricIndex READ metricIndex WRITE setMetricIndex NOTIFY metricChanged)
    /// Latest value of the selected metric.
    Q_PROPERTY(double currentValue READ currentValue NOTIFY telemetryChanged)
    /// Rolling chart values for the selected metric.
    Q_PROPERTY(QVariantList series READ series NOTIFY telemetryChanged)

    /** @brief Stable device UUID used to associate history and configuration. */
    Q_PROPERTY(QUuid deviceId READ deviceId CONSTANT)
    /** @brief Display name shown in the device selector. */
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY configurationChanged)
    /** @brief Equipment category shown in the device tooltip. */
    Q_PROPERTY(QString deviceType READ deviceType NOTIFY configurationChanged)
    /** @brief Description supplied by the device catalog. */
    Q_PROPERTY(QString description READ description NOTIFY configurationChanged)
    /** @brief Name of the configured telemetry transport. */
    Q_PROPERTY(QString transportType READ transportType NOTIFY configurationChanged)
    /** @brief Indicates whether configuration allows this device to start monitoring. */
    Q_PROPERTY(bool deviceEnabled READ deviceEnabled NOTIFY configurationChanged)

    /** @brief UTC reception time of the latest live sample of any metric. */
    Q_PROPERTY(QDateTime lastSeen READ lastSeen NOTIFY lastSeenChanged)

    /** @brief Latest temperature value in degrees Celsius. */
    Q_PROPERTY(double currentTemperature READ currentTemperature NOTIFY temperatureChanged)

    /** @brief Bounded sequence of values rendered by the live chart. */
    Q_PROPERTY(QVariantList temperatureSeries READ temperatureSeries NOTIFY temperatureChanged)

    /** @brief Total number of persisted and live selected metric samples. */
    Q_PROPERTY(qint64 sampleCount READ sampleCount NOTIFY telemetryChanged)

    /** @brief Local time of the latest sample formatted for display. */
    Q_PROPERTY(QString lastUpdate READ lastUpdate NOTIFY telemetryChanged)

    /** @brief Indicates whether the device transport is online. */
    Q_PROPERTY(bool online READ online NOTIFY statusChanged)
    /** @brief Whether Stop is available, even while data is missing. */
    Q_PROPERTY(bool monitoringActive READ monitoringActive NOTIFY connectionChanged)
    /** @brief Whether the MQTT broker accepted the connection. */
    Q_PROPERTY(bool brokerConnected READ brokerConnected NOTIFY connectionChanged)

    /** @brief Human-readable transport connection state. */
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)

    /** @brief Configurable selected alarm threshold. */
    Q_PROPERTY(double alarmThreshold READ alarmThreshold WRITE setAlarmThreshold NOTIFY thresholdChanged)

    /** @brief Indicates whether the selected rule is enabled. */
    Q_PROPERTY(bool ruleEnabled READ ruleEnabled WRITE setRuleEnabled NOTIFY thresholdChanged)
    /** @brief Indicates whether the latest sample matches the configured rule. */
    Q_PROPERTY(bool alarmConditionMet READ alarmConditionMet NOTIFY alarmConditionChanged)

    /** @brief Indicates whether an unresolved alarm exists. */
    Q_PROPERTY(bool alarmActive READ alarmActive NOTIFY alarmChanged)

    /** @brief Indicates whether the active alarm was acknowledged. */
    Q_PROPERTY(bool alarmAcknowledged READ alarmAcknowledged NOTIFY alarmChanged)

    /** @brief Presentation-ready summary of the current alarm state. */
    Q_PROPERTY(QString alarmMessage READ alarmMessage NOTIFY alarmChanged)

    /** @brief Latest storage error pending operator dismissal. */
    Q_PROPERTY(QString persistenceErrorMessage READ persistenceErrorMessage NOTIFY persistenceErrorMessageChanged)

public:
    /**
     * @brief Creates a view model for a single monitored device.
     * @param monitoringService Non-owning application service pointer.
     * @param parent Optional Qt object owner.
     */
    explicit TelemetryViewModel(MonitoringService *monitoringService, QObject *parent = nullptr);

    /// Returns labels, units and alarm settings for all supported metrics.
    QVariantList metrics() const;
    /// Returns the selected catalog position.
    int metricIndex() const { return m_index; }
    /// Switches the live channel without restarting the transport.
    void setMetricIndex(int index);
    /// Returns the selected reading or zero when no sample exists.
    double currentValue() const;
    /// Returns chart values for the selected channel.
    QVariantList series() const;
    /// Persists the enabled state of the selected rule.
    void setRuleEnabled(bool enabled);
    /// Applies recovery margin, activation delay, severity and comparison to the selected rule.
    Q_INVOKABLE bool configureRule(double hysteresis, int delayMs, int severity, int comparison);
    /// Summarizes all channels, prioritizing unacknowledged alarms.
    QString deviceAlarmState() const;
    /// Reports unresolved alarms across the device.
    bool anyAlarmActive() const { return m_monitoringService->anyAlarmActive(); }

    /** @return The device UUID shared by its saved measurements and alarms. */
    [[nodiscard]] QUuid deviceId() const;
    /** @return The configured display name. */
    [[nodiscard]] QString deviceName() const;
    /** @return The equipment category. */
    [[nodiscard]] QString deviceType() const;
    /** @return The device description from the catalog. */
    [[nodiscard]] QString description() const;
    /** @return The transport type formatted for display. */
    [[nodiscard]] QString transportType() const;
    /** @return Whether monitoring is permitted, independent of the current connection state. */
    [[nodiscard]] bool deviceEnabled() const noexcept;
    /** @return The UTC reception time or an invalid date before the first live sample. */
    [[nodiscard]] QDateTime lastSeen() const;

    /** @return The latest temperature value in degrees Celsius. */
    [[nodiscard]] double currentTemperature() const noexcept;

    /** @return A copy of the bounded temperature series displayed by QML. */
    [[nodiscard]] QVariantList temperatureSeries() const;

    /** @return The total number of persisted and live selected metric samples. */
    [[nodiscard]] qint64 sampleCount() const noexcept;

    /** @return The local time of the latest sample formatted for display. */
    [[nodiscard]] QString lastUpdate() const;

    /** @return `true` when the monitored device is online. */
    [[nodiscard]] bool online() const noexcept;
    /** @brief Returns the requested monitoring state. */
    [[nodiscard]] bool monitoringActive() const noexcept;
    /** @brief Returns broker availability independent of telemetry. */
    [[nodiscard]] bool brokerConnected() const noexcept;

    /** @return A human-readable representation of the transport state. */
    [[nodiscard]] QString statusText() const;

    /** @return The configured selected alarm threshold. */
    [[nodiscard]] double alarmThreshold() const noexcept;

    /** @return `true` when an unresolved alarm on the selected metric exists. */
    [[nodiscard]] bool alarmActive() const noexcept;
    /** @return Whether the selected rule can trigger alarms. */
    [[nodiscard]] bool ruleEnabled() const;
    /** @return Whether the latest sample matches the rule, independent of alarm persistence. */
    [[nodiscard]] bool alarmConditionMet() const;

    /** @return `true` when the active alarm was acknowledged by an operator. */
    [[nodiscard]] bool alarmAcknowledged() const noexcept;

    /** @return A presentation-ready summary of the current alarm state. */
    [[nodiscard]] QString alarmMessage() const;

    /** @brief Returns the latest storage error or an empty string after dismissal. */
    [[nodiscard]] QString persistenceErrorMessage() const;

    /**
     * @brief Updates the selected alarm threshold.
     * @param threshold Threshold in the selected metric unit.
     */
    void setAlarmThreshold(double threshold);

    /** @brief Starts receiving telemetry through the monitoring service. */
    Q_INVOKABLE void startMonitoring();

    /** @brief Stops receiving telemetry through the monitoring service. */
    Q_INVOKABLE void stopMonitoring();

    /** @brief Marks the current active alarm as acknowledged. */
    Q_INVOKABLE void acknowledgeAlarm();

    /** @brief Hides the current storage error until another failure occurs. */
    Q_INVOKABLE void dismissPersistenceError();

signals:
    /// Signals a change of live channel.
    void metricChanged();
    /// Signals a change in the metric list or its alarm metadata.
    void metricsChanged();
    /// Refreshes the device list temperature independently of the selected channel.
    void temperatureChanged();
    /** @brief Name, category, transport, description or enablement changed. */
    void configurationChanged();
    /** @brief Notifies QML of a new live telemetry reception time. */
    void lastSeenChanged();

    /** @brief Notifies QML that the latest sample or chart series changed. */
    void telemetryChanged();

    /** @brief Notifies QML that the device connection state changed. */
    void statusChanged();
    /** @brief Broker state or monitoring intent changed. */
    void connectionChanged();

    /** @brief Notifies QML that the alarm threshold changed. */
    void thresholdChanged();
    /** @brief Requests a fresh condition check after a measurement or threshold update. */
    void alarmConditionChanged();

    /** @brief Notifies QML that the active alarm state changed. */
    void alarmChanged();

    /** @brief Notifies QML when a storage error appears, changes or is dismissed. */
    void persistenceErrorMessageChanged();

private slots:
    /**
     * @brief Applies a live sample published by the monitoring service.
     * @param sample Accepted normalized device measurement.
     */
    void onSampleAccepted(const equipment::TelemetrySample &sample);

    /// Notifies bindings affected by a reading or history restoration.
    void notifyMetric(const QString &key);

    /**
     * @brief Applies a transport state update to the presentation model.
     * @param status New connection state.
     */
    void onDeviceStatusChanged(equipment::DeviceStatus status);

private:
    /** @brief Updates the storage error displayed to the operator. */
    void setPersistenceErrorMessage(const QString &message);

    /// Returns the stable key of the selected catalog entry.
    QString selectedKey() const;
    /// Extracts numeric chart values for the given metric.
    QVariantList values(const QString &key) const;
    int m_index{0}; ///< Selected position in the shared metric catalog.
    MonitoringService *m_monitoringService; ///< Non-owning application service pointer.
    QString m_persistenceErrorMessage; ///< Latest undismissed storage error.
};

} // namespace equipment
