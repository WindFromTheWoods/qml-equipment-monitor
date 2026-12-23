#pragma once

#include <QDateTime>
#include <QString>
#include <QUuid>
#include <optional>

namespace equipment {

/// Position in descending telemetry order within a fixed insertion boundary.
struct TelemetryCursor {
    QDateTime timestamp; ///< Time of the last reading, invalid with ID zero at the snapshot start.
    qint64 id{0}; ///< Row ID distinguishing readings with equal timestamps.
    qint64 snapshotId; ///< Largest matching row ID when the first page was read.
};

/// Selects a telemetry page or a bounded chart window.
struct TelemetryFilter {
    static constexpr int maxPageSize = 5000; ///< Upper bound for raw rows per page.
    QUuid deviceId; ///< Device UUID, null to include all devices.
    QString metricKey; ///< Metric identifier, empty to include all metrics.
    QDateTime from; ///< Inclusive time bound, invalid for no lower bound.
    QDateTime until; ///< Exclusive time bound, invalid for no upper bound.
    int limit{200}; ///< Requested raw page size.
    std::optional<TelemetryCursor> cursor; ///< Continuation position for paged reads.
    /// Chart mode requires a bounded range and a single series, without pagination.
    bool chart{false}; ///< Requests chronological downsampling of a single bounded series.
    QString unit{}; ///< Unit of the requested chart series.
    static constexpr int chartBuckets = 300; ///< Number of time buckets retaining first, minimum, maximum and last values.
};

} // namespace equipment
