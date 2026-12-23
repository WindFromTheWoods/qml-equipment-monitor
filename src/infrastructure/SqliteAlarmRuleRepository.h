#pragma once

#include "application/IAlarmRuleRepository.h"

namespace equipment {

class SqliteDatabase;

/** @brief Stores alarm rules keyed by device and metric in SQLite. */
class SqliteAlarmRuleRepository final : public IAlarmRuleRepository {
public:
    /** @brief Uses the supplied database on its owning thread without taking ownership. */
    explicit SqliteAlarmRuleRepository(SqliteDatabase *database);

    /// Loads the device's rules in metric key order.
    QList<AlarmRule> rulesForDevice(const QUuid &deviceId, QString *error = nullptr) const override;

    /** @brief Looks up the stored rule for the requested device and metric. */
    [[nodiscard]] std::optional<AlarmRule> rule(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) const override;
    /** @brief Updates the matching rule in place or inserts a new rule with a generated ID. */
    bool save(const QUuid &deviceId, const AlarmRule &rule, QString *error = nullptr) override;
    /** @brief Removes only the rule matching both the device UUID and metric key. */
    bool remove(const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) override;

private:
    SqliteDatabase *m_database; ///< Non-owning connection on the calling thread.
};

} // namespace equipment
