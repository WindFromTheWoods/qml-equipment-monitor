/**
 * @file AlarmWrite.h
 * @brief Describes a queued alarm evaluation or operator acknowledgement.
 */

#pragma once

#include "application/IAlarmRepository.h"

namespace equipment {

/**
 * @brief Applies one transition to the last committed state on the writer thread.
 *
 * A normal measurement carries an empty evaluation. An acknowledgement targets
 * the exact alarm shown to the operator, even if a newer one is already queued.
 */
struct AlarmWrite {
    QUuid deviceId; ///< Monitored device.
    QString metricKey; ///< Evaluated metric.
    std::optional<Alarm> evaluation; ///< Alarm raised by the rule, if any.
    QUuid acknowledgeId; ///< Null for measurements.

    QDateTime occurredAt{}; ///< Sample or operator time, independent of queue latency.

    /**
     * @brief Loads the preceding committed transition and saves its successor.
     * @param repository Writer-local alarm repository.
     * @param error Diagnostic on failure, empty for an unchanged alarm.
     * @return The committed change, or an empty optional on failure or no change.
     */
    [[nodiscard]] std::optional<Alarm> apply(IAlarmRepository &repository, QString *error) const;
};

} // namespace equipment
