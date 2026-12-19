#pragma once

#include "domain/AlarmRule.h"

#include <QUuid>

#include <optional>

namespace equipment {

/** Rules are addressed by device and metric. The storage layer assigns their IDs. */
class IAlarmRuleRepository {
public:
    virtual ~IAlarmRuleRepository() = default;

    /** An absent rule yields nullopt with an empty error string. */
    [[nodiscard]] virtual std::optional<AlarmRule> rule(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) const = 0;
    virtual bool save(
        const QUuid &deviceId, const AlarmRule &rule, QString *error = nullptr) = 0;
    virtual bool remove(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) = 0;
};

} // namespace equipment
