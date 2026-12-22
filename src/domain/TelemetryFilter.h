#pragma once

#include <QDateTime>
#include <QString>
#include <QUuid>
#include <optional>

namespace equipment {

// Continue in descending (timestamp, id) order, excluding later inserts.
struct TelemetryCursor {
    QDateTime timestamp; // Invalid with id 0 denotes the start of this snapshot.
    qint64 id{0};
    qint64 snapshotId;
};

struct TelemetryFilter {
    static constexpr int maxPageSize = 5000;
    QUuid deviceId;      // Null selects all devices.
    QString metricKey;   // Empty selects all metrics.
    QDateTime from;      // Inclusive. Invalid bounds are open.
    QDateTime until;     // Exclusive.
    int limit{200};
    std::optional<TelemetryCursor> cursor;
};

} // namespace equipment
