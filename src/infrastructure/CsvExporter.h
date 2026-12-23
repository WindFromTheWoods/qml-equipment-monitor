#pragma once

#include "domain/AlarmHistory.h"
#include "domain/TelemetryFilter.h"

#include <atomic>
#include <variant>

namespace equipment {

struct ExportResult {
    qint64 count{0};
    QString error;
};

class CsvExporter {
public:
    using Filter = std::variant<TelemetryFilter, AlarmFilter>;

    // Run on a worker thread. Filters describe the full selection, ignoring paging and chart limits.
    static ExportResult save(const QString &databasePath, const QString &destination,
                             const Filter &filter, const std::atomic_bool &cancelled);
};

} // namespace equipment
