#pragma once

#include "domain/TelemetryFilter.h"
#include "domain/TelemetrySample.h"
#include <QList>

namespace equipment {

struct TelemetryStatistics {
    QUuid deviceId;
    QString metricKey;
    QString unit;
    qint64 count;
    double minimum;
    double maximum;
    double average;
};

struct TelemetryPage {
    QList<TelemetrySample> samples{};
    QList<TelemetryStatistics> statistics{}; // Whole selection, returned on the first page only.
    std::optional<TelemetryCursor> next{};
    QString error;
};

} // namespace equipment

Q_DECLARE_METATYPE(equipment::TelemetryPage)
