#pragma once

#include "presentation/TelemetryViewModel.h"

#include <memory>
#include <vector>

namespace equipment {

/** Owns the monitoring sessions. Shared storage must outlive the fleet. */
class DeviceFleet final {
public:
    DeviceFleet(ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms);
    ~DeviceFleet();

    [[nodiscard]] QList<TelemetryViewModel *> devices() const;
    void restoreHistory();
    void start();

private:
    struct Session;
    std::vector<std::unique_ptr<Session>> m_sessions;
};

} // namespace equipment
