#include "infrastructure/CsvExporter.h"

#include "domain/MetricCatalog.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"

#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>

namespace equipment {
namespace {

QString field(QString text)
{
    // Quoting handles delimiters. A leading apostrophe also protects user-entered
    // names from formula interpretation when imported into a spreadsheet.
    const auto trimmed = text.trimmed();
    if (!trimmed.isEmpty() && QStringLiteral("=+-@").contains(trimmed.front()))
        text.prepend('\'');
    text.replace("\"", "\"\"");
    return '"' + text + '"';
}

QString number(double value)
{
    return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

QString utc(const QDateTime &date)
{
    return date.toUTC().toString(Qt::ISODateWithMs);
}

class Output {
public:
    Output(QSaveFile &file, const std::atomic_bool &stop) : file(file), stop(stop) {}

    bool line(const QStringList &columns)
    {
        if (stop.load())
            return false;
        const auto data = (columns.join(',') + "\r\n").toUtf8();
        if (file.write(data) != data.size()) {
            error = file.errorString();
            return false;
        }
        ++lines;
        return true;
    }

    QString error;
    qint64 lines{0};

private:
    QSaveFile &file;
    const std::atomic_bool &stop;
};

QString telemetry(const QString &path, const TelemetryFilter &filter, Output &output)
{
    if (filter.deviceId.isNull() || !filter.from.isValid() || !filter.until.isValid()
        || filter.from > filter.until)
        return QStringLiteral("Select a device and a valid time range.");

    SqliteDatabase db(path);
    QString error;
    if (!db.openReadOnly(&error))
        return error;

    QString sql = QStringLiteral(
        "SELECT t.timestamp_utc,t.device_id,d.name,t.metric_key,t.value,t.unit "
        "FROM telemetry_samples t LEFT JOIN devices d ON d.id=t.device_id "
        "WHERE t.device_id=? AND t.timestamp_utc>=? AND t.timestamp_utc<?");
    if (!filter.metricKey.isEmpty())
        sql += " AND t.metric_key=?";
    if (!filter.unit.isEmpty())
        sql += " AND t.unit=?";
    sql += " ORDER BY t.timestamp_utc,t.id";
    QSqlQuery query(db.connection());
    query.setForwardOnly(true);
    if (!query.prepare(sql))
        return query.lastError().text();
    query.addBindValue(filter.deviceId.toString(QUuid::WithoutBraces));
    query.addBindValue(utc(filter.from));
    query.addBindValue(utc(filter.until));
    if (!filter.metricKey.isEmpty())
        query.addBindValue(filter.metricKey);
    if (!filter.unit.isEmpty())
        query.addBindValue(filter.unit);
    if (!query.exec())
        return query.lastError().text();

    if (!output.line({"timestamp_utc", "device_id", "device_name", "metric_key", "value", "unit"}))
        return output.error;
    while (query.next()) {
        if (!output.line({query.value(0).toString(), field(query.value(1).toString()),
                          field(query.value(2).toString()), field(query.value(3).toString()),
                          number(query.value(4).toDouble()), field(query.value(5).toString())}))
            break;
    }
    return query.lastError().isValid() ? query.lastError().text() : QString{};
}

QString alarms(const QString &path, const AlarmFilter &filter, Output &output)
{
    if (!output.line({"alarm_id", "device_id", "device_name", "metric_key", "measured_value",
                      "threshold", "unit", "severity", "status", "raised_at_utc",
                      "acknowledged_at_utc", "resolved_at_utc", "duration_ms"}))
        return output.error;
    const QStringList levels{"Information", "Warning", "Critical"};
    const QStringList states{"Active", "Acknowledged", "Resolved"};
    const auto now = QDateTime::currentDateTimeUtc();
    return SqliteAlarmRepository::visitAll(path, filter, [&](const AlarmEntry &entry) {
        const auto &a = entry.alarm;
        QString unit;
        for (const auto &metric : metricCatalog()) {
            if (metric.key == a.metricKey) {
                unit = metric.unit;
                break;
            }
        }
        const auto duration = a.durationMs(now);
        return output.line({a.id.toString(QUuid::WithoutBraces), a.deviceId.toString(QUuid::WithoutBraces),
                            field(entry.deviceName), field(a.metricKey), number(a.measuredValue),
                            number(a.threshold), field(unit), levels.value(int(a.severity)),
                            states.value(int(a.state)), utc(a.raisedAt), utc(a.acknowledgedAt),
                            utc(a.resolvedAt), duration < 0 ? QString{} : QString::number(duration)});
    });
}

} // namespace

ExportResult CsvExporter::save(const QString &databasePath, const QString &destination,
                               const Filter &filter, const std::atomic_bool &cancelled)
{
    if (!destination.endsWith(".csv", Qt::CaseInsensitive)
        || QFileInfo(destination) == QFileInfo(databasePath))
        return {0, QStringLiteral("Choose a CSV file.")};

    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly))
        return {0, file.errorString()};
    Output output(file, cancelled);
    const auto *samples = std::get_if<TelemetryFilter>(&filter);
    const auto error = samples ? telemetry(databasePath, *samples, output)
                               : alarms(databasePath, std::get<AlarmFilter>(filter), output);
    if (cancelled.load())
        return {0, QStringLiteral("Export cancelled.")};
    if (!error.isEmpty() || !output.error.isEmpty())
        return {0, error.isEmpty() ? output.error : error};
    if (!file.commit())
        return {0, file.errorString()};
    return {output.lines - 1, {}};
}

} // namespace equipment
