/**
 * @file SqliteAlarmRepository.h
 * @brief Declares the SQLite alarm repository adapter.
 */

#pragma once

#include "application/IAlarmRepository.h"
#include "domain/AlarmHistory.h"
#include <functional>

namespace equipment {

class SqliteDatabase;

/**
 * @brief Persists and restores alarm lifecycle state in SQLite.
 */
class SqliteAlarmRepository final : public IAlarmRepository {
public:
    /**
     * @brief Creates a repository using an open database wrapper.
     * @param database Non-owning SQLite database pointer.
     */
    explicit SqliteAlarmRepository(SqliteDatabase *database);

    /** @copydoc IAlarmRepository::save */
    bool save(
        const Alarm &alarm,
        QString *errorMessage = nullptr) override;

    /** @copydoc IAlarmRepository::activeAlarm */
    [[nodiscard]] std::optional<Alarm> activeAlarm(
        const QUuid &deviceId,
        const QString &metricKey,
        QString *errorMessage = nullptr) const override;

    /// Reads one journal page using a worker-local connection.
    static AlarmPage readPage(const QString &path, const AlarmFilter &filter);

    /// A single forward-only query keeps the same snapshot throughout the export.
    /// Receives one journal entry and returns false to stop iteration.
    using Visitor = std::function<bool(const AlarmEntry &)>;
    /// Streams all matching events from one database snapshot, ignoring page cursors.
    static QString visitAll(const QString &path, AlarmFilter filter, const Visitor &visit);

private:
    SqliteDatabase *m_database; ///< Non-owning database wrapper pointer.
};

} // namespace equipment
