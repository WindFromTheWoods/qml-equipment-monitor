#pragma once

#include "application/IDeviceRepository.h"
#include "presentation/TelemetryViewModel.h"

#include <memory>
#include <vector>

namespace equipment {

/** Owns the monitoring sessions. Shared storage must outlive the fleet. */
class DeviceFleet final {
public:
    DeviceFleet(ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms);
    ~DeviceFleet();

    /** Load before exposing any view models. The rule repository must outlive the fleet. */
    [[nodiscard]] bool loadConfiguration(
        const IDeviceRepository &catalog, IAlarmRuleRepository &rules, QString &error);

    [[nodiscard]] QList<TelemetryViewModel *> devices() const;
    void restoreHistory();
    void start();

private:
    ITelemetryWriter *m_writer;
    ITelemetryRepository *m_history;
    IAlarmRepository *m_alarms;
    struct Session;
    std::vector<std::unique_ptr<Session>> m_sessions;
};

} // namespace equipment
