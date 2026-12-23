#pragma once

#include "domain/Alarm.h"
#include <QList>
#include <optional>

namespace equipment {

/// Exclusive position in the journal ordered by descending time and UUID.
struct AlarmCursor {
    QDateTime raisedAt; ///< Activation time of the last entry on the preceding page.
    QUuid id; ///< Tie breaker for simultaneous alarms.
};

/// Restricts the journal by device, lifecycle state and activation time.
struct AlarmFilter {
    QUuid deviceId; ///< Device UUID, null to include every device.
    std::optional<AlarmSeverity> severity; ///< Optional severity constraint.
    std::optional<AlarmState> state; ///< Optional current lifecycle state.
    QDateTime from; ///< Inclusive start of the activation period.
    QDateTime until; ///< Exclusive end of the activation period.
    std::optional<AlarmCursor> before; ///< Cursor for the next older page.
    int limit{50}; ///< Maximum entries returned per page.
};

/// Pairs a persisted event with its display name.
struct AlarmEntry {
    Alarm alarm; ///< Recorded alarm lifecycle.
    QString deviceName; ///< Current device name or UUID for a removed device.
};

/// Result of a bounded journal query.
struct AlarmPage {
    QList<AlarmEntry> entries{}; ///< Matching events, newest first.
    std::optional<AlarmCursor> next{}; ///< Continuation cursor when older entries exist.
    QString error; ///< Diagnostic message, empty on success.
};

} // namespace equipment
