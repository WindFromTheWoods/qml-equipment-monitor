/**
 * @file SqliteTelemetryRepository.cpp
 * @brief Implements telemetry persistence with Qt SQL and SQLite.
 */

#include "infrastructure/SqliteTelemetryRepository.h"

#include "infrastructure/SqliteDatabase.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QtGlobal>
#include <algorithm>
#include <array>

namespace equipment {

namespace {

// Keep first, low, high and last in acquisition order, including tied timestamps.
// The forward-only query never materializes the full series in the client.
TelemetryPage readChart(QSqlQuery &query, const TelemetryFilter &filter)
{
    struct Point {
        qint64 index;
        QDateTime time;
        double value;
    };
    TelemetryPage page;
    TelemetryStatistics stats{filter.deviceId, filter.metricKey, filter.unit, 0, 0, 0, 0};
    const double duration = filter.from.msecsTo(filter.until);
    int bucket = -1;
    std::array<Point, 4> points{};
    const auto flush = [&] {
        if (bucket < 0)
            return;
        if (points[1].index > points[2].index)
            std::swap(points[1], points[2]);
        qint64 previous = -1;
        for (const auto &p : points) {
            if (p.index != previous)
                page.samples.append(TelemetrySample{filter.deviceId, filter.metricKey,
                                                    p.value, filter.unit, p.time});
            previous = p.index;
        }
    };

    while (query.next()) {
        const auto time = QDateTime::fromString(query.value(0).toString(), Qt::ISODateWithMs);
        const double value = query.value(1).toDouble();
        const Point point{stats.count, time, value};
        const int next = int(filter.from.msecsTo(time) / duration * TelemetryFilter::chartBuckets);
        if (next != bucket) {
            flush();
            bucket = next;
            points.fill(point);
        } else {
            if (value < points[1].value)
                points[1] = point;
            if (value > points[2].value)
                points[2] = point;
            points[3] = point;
        }
        stats.minimum = stats.count ? std::min(stats.minimum, value) : value;
        stats.maximum = stats.count ? std::max(stats.maximum, value) : value;
        ++stats.count;
        stats.average += (value - stats.average) / stats.count;
    }
    if (query.lastError().isValid())
        return {.error = query.lastError().text()};
    flush();
    if (stats.count)
        page.statistics.append(stats);
    return page;
}

} // namespace

SqliteTelemetryRepository::SqliteTelemetryRepository(
    SqliteDatabase *database, const QDateTime &historyStart)
    : m_database(database)
    , m_historyStart(historyStart.isValid()
              ? historyStart.toUTC().toString(Qt::ISODateWithMs)
              : QStringLiteral(""))
{
    Q_ASSERT(m_database != nullptr);
}

TelemetryPage SqliteTelemetryRepository::readPage(const QString &path,
                                                  const TelemetryFilter &filter,
                                                  const QDateTime &historyStart)
{
    SqliteDatabase database(path);
    QString error;
    if (!database.openReadOnly(&error))
        return {.error = error};
    auto connection = database.connection();
    if (!connection.transaction())
        return {.error = connection.lastError().text()};
    auto page = SqliteTelemetryRepository(&database, historyStart).history(filter);
    if (!connection.commit())
        return {.error = connection.lastError().text()};
    return page;
}

TelemetryPage SqliteTelemetryRepository::history(const TelemetryFilter &filter) const
{
    const auto &cursor = filter.cursor;
    if (filter.chart && (cursor || filter.deviceId.isNull() || filter.metricKey.isEmpty()
                         || filter.unit.isEmpty() || !filter.from.isValid() || !filter.until.isValid()))
        return {.error = QStringLiteral("Select a single series and time range for the chart.")};
    if (filter.limit < 1 || filter.limit > TelemetryFilter::maxPageSize
        || (filter.from.isValid() && filter.until.isValid() && filter.from >= filter.until)
        || (cursor && (cursor->timestamp.isValid() != (cursor->id > 0)
                       || cursor->id < 0 || cursor->snapshotId <= 0
                       || cursor->id > cursor->snapshotId))) {
        return {.error = QStringLiteral("Invalid history range, page size or cursor.")};
    }

    const auto utc = [](const QDateTime &date) {
        return date.toUTC().toString(Qt::ISODateWithMs);
    };
    QString where = QStringLiteral(" FROM telemetry_samples WHERE timestamp_utc >= :start");
    QVariantMap bindings{{QStringLiteral(":start"), qMax(m_historyStart, utc(filter.from))}};
    if (filter.until.isValid()) {
        where += QStringLiteral(" AND timestamp_utc < :end");
        bindings.insert(QStringLiteral(":end"), utc(filter.until));
    }
    if (!filter.deviceId.isNull()) {
        where += QStringLiteral(" AND device_id = :device");
        bindings.insert(QStringLiteral(":device"), filter.deviceId.toString(QUuid::WithoutBraces));
    }
    if (!filter.metricKey.isEmpty()) {
        where += QStringLiteral(" AND metric_key = :metric");
        bindings.insert(QStringLiteral(":metric"), filter.metricKey);
    }

    QSqlQuery query(m_database->connection());
    query.setForwardOnly(true);
    const auto execute = [&](const QString &sql) {
        if (!query.prepare(sql))
            return false;
        for (auto it = bindings.cbegin(); it != bindings.cend(); ++it)
            query.bindValue(it.key(), it.value());
        return query.exec();
    };
    const auto failure = [&] {
        return TelemetryPage{.error = QStringLiteral("Cannot read history: %1")
                                          .arg(query.lastError().text())};
    };

    if (filter.chart) {
        bindings.insert(QStringLiteral(":unit"), filter.unit);
        if (!execute(QStringLiteral("SELECT timestamp_utc, value") + where
                     + QStringLiteral(" AND unit = :unit ORDER BY timestamp_utc, id")))
            return failure();
        return readChart(query, filter);
    }

    TelemetryPage page;
    qint64 snapshotId = 0;
    if (!cursor) {
        // Capture the largest matching ID during aggregation. Even backdated
        // samples inserted afterwards are excluded until the next refresh.
        if (!execute(QStringLiteral("SELECT device_id, metric_key, unit, COUNT(*), "
                                    "MIN(value), MAX(value), AVG(value), MAX(id)")
                     + where + QStringLiteral(" GROUP BY device_id, metric_key, unit "
                                              "ORDER BY device_id, metric_key, unit")))
            return failure();
        while (query.next()) {
            page.statistics.append(TelemetryStatistics{
                QUuid(query.value(0).toString()), query.value(1).toString(),
                query.value(2).toString(), query.value(3).toLongLong(),
                query.value(4).toDouble(), query.value(5).toDouble(), query.value(6).toDouble()});
            snapshotId = qMax(snapshotId, query.value(7).toLongLong());
        }
        if (query.lastError().isValid())
            return failure();
        if (page.statistics.isEmpty())
            return page;
        query.finish();
    } else {
        snapshotId = cursor->snapshotId;
        if (cursor->id > 0) {
            where += QStringLiteral(" AND (timestamp_utc, id) < (:time, :id)");
            bindings.insert(QStringLiteral(":time"), utc(cursor->timestamp));
            bindings.insert(QStringLiteral(":id"), cursor->id);
        }
    }

    bindings.insert(QStringLiteral(":snapshot"), snapshotId);
    bindings.insert(QStringLiteral(":limit"), filter.limit + 1);
    if (!execute(QStringLiteral("SELECT device_id, metric_key, value, unit, timestamp_utc, id")
                 + where + QStringLiteral(" AND id <= :snapshot "
                                          "ORDER BY timestamp_utc DESC, id DESC LIMIT :limit")))
        return failure();

    qint64 lastId = 0;
    while (query.next()) {
        if (page.samples.size() == filter.limit) {
            page.next = TelemetryCursor{page.samples.last().timestamp, lastId, snapshotId};
            break;
        }
        page.samples.append(TelemetrySample{
            QUuid(query.value(0).toString()), query.value(1).toString(),
            query.value(2).toDouble(), query.value(3).toString(),
            QDateTime::fromString(query.value(4).toString(), Qt::ISODateWithMs).toUTC()});
        lastId = query.value(5).toLongLong();
    }
    if (query.lastError().isValid())
        return failure();
    return page;
}

qint64 SqliteTelemetryRepository::deleteExpiredBatch(
    const QDateTime &cutoff,
    int limit,
    QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    if (!cutoff.isValid() || limit <= 0) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Invalid telemetry retention cutoff or batch size.");
        }
        return -1;
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "DELETE FROM telemetry_samples WHERE id IN ("
        "SELECT id FROM telemetry_samples WHERE timestamp_utc < :cutoff "
        "ORDER BY timestamp_utc, id LIMIT :batch_size)"));
    query.bindValue(QStringLiteral(":cutoff"), cutoff.toUTC().toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":batch_size"), limit);
    if (!query.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot delete expired telemetry: %1")
                                .arg(query.lastError().text());
        }
        return -1;
    }
    return query.numRowsAffected();
}

bool SqliteTelemetryRepository::save(
    const TelemetrySample &sample,
    QString *errorMessage)
{
    return saveBatch(QList<TelemetrySample>{sample}, errorMessage);
}

bool SqliteTelemetryRepository::saveBatch(
    const QList<TelemetrySample> &samples,
    QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    if (samples.isEmpty()) {
        return true;
    }

    QSqlDatabase connection = m_database->connection();
    if (!connection.transaction()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot start telemetry batch transaction: %1")
                                .arg(connection.lastError().text());
        }
        return false;
    }

    QSqlQuery query(connection);
    query.prepare(QStringLiteral(
        "INSERT INTO telemetry_samples("
        "device_id, metric_key, value, unit, timestamp_utc) "
        "VALUES(:device_id, :metric_key, :value, :unit, :timestamp_utc)"));

    for (const TelemetrySample &sample : samples) {
        query.bindValue(
            QStringLiteral(":device_id"),
            sample.deviceId.toString(QUuid::WithoutBraces));
        query.bindValue(QStringLiteral(":metric_key"), sample.metricKey);
        query.bindValue(QStringLiteral(":value"), sample.value);
        query.bindValue(QStringLiteral(":unit"), sample.unit);
        query.bindValue(
            QStringLiteral(":timestamp_utc"),
            sample.timestamp.toUTC().toString(Qt::ISODateWithMs));

        if (!query.exec()) {
            connection.rollback();
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("Cannot persist telemetry batch: %1")
                                    .arg(query.lastError().text());
            }
            return false;
        }
    }

    query.finish();
    if (!connection.commit()) {
        connection.rollback();
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot commit telemetry batch: %1")
                                .arg(connection.lastError().text());
        }
        return false;
    }

    return true;
}

QList<TelemetrySample> SqliteTelemetryRepository::recentSamples(
    const QUuid &deviceId,
    const QString &metricKey,
    qsizetype limit,
    QString *errorMessage) const
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    QList<TelemetrySample> samples;
    if (limit <= 0) {
        return samples;
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "SELECT device_id, metric_key, value, unit, timestamp_utc "
        "FROM telemetry_samples "
        "WHERE device_id = :device_id AND metric_key = :metric_key "
        "AND timestamp_utc >= :history_start "
        "ORDER BY timestamp_utc DESC, id DESC LIMIT :limit"));
    query.bindValue(QStringLiteral(":history_start"), m_historyStart);
    query.bindValue(
        QStringLiteral(":device_id"),
        deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), metricKey);
    query.bindValue(QStringLiteral(":limit"), static_cast<qlonglong>(limit));

    if (!query.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot load telemetry history: %1")
                                .arg(query.lastError().text());
        }
        return {};
    }

    while (query.next()) {
        samples.prepend(TelemetrySample{
            .deviceId = QUuid(query.value(0).toString()),
            .metricKey = query.value(1).toString(),
            .value = query.value(2).toDouble(),
            .unit = query.value(3).toString(),
            .timestamp = QDateTime::fromString(
                             query.value(4).toString(),
                             Qt::ISODateWithMs)
                             .toUTC(),
        });
    }

    return samples;
}

qint64 SqliteTelemetryRepository::sampleCount(
    const QUuid &deviceId,
    const QString &metricKey,
    QString *errorMessage) const
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM telemetry_samples "
        "WHERE device_id = :device_id AND metric_key = :metric_key "
        "AND timestamp_utc >= :history_start"));
    query.bindValue(QStringLiteral(":history_start"), m_historyStart);
    query.bindValue(
        QStringLiteral(":device_id"),
        deviceId.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":metric_key"), metricKey);

    if (!query.exec() || !query.next()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot count telemetry samples: %1")
                                .arg(query.lastError().text());
        }
        return 0;
    }

    return query.value(0).toLongLong();
}

} // namespace equipment
