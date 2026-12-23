#pragma once

#include "domain/AlarmRule.h"

#include <QUuid>
#include <QList>

#include <optional>

namespace equipment {

/** Rules are addressed by device and metric. The storage layer assigns their IDs. */
class IAlarmRuleRepository {
public:
    virtual ~IAlarmRuleRepository() = default;

    /// Returns all saved rules for a device, including disabled rules.
    virtual QList<AlarmRule> rulesForDevice(const QUuid &deviceId, QString *error = nullptr) const = 0;

    /** An absent rule yields nullopt with an empty error string. */
    [[nodiscard]] virtual std::optional<AlarmRule> rule(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) const = 0;
    /** @brief Inserts or updates the rule for the given device and metric. */
    virtual bool save(
        const QUuid &deviceId, const AlarmRule &rule, QString *error = nullptr) = 0;
    /** @brief Deletes the rule for a single device and metric without deleting alarm history. */
    virtual bool remove(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) = 0;
};

} // namespace equipment
