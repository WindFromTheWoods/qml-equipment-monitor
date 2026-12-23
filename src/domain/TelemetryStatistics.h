#pragma once

#include "domain/TelemetryFilter.h"
#include "domain/TelemetrySample.h"
#include <QList>

namespace equipment {

/// Summary across all selected readings for one device, metric and unit.
struct TelemetryStatistics {
    QUuid deviceId; ///< Device that produced the observations.
    QString metricKey; ///< Metric being summarized.
    QString unit; ///< Unit shared by every observation in this group.
    qint64 count; ///< Number of matching raw readings.
    double minimum; ///< Lowest recorded value.
    double maximum; ///< Highest recorded value.
    double average; ///< Arithmetic mean of all readings in this group.
};

/// Results for a raw history page or a downsampled chart.
struct TelemetryPage {
    QList<TelemetrySample> samples{}; ///< Raw page or chronological chart points.
    QList<TelemetryStatistics> statistics{}; ///< Whole-selection summaries returned with the first page or chart.
    std::optional<TelemetryCursor> next{}; ///< Continuation cursor if another raw page exists.
    QString error; ///< Query diagnostic, empty on success.
};

} // namespace equipment

Q_DECLARE_METATYPE(equipment::TelemetryPage)
