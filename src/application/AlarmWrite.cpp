/**
 * @file AlarmWrite.cpp
 * @brief Serializes alarm transitions against committed repository state.
 */

#include "application/AlarmWrite.h"

namespace equipment {

std::optional<Alarm> AlarmWrite::apply(IAlarmRepository &repository, QString *error) const
{
    QString diagnostic;
    if (!error) {
        error = &diagnostic;
    }
    error->clear();
    auto alarm = repository.activeAlarm(deviceId, metricKey, error);
    if (!error->isEmpty()) {
        return std::nullopt;
    }

    const auto time = occurredAt.isValid() ? occurredAt.toUTC() : QDateTime::currentDateTimeUtc();
    if (!acknowledgeId.isNull()) {
        if (!alarm || alarm->id != acknowledgeId || alarm->state != AlarmState::Active) {
            return std::nullopt;
        }
        alarm->state = AlarmState::Acknowledged;
        alarm->acknowledgedAt = qMax(alarm->raisedAt, time);
    } else if (!evaluation) {
        if (!alarm) {
            return std::nullopt;
        }
        alarm->state = AlarmState::Resolved;
        alarm->resolvedAt = qMax(time, qMax(alarm->raisedAt, alarm->acknowledgedAt));
    } else if (alarm) {
        alarm->measuredValue = evaluation->measuredValue;
        alarm->threshold = evaluation->threshold;
        alarm->severity = evaluation->severity;
    } else {
        alarm = evaluation;
    }

    if (!repository.save(*alarm, error)) {
        if (error->isEmpty()) {
            *error = QStringLiteral("Could not save alarm.");
        }
        return std::nullopt;
    }
    return alarm;
}

} // namespace equipment
