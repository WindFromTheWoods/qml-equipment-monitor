#pragma once

#include <QList>
#include <QString>

namespace equipment {

/// Defines a metric shared by the wire protocol and both dashboards.
struct MetricDefinition {
    QString key; ///< Stable telemetry and alarm key.
    QString label; ///< Operator-facing metric name.
    QString unit; ///< Canonical measurement unit.
};

/// Shared wire keys and canonical units for transport, live display and history.
inline const QList<MetricDefinition> &metricCatalog()
{
    static const QList<MetricDefinition> metrics{
        {"temperature", "Temperature", QStringLiteral("\u00b0C")},
        {"humidity", "Humidity", "%"},
        {"voltage", "Voltage", "V"},
        {"current", "Current", "A"},
        {"rpm", "RPM", "rpm"},
        {"pressure", "Pressure", "bar"},
        {"vibration", "Vibration", "mm/s"},
    };
    return metrics;
}

} // namespace equipment
