#pragma once

#include "application/IDeviceRepository.h"
#include "presentation/TelemetryViewModel.h"

#include <memory>
#include <vector>

namespace equipment {

/** Owns the monitoring sessions. Shared storage must outlive the fleet. */
class DeviceFleet final {
public:
    /** @brief Creates an empty fleet using the supplied non-owning storage ports. */
    DeviceFleet(ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms);
    /** @brief Destroys the remaining sessions and their transport timers. */
    ~DeviceFleet();

    /** Load before exposing any view models. Both repositories must outlive the fleet. */
    [[nodiscard]] bool loadConfiguration(
        IDeviceRepository &catalog, IAlarmRuleRepository &rules, QString &error);

    /** Delete the catalog entry and release its session, retaining historical data. */
    [[nodiscard]] bool removeDevice(const QUuid &id, QString &error);

    /** @brief Returns borrowed view models in catalog order for supported devices. */
    [[nodiscard]] QList<TelemetryViewModel *> devices() const;
    /** @brief Restores recent samples and unresolved alarms for each session. */
    void restoreHistory();
    /** @brief Starts telemetry collection for all enabled sessions. */
    void start();
    /** @brief Cancels all active transports before storage shuts down. */
    void stop();

private:
    /** @brief Borrowed catalog used for removals after configuration has loaded. */
    IDeviceRepository *m_catalog{nullptr};
    /** @brief Shared asynchronous writer for measurements and alarm transitions. */
    ITelemetryWriter *m_writer;
    /** @brief Shared source of historical measurements. */
    ITelemetryRepository *m_history;
    /** @brief Shared source of previously recorded alarms. */
    IAlarmRepository *m_alarms;
    struct Session;
    /** @brief Owns sessions at stable addresses while the fleet changes. */
    std::vector<std::unique_ptr<Session>> m_sessions;
};

} // namespace equipment
