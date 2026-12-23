/**
 * @file MonitoringService.h
 * @brief Declares the application service that coordinates monitoring.
 */

#pragma once

#include "application/AlarmEngine.h"
#include "application/IAlarmRepository.h"
#include "application/IAlarmRuleRepository.h"
#include "application/IDeviceTransport.h"
#include "application/ITelemetryRepository.h"
#include "application/ITelemetryWriter.h"
#include "domain/Device.h"

#include <QObject>
#include <QMap>

#include <optional>

namespace equipment {

/**
 * @brief Coordinates transport, alarm evaluation, and persistent history.
 *
 * The service owns monitoring use-case state but does not own its transport or
 * repositories. It publishes domain changes that presentation adapters can
 * format without knowing how telemetry is transported or stored.
 */
class MonitoringService final : public QObject {
    Q_OBJECT

public:
    /**
     * @brief Creates a monitoring service for one device.
     * @param transport Non-owning telemetry transport pointer.
     * @param telemetryWriter Non-owning asynchronous writer pointer.
     * @param telemetryRepository Non-owning telemetry repository pointer.
     * @param alarmRepository Non-owning alarm repository pointer.
     * @param config Settings for this monitoring session.
     * @param alarmRule Initial rule evaluated for incoming samples.
     * @param rules Optional configuration store for rule edits.
     * @param parent Optional Qt object owner.
     */
    explicit MonitoringService(
        IDeviceTransport *transport,
        ITelemetryWriter *telemetryWriter,
        ITelemetryRepository *telemetryRepository,
        IAlarmRepository *alarmRepository,
        DeviceConfig config,
        AlarmRule alarmRule,
        IAlarmRuleRepository *rules = nullptr,
        QObject *parent = nullptr);

    /** @brief Returns the configuration and live state owned by this service. */
    [[nodiscard]] const Device &device() const noexcept;

    /** @return The stable identifier of the monitored device. */
    [[nodiscard]] QUuid deviceId() const;

    /** @return The current transport connection state. */
    [[nodiscard]] DeviceStatus status() const noexcept;

    /// Initializes independent channels from the saved rules for one device.
    MonitoringService(IDeviceTransport *transport, ITelemetryWriter *writer,
                      ITelemetryRepository *history, IAlarmRepository *alarms,
                      DeviceConfig config, const QList<AlarmRule> &rules,
                      IAlarmRuleRepository *store = nullptr, QObject *parent = nullptr);

    /// Empty key selects the initial metric for single-rule clients.
    /// Returns the selected rule or a disabled rule for an unknown key.
    [[nodiscard]] AlarmRule alarmRule(const QString &key = {}) const;
    /// Checks the latest reading and the required activation delay.
    [[nodiscard]] bool alarmConditionMet(const QString &key = {}) const;
    /// Returns the most recently accepted or restored measurement.
    [[nodiscard]] const std::optional<TelemetrySample> &lastSample(const QString &key = {}) const;
    /// Returns the unresolved alarm, including an acknowledged alarm.
    [[nodiscard]] const std::optional<Alarm> &currentAlarm(const QString &key = {}) const;
    /// Returns the bounded live history in acquisition order.
    [[nodiscard]] QList<TelemetrySample> recentSamples(const QString &key) const;
    /// Counts stored and subsequently accepted readings for the metric.
    [[nodiscard]] qint64 sampleCount(const QString &key) const;
    /// Reports whether any channel has an unresolved alarm.
    [[nodiscard]] bool anyAlarmActive() const;
    /// Lists registered channel keys, including channels without readings.
    [[nodiscard]] QStringList metricKeys() const { return m_channels.keys(); }

    /**
     * @brief Restores recent telemetry and unresolved alarm state.
     * @param maximumSamples Maximum number of chart samples to load.
     * @return `true` when every repository query completed successfully.
     */
    [[nodiscard]] bool restoreHistory(qsizetype maximumSamples = 120);

    /** @brief Starts the configured telemetry transport. */
    void start();

    /** @brief Stops the configured telemetry transport. */
    void stop();

    /** @brief Applies persisted settings without replacing history, alarms or the view model. */
    void reconfigure(const DeviceConfig &config, IDeviceTransport *transport);

    /**
     * @brief Replaces the active alarm rule and re-evaluates the latest sample.
     * @param alarmRule New rule to apply.
     */
    bool setAlarmRule(const AlarmRule &alarmRule);

    /** @brief Acknowledges the current active alarm and persists the change. */
    void acknowledgeAlarm(const QString &key = {});

signals:
    /** @brief Persistent device properties changed. */
    void configurationChanged();
    /** @brief Broker state or monitoring intent changed. */
    void connectionChanged();

    /** @brief A live measurement updated the UTC receipt time. */
    void lastSeenChanged();

    /**
     * @brief Publishes a live sample after it is accepted by the service.
     * @param sample Accepted telemetry sample.
     */
    void sampleAccepted(const equipment::TelemetrySample &sample);

    /**
     * @brief Publishes restored history to presentation adapters.
     * @param samples Recent samples ordered from oldest to newest.
     * @param totalSampleCount Total number of stored samples for the metric.
     */
    void historyRestored(
        const QList<equipment::TelemetrySample> &samples,
        qint64 totalSampleCount);

    /**
     * @brief Reports a transport state transition.
     * @param status New transport state.
     */
    void statusChanged(equipment::DeviceStatus status);

    /** @brief Reports that the alarm rule changed. */
    void alarmRuleChanged();
    /// Identifies a metric whose history has finished loading.
    void metricHistoryRestored(const QString &key);

    /** @brief Reports that the current alarm lifecycle state changed. */
    void alarmChanged();

    /**
     * @brief Reports a recoverable persistence failure.
     * @param message Human-readable diagnostic provided by a repository.
     */
    void persistenceError(const QString &message);

private slots:
    /**
     * @brief Processes a normalized sample received from the transport.
     * @param sample Incoming telemetry sample.
     */
    void onTelemetryReceived(const equipment::TelemetrySample &sample);

    /**
     * @brief Forwards a transport state transition.
     * @param status New transport state.
     */
    void onDeviceStatusChanged(equipment::DeviceStatus status);

private:
    void bindTransport(); ///< Attaches the current telemetry source.

    /**
     * @brief Updates the current alarm lifecycle for a sample.
     * @param sample Latest accepted telemetry sample.
     * @param ruleEdited True for re-evaluation after a settings change.
     */
    void evaluateAlarm(const TelemetrySample &sample, bool ruleEdited = false);
    /// Clears pending activation intervals on loss of monitoring continuity.
    void resetPending();

    /**
     * @brief Publishes the alarm change only after a successful save.
     * @param alarm Committed alarm state from the writer.
     */
    void onAlarmPersisted(const Alarm &alarm);

    IDeviceTransport *m_transport; ///< Non-owning telemetry transport pointer.
    ITelemetryWriter *m_telemetryWriter; ///< Non-owning asynchronous writer pointer.
    ITelemetryRepository *m_telemetryRepository; ///< Non-owning telemetry storage pointer.
    IAlarmRepository *m_alarmRepository; ///< Non-owning alarm storage pointer.
    IAlarmRuleRepository *m_rules; ///< Non-owning configuration store.
    /** @brief Device identity, settings and transient state for this session. */
    Device m_device;
    AlarmEngine m_alarmEngine; ///< Stateless threshold evaluation service.
    /// Holds live measurements and alarm state for one metric.
    struct Channel {
        AlarmRule rule; ///< Comparison and timing policy for this channel.
        QDateTime violationSince; ///< Timestamp of the first consecutive violation, invalid when idle.
        std::optional<TelemetrySample> latest; ///< Latest available sample for rule evaluation.
        QList<TelemetrySample> samples; ///< Rolling chart buffer, oldest first.
        qint64 count{0}; ///< Total readings including those outside the rolling buffer.
        std::optional<Alarm> alarm; ///< Last committed unresolved alarm.
    };
    /// Finds the given metric or the primary channel for an empty key.
    const Channel *channel(const QString &key) const;
    QMap<QString, Channel> m_channels; ///< Per-device state indexed by metric key.
    QString m_primary; ///< Fallback metric for single-rule callers.
    qsizetype m_capacity{120}; ///< Maximum samples retained per channel.
};

} // namespace equipment
