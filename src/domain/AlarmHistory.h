#pragma once

#include "domain/Alarm.h"
#include <QList>
#include <optional>

namespace equipment {

struct AlarmCursor {
    QDateTime raisedAt;
    QUuid id;
};

struct AlarmFilter {
    QUuid deviceId;
    std::optional<AlarmSeverity> severity;
    std::optional<AlarmState> state;
    QDateTime from;
    QDateTime until;
    std::optional<AlarmCursor> before;
    int limit{50};
};

struct AlarmEntry {
    Alarm alarm;
    QString deviceName;
};

struct AlarmPage {
    QList<AlarmEntry> entries{};
    std::optional<AlarmCursor> next{};
    QString error;
};

} // namespace equipment
