/**
 * @file Alarm.h
 * @brief Defines alarm lifecycle state and alarm event data.
 */

#pragma once

#include "domain/AlarmRule.h"

#include <QDateTime>
#include <QString>
#include <QUuid>

namespace equipment {

/**
 * @brief Describes the operator-visible lifecycle of an alarm.
 */
enum class AlarmState {
    Active, ///< The abnormal condition is active and not acknowledged.
    Acknowledged, ///< An operator has acknowledged the active condition.
    Resolved ///< The measurement has returned to its permitted range.
};

/**
 * @brief Captures a concrete alarm raised for a telemetry sample.
 */
struct Alarm {
    QUuid id; ///< Globally unique alarm identifier.
    QUuid deviceId; ///< Identifier of the device that raised the alarm.
    QString metricKey; ///< Metric responsible for the alarm.
    double measuredValue{0.0}; ///< Value observed when the alarm was evaluated.
    double threshold{0.0}; ///< Rule threshold that was violated.
    AlarmSeverity severity{AlarmSeverity::Warning}; ///< Operational severity.
    AlarmState state{AlarmState::Active}; ///< Current lifecycle state.
    QDateTime raisedAt; ///< UTC time at which the alarm was raised.
    QDateTime acknowledgedAt{}; ///< UTC acknowledgement time, invalid if absent or unknown.
    QDateTime resolvedAt{}; ///< UTC resolution time, invalid for open or undated legacy events.

    /// Returns elapsed milliseconds through resolution or now, or -1 for missing dates.
    qint64 durationMs(const QDateTime &now = QDateTime::currentDateTimeUtc()) const
    {
        const auto end = state == AlarmState::Resolved ? resolvedAt : now;
        return raisedAt.isValid() && end.isValid() ? qMax<qint64>(0, raisedAt.msecsTo(end)) : -1;
    }
};

} // namespace equipment
