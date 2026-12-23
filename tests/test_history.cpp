#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/HistoryViewModel.h"

#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <atomic>

using namespace equipment;

/// Exercises filtered history queries, chart sampling and asynchronous delivery.
class HistoryTest : public QObject {
    Q_OBJECT

    /// Primary sample source.
    const QUuid a = QUuid::createUuid();
    /// Second device for isolation checks.
    const QUuid b = QUuid::createUuid();
    /// Fixed UTC reference for reproducible range boundaries.
    const QDateTime start = QDateTime::fromMSecsSinceEpoch(1700000000000, QTimeZone::UTC);

private slots:
    /// Checks that chart downsampling retains spikes and full-range statistics.
    void boundedChartPreservesSpikes()
    {
        SqliteDatabase db(QStringLiteral(":memory:"));
        QVERIFY(db.open());
        SqliteTelemetryRepository repo(&db);
        QList<TelemetrySample> rows;
        constexpr int count = 300000;
        rows.reserve(count);
        for (int i = 0; i < count; ++i) {
            const double value = i == 502 ? 110 : i == 503 ? -10 : 50;
            rows.append(TelemetrySample{a, QStringLiteral("temp"), value,
                                        QStringLiteral("C"), start.addMSecs(i)});
        }
        QVERIFY(repo.saveBatch(rows));
        QVERIFY(repo.save({a, "temp", 150, "F", start}));
        TelemetryFilter filter;
        filter.chart = true;
        filter.deviceId = a;
        filter.metricKey = "temp";
        filter.unit = "C";
        filter.from = start;
        filter.until = start.addMSecs(count);
        const auto page = repo.history(filter);
        QVERIFY2(page.error.isEmpty(), qPrintable(page.error));
        QCOMPARE(page.statistics.size(), 1);
        const auto &summary = page.statistics.first();
        QCOMPARE(summary.count, count);
        QCOMPARE(summary.minimum, -10.);
        QCOMPARE(summary.maximum, 110.);
        QCOMPARE(summary.average, 50.);
        QVERIFY(!page.next);
        QVERIFY(page.samples.size() <= 4 * TelemetryFilter::chartBuckets);
        QVERIFY(page.samples.size() >= 4);
        QCOMPARE(page.samples.first().timestamp, start);
        QCOMPARE(page.samples[1].value, 110.);
        QCOMPARE(page.samples[2].value, -10.);
        QCOMPARE(page.samples.last().timestamp, start.addMSecs(count - 1));
        filter.from = start.addMSecs(500);
        filter.until = start.addMSecs(510);
        QCOMPARE(repo.history(filter).samples.size(), 10);
    }

    /// Checks device, metric and time filters and grouped summaries.
    void filtersAndStatistics()
    {
        SqliteDatabase db(QStringLiteral(":memory:"));
        QVERIFY(db.open());
        SqliteTelemetryRepository repo(&db);
        QVERIFY(repo.saveBatch({
            {a, "temp", -1, "C", start.addMSecs(-1)},
            {a, "temp", 2, "C", start},
            {a, "temp", 6, "C", start.addMSecs(1)},
            {a, "temp", 40, "F", start},
            {b, "temp", 12, "C", start},
            {a, "voltage", 5, "V", start},
            {a, "temp", 20, "C", start.addMSecs(2)}}));

        TelemetryFilter filter;
        filter.from = start.toOffsetFromUtc(7200);
        filter.until = start.addMSecs(2);
        QCOMPARE(repo.history(filter).statistics.size(), 4);
        filter.metricKey = "temp";
        QCOMPARE(repo.history(filter).samples.size(), 4);
        filter.deviceId = a;
        filter.limit = 1;
        const auto page = repo.history(filter);
        QVERIFY2(page.error.isEmpty(), qPrintable(page.error));
        QCOMPARE(page.samples.size(), 1);
        QCOMPARE(page.samples.first().value, 6.);
        QCOMPARE(page.statistics.size(), 2);
        const auto &stat = page.statistics.first();
        QCOMPARE(stat.unit, "C");
        QCOMPARE(stat.count, 2);
        QCOMPARE(stat.minimum, 2.);
        QCOMPARE(stat.maximum, 6.);
        QCOMPARE(stat.average, 4.);
        QVERIFY(page.next.has_value());
        auto continuation = filter;
        continuation.cursor = page.next;
        const auto second = repo.history(continuation);
        QVERIFY(second.error.isEmpty());
        QVERIFY(second.statistics.isEmpty());
        QCOMPARE(second.samples.size(), 1);
        QCOMPARE(second.samples.first().value, 40.);
        continuation.cursor = second.next;
        const auto third = repo.history(continuation);
        QCOMPARE(third.samples.size(), 1);
        QCOMPARE(third.samples.first().value, 2.);
        QVERIFY(!third.next);
        filter.metricKey.clear();
        QCOMPARE(repo.history(filter).statistics.size(), 3);
        filter.metricKey = "' OR 1=1 --";
        const auto empty = repo.history(filter);
        QVERIFY(empty.error.isEmpty() && empty.samples.isEmpty() && empty.statistics.isEmpty());
        filter.limit = 0;
        QVERIFY(!repo.history(filter).error.isEmpty());
        filter.limit = TelemetryFilter::maxPageSize + 1;
        QVERIFY(!repo.history(filter).error.isEmpty());
        filter.limit = 2;
        filter.until = start;
        QVERIFY(!repo.history(filter).error.isEmpty());
        QCOMPARE(SqliteTelemetryRepository(&db, start.addMSecs(1)).history({}).samples.size(), 2);
    }

    /// Verifies stable cursor navigation during concurrent insertions.
    void pagesDuringWrites()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("history.sqlite");
        SqliteDatabase db(path);
        QVERIFY(db.open());
        SqliteTelemetryRepository repo(&db);
        QList<TelemetrySample> rows;
        for (int i = 0; i < 10000; ++i)
            rows.append(TelemetrySample{a, "temp", double(i), "C", start});
        QVERIFY(repo.saveBatch(rows));
        const auto connections = QSqlDatabase::connectionNames();
        std::atomic_bool offThread{false};
        HistoryService service([&](const TelemetryFilter &filter) {
            offThread = QThread::currentThread() != thread();
            return SqliteTelemetryRepository::readPage(path, filter);
        });
        HistoryViewModel model(service);
        model.load(a, "temp", {}, {}, 5000);
        QVERIFY(model.loading());
        QTRY_VERIFY(!model.loading());
        QVERIFY2(model.errorMessage().isEmpty(), qPrintable(model.errorMessage()));
        QVERIFY(offThread.load());
        QCOMPARE(model.samples().size(), 5000);
        QCOMPARE(model.statistics().first().toMap()["count"].toInt(), 10000);
        QVERIFY(model.hasNext());
        QVERIFY(repo.save({a, "temp", -2, "C", start.addSecs(-1)}));
        QVERIFY(repo.save({a, "temp", 10000, "C", start}));
        model.nextPage();
        QTRY_VERIFY(!model.loading());
        QCOMPARE(model.pageNumber(), 2);
        QVERIFY(!model.hasNext() && model.hasPrevious());
        QCOMPARE(model.samples().size(), 5000);
        QCOMPARE(model.samples().first().toMap()["value"].toDouble(), 4999.);
        QCOMPARE(model.samples().last().toMap()["value"].toDouble(), 0.);
        model.previousPage();
        QTRY_VERIFY(!model.loading());
        QCOMPARE(model.pageNumber(), 1);
        QCOMPARE(model.samples().first().toMap()["value"].toDouble(), 9999.);
        QCOMPARE(model.statistics().first().toMap()["count"].toInt(), 10000);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        model.load(a, "temp", {}, {}, 1);
        QTRY_VERIFY(!model.loading());
        QCOMPARE(model.statistics().first().toMap()["count"].toInt(), 10002);
    }

    /// Checks stale reply suppression and read-only open failures.
    void supersededRequestAndMissingDatabase()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("missing.sqlite");
        QSemaphore started, resume;
        HistoryService service([&](const TelemetryFilter &filter) {
            if (filter.deviceId == a) {
                started.release();
                resume.tryAcquire(1, 3000);
                return TelemetryPage{};
            }
            return SqliteTelemetryRepository::readPage(path, filter);
        });
        HistoryViewModel model(service);
        QSignalSpy spy(&service, &HistoryService::pageReady);
        model.load(a, {}, {}, {});
        QVERIFY(started.tryAcquire(1, 2000));
        model.load(b, {}, {}, {});
        resume.release();
        QTRY_VERIFY(!model.loading());
        QCOMPARE(spy.count(), 1);
        QVERIFY(!model.errorMessage().isEmpty());
        QVERIFY(!QFileInfo::exists(path));
    }
};

QTEST_GUILESS_MAIN(HistoryTest)
#include "test_history.moc"
