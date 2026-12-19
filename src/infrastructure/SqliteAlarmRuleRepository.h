#pragma once

#include "application/IAlarmRuleRepository.h"

namespace equipment {

class SqliteDatabase;

class SqliteAlarmRuleRepository final : public IAlarmRuleRepository {
public:
    explicit SqliteAlarmRuleRepository(SqliteDatabase *database);

    [[nodiscard]] std::optional<AlarmRule> rule(
        const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) const override;
    bool save(const QUuid &deviceId, const AlarmRule &rule, QString *error = nullptr) override;
    bool remove(const QUuid &deviceId, const QString &metricKey, QString *error = nullptr) override;

private:
    SqliteDatabase *m_database; ///< Non-owning connection on the calling thread.
};

} // namespace equipment
