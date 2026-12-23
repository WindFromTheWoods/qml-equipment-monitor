/**
 * @file SqliteAlarmRepository.cpp
 * @brief Implements alarm persistence with Qt SQL and SQLite.
 */

#include "infrastructure/SqliteAlarmRepository.h"

#include "infrastructure/SqliteDatabase.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QtGlobal>

namespace equipment {

namespace {

Alarm decodeAlarm(const QSqlQuery &query)
{
    return Alarm{
        .id = QUuid(query.value(0).toString()),
        .deviceId = QUuid(query.value(1).toString()),
        .metricKey = query.value(2).toString(),
        .measuredValue = query.value(3).toDouble(),
        .threshold = query.value(4).toDouble(),
        .severity = static_cast<AlarmSeverity>(query.value(5).toInt()),
        .state = static_cast<AlarmState>(query.value(6).toInt()),
        .raisedAt = QDateTime::fromString(
                        query.value(7).toString(),
                        Qt::ISODateWithMs)
                        .toUTC(),
        .acknowledgedAt = QDateTime::fromString(query.value(8).toString(), Qt::ISODateWithMs),
        .resolvedAt = QDateTime::fromString(query.value(9).toString(), Qt::ISODateWithMs),
    };
}

QVariant timestamp(const QDateTime &date)
{
    return date.isValid() ? QVariant(date.toUTC().toString(Qt::ISODateWithMs)) : QVariant{};
}

} // namespace

SqliteAlarmRepository::SqliteAlarmRepository(SqliteDatabase *database)
    : m_database(database)
{
    Q_ASSERT(m_database != nullptr);
}

bool SqliteAlarmRepository::save(const Alarm &alarm, QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "INSERT INTO alarms("
        "id, device_id, metric_key, measured_value, threshold, severity, state, raised_at_utc, "
        "acknowledged_at_utc, resolved_at_utc) "
        "VALUES(:id, :device_id, :metric_key, :measured_value, :threshold, "
        ":severity, :state, :raised_at_utc, :ack, :resolved) "
        "ON CONFLICT(id) DO UPDATE SET "
        "device_id = excluded.device_id, "
        "metric_key = excluded.metric_key, "
        "measured_value = excluded.measured_value, "
        "threshold = excluded.threshold, "
        "severity = excluded.severity, "
        "state = excluded.state, "
        "raised_at_utc = excluded.raised_at_utc, "
        "acknowledged_at_utc = excluded.acknowledged_at_utc, "
        "resolved_at_utc = excluded.resolved_at_utc"));
    query.bindValue(":ack", timestamp(alarm.acknowledgedAt));
    query.bindValue(":resolved", timestamp(alarm.resolvedAt));
    query.bindValue(QStringLiteral(":id"), alarm.id.toString(QUuid::WithoutBraces));
    query.bindValue(
        QStringLiteral(":device_id"),
        alarm.deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), alarm.metricKey);
    query.bindValue(QStringLiteral(":measured_value"), alarm.measuredValue);
    query.bindValue(QStringLiteral(":threshold"), alarm.threshold);
    query.bindValue(QStringLiteral(":severity"), static_cast<int>(alarm.severity));
    query.bindValue(QStringLiteral(":state"), static_cast<int>(alarm.state));
    query.bindValue(
        QStringLiteral(":raised_at_utc"),
        alarm.raisedAt.toUTC().toString(Qt::ISODateWithMs));

    if (!query.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot persist alarm: %1")
                                .arg(query.lastError().text());
        }
        return false;
    }

    return true;
}

std::optional<Alarm> SqliteAlarmRepository::activeAlarm(
    const QUuid &deviceId,
    const QString &metricKey,
    QString *errorMessage) const
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "SELECT id, device_id, metric_key, measured_value, threshold, "
        "severity, state, raised_at_utc, acknowledged_at_utc, resolved_at_utc "
        "FROM alarms "
        "WHERE device_id = :device_id AND metric_key = :metric_key "
        "AND state != :resolved_state "
        "ORDER BY raised_at_utc DESC LIMIT 1"));
    query.bindValue(
        QStringLiteral(":device_id"),
        deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), metricKey);
    query.bindValue(
        QStringLiteral(":resolved_state"),
        static_cast<int>(AlarmState::Resolved));

    if (!query.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot load active alarm: %1")
                                .arg(query.lastError().text());
        }
        return std::nullopt;
    }

    if (!query.next()) {
        return std::nullopt;
    }

    return decodeAlarm(query);
}

namespace {

QString visitAlarms(const QString &path, const AlarmFilter &filter, bool paged,
                    const SqliteAlarmRepository::Visitor &visit)
{
    if (filter.from.isValid() && filter.until.isValid() && filter.from >= filter.until)
        return QStringLiteral("Invalid alarm period.");
    SqliteDatabase db(path);
    QString error;
    if (!db.openReadOnly(&error))
        return error;
    QString sql = QStringLiteral(
        "SELECT a.id,a.device_id,a.metric_key,a.measured_value,a.threshold,a.severity,a.state,"
        "a.raised_at_utc,a.acknowledged_at_utc,a.resolved_at_utc,COALESCE(d.name,a.device_id) "
        "FROM alarms a LEFT JOIN devices d ON d.id=a.device_id WHERE 1=1");
    QVariantList args;
    if (!filter.deviceId.isNull()) {
        sql += " AND a.device_id=?";
        args << filter.deviceId.toString(QUuid::WithoutBraces);
    }
    if (filter.severity) {
        sql += " AND a.severity=?";
        args << static_cast<int>(*filter.severity);
    }
    if (filter.state) {
        sql += " AND a.state=?";
        args << static_cast<int>(*filter.state);
    }
    if (filter.from.isValid()) {
        sql += " AND a.raised_at_utc>=?";
        args << timestamp(filter.from);
    }
    if (filter.until.isValid()) {
        sql += " AND a.raised_at_utc<?";
        args << timestamp(filter.until);
    }
    if (filter.before) {
        sql += " AND (a.raised_at_utc,a.id)<(?,?)";
        args << timestamp(filter.before->raisedAt) << filter.before->id.toString(QUuid::WithoutBraces);
    }
    sql += " ORDER BY a.raised_at_utc DESC,a.id DESC";
    if (paged) {
        sql += " LIMIT ?";
        args << filter.limit + 1;
    }
    QSqlQuery query(db.connection());
    query.setForwardOnly(true);
    if (!query.prepare(sql))
        return query.lastError().text();
    for (const auto &arg : args)
        query.addBindValue(arg);
    if (!query.exec())
        return query.lastError().text();
    while (query.next()) {
        if (!visit(AlarmEntry{decodeAlarm(query), query.value(10).toString()}))
            break;
    }
    return query.lastError().isValid() ? query.lastError().text() : QString{};
}

} // namespace

QString SqliteAlarmRepository::visitAll(const QString &path, AlarmFilter filter, const Visitor &visit)
{
    filter.before.reset();
    return visitAlarms(path, filter, false, visit);
}

AlarmPage SqliteAlarmRepository::readPage(const QString &path, const AlarmFilter &filter)
{
    if (filter.limit < 1 || filter.limit > 500)
        return {.error = QStringLiteral("Invalid alarm page size.")};
    AlarmPage page;
    page.error = visitAlarms(path, filter, true, [&](const AlarmEntry &entry) {
        if (page.entries.size() == filter.limit) {
            const auto &last = page.entries.last().alarm;
            page.next = AlarmCursor{last.raisedAt, last.id};
            return false;
        }
        page.entries.append(entry);
        return true;
    });
    return page;
}

} // namespace equipment
