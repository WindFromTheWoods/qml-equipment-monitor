#pragma once

#include "domain/AlarmHistory.h"
#include "domain/TelemetryFilter.h"

#include <atomic>
#include <variant>

namespace equipment {

/// Outcome of writing a CSV document.
struct ExportResult {
    qint64 count{0}; ///< Number of committed data rows excluding the header.
    QString error; ///< Failure or cancellation reason, empty on success.
};

/// Streams committed SQLite rows to an atomically replaced CSV file.
class CsvExporter {
public:
    /// Selection of telemetry readings or alarm events.
    using Filter = std::variant<TelemetryFilter, AlarmFilter>;

    /// Run on a worker thread. Filters describe the full selection, ignoring paging and chart limits.
    /// Exports the entire filtered selection on the calling worker thread.
    static ExportResult save(const QString &databasePath, const QString &destination,
                             const Filter &filter, const std::atomic_bool &cancelled);
};

} // namespace equipment
