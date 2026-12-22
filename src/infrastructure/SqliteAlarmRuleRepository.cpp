#include "infrastructure/SqliteAlarmRuleRepository.h"

#include "infrastructure/SqliteDatabase.h"

#include <QSqlError>
#include <QSqlQuery>

#include <cmath>

namespace equipment {
namespace {

bool validKey(const QUuid &deviceId, const QString &metricKey, QString *error)
{
    if (error) {
        error->clear();
    }
    if (deviceId.isNull() || metricKey.trimmed().isEmpty()) {
        if (error) {
            *error = QStringLiteral("Invalid alarm rule device ID or metric.");
        }
        return false;
    }
    return true;
}

bool validRule(const AlarmRule &rule)
{
    return std::isfinite(rule.threshold) && std::isfinite(rule.hysteresis)
        && rule.hysteresis >= 0 && rule.delayMs >= 0
        && rule.operation >= ComparisonOperation::GreaterThan
        && rule.operation <= ComparisonOperation::LessThanOrEqual
        && rule.severity >= AlarmSeverity::Information
        && rule.severity <= AlarmSeverity::Critical;
}

std::optional<AlarmRule> decodeRule(const QSqlQuery &query, QString *error)
{
    AlarmRule result;
    result.metricKey = query.value(5).toString();
    result.hysteresis = query.value(6).toDouble();
    result.delayMs = query.value(7).toLongLong();
    result.id = query.value(0).toLongLong();
    result.threshold = query.value(1).toDouble();
    result.operation = static_cast<ComparisonOperation>(query.value(2).toInt());
    result.severity = static_cast<AlarmSeverity>(query.value(3).toInt());
    result.enabled = query.value(4).toBool();
    if (!validRule(result)) {
        if (error) {
            *error = QStringLiteral("Invalid stored alarm rule %1.").arg(result.id);
        }
        return std::nullopt;
    }
    return result;
}

} // namespace

SqliteAlarmRuleRepository::SqliteAlarmRuleRepository(SqliteDatabase *database)
    : m_database(database)
{
    Q_ASSERT(m_database);
}

std::optional<AlarmRule> SqliteAlarmRuleRepository::rule(
    const QUuid &deviceId, const QString &metricKey, QString *error) const
{
    if (!validKey(deviceId, metricKey, error)) {
        return std::nullopt;
    }
    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "SELECT id,threshold,comparison,severity,enabled,metric_key,hysteresis,delay_ms FROM alarm_rules "
        "WHERE device_id=:device_id AND metric_key=:metric_key"));
    query.bindValue(QStringLiteral(":device_id"), deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), metricKey);
    if (!query.exec() || !query.next()) {
        if (error && query.lastError().isValid()) {
            *error = QStringLiteral("Cannot load alarm rule: %1").arg(query.lastError().text());
        }
        return std::nullopt;
    }

    return decodeRule(query, error);
}

QList<AlarmRule> SqliteAlarmRuleRepository::rulesForDevice(const QUuid &deviceId, QString *error) const
{
    if (error)
        error->clear();
    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "SELECT id,threshold,comparison,severity,enabled,metric_key,hysteresis,delay_ms FROM alarm_rules "
        "WHERE device_id=:device_id ORDER BY metric_key"));
    query.bindValue(QStringLiteral(":device_id"), deviceId.toString(QUuid::WithoutBraces));
    QList<AlarmRule> result;
    if (query.exec()) {
        while (query.next()) {
            const auto rule = decodeRule(query, error);
            if (!rule)
                return {};
            result.append(*rule);
        }
        if (!query.lastError().isValid())
            return result;
    }
    if (error)
        *error = query.lastError().text();
    return {};
}

bool SqliteAlarmRuleRepository::save(
    const QUuid &deviceId, const AlarmRule &rule, QString *error)
{
    if (!validKey(deviceId, rule.metricKey, error)) {
        return false;
    }
    if (!validRule(rule)) {
        if (error) {
            *error = QStringLiteral("Invalid alarm rule.");
        }
        return false;
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "INSERT INTO alarm_rules(device_id,metric_key,threshold,comparison,severity,enabled,hysteresis,delay_ms) "
        "VALUES(:device_id,:metric_key,:threshold,:comparison,:severity,:enabled,:hysteresis,:delay) "
        "ON CONFLICT(device_id,metric_key) DO UPDATE SET "
        "threshold=excluded.threshold, comparison=excluded.comparison, "
        "severity=excluded.severity, enabled=excluded.enabled, "
        "hysteresis=excluded.hysteresis, delay_ms=excluded.delay_ms"));
    query.bindValue(":hysteresis", rule.hysteresis);
    query.bindValue(":delay", rule.delayMs);
    query.bindValue(QStringLiteral(":device_id"), deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), rule.metricKey);
    query.bindValue(QStringLiteral(":threshold"), rule.threshold);
    query.bindValue(QStringLiteral(":comparison"), static_cast<int>(rule.operation));
    query.bindValue(QStringLiteral(":severity"), static_cast<int>(rule.severity));
    query.bindValue(QStringLiteral(":enabled"), rule.enabled);
    if (!query.exec()) {
        if (error) {
            *error = QStringLiteral("Cannot save alarm rule: %1").arg(query.lastError().text());
        }
        return false;
    }
    return true;
}

bool SqliteAlarmRuleRepository::remove(
    const QUuid &deviceId, const QString &metricKey, QString *error)
{
    if (!validKey(deviceId, metricKey, error)) {
        return false;
    }
    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "DELETE FROM alarm_rules WHERE device_id=:device_id AND metric_key=:metric_key"));
    query.bindValue(QStringLiteral(":device_id"), deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), metricKey);
    if (!query.exec()) {
        if (error) {
            *error = QStringLiteral("Cannot remove alarm rule: %1").arg(query.lastError().text());
        }
        return false;
    }
    return true;
}

} // namespace equipment
