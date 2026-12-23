#include "app/ExportController.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteDeviceRepository.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/AlarmHistoryViewModel.h"
#include "presentation/HistoryViewModel.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace equipment;

/// Verifies streaming exports against temporary SQLite databases.
class TestCsvExport final : public QObject {
    Q_OBJECT

    /// Reads the exported bytes for exact CSV comparisons.
    static QByteArray contents(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }

private slots:
    /// Checks raw row counts, escaping and selection capture across metric changes.
    void exportsRawSelectionAndAllMetrics()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("monitor.sqlite");
        SqliteDatabase db(path);
        QVERIFY(db.open());
        SqliteDeviceRepository devices(&db);
        auto device = devices.devices().first();
        device.name = QStringLiteral("=Pump, \"A\"\n\u041e\u0434\u0438\u043d");
        QVERIFY(devices.save(device));
        const auto start = QDateTime::currentDateTimeUtc().addSecs(-60);
        const auto end = start.addSecs(10);
        QList<TelemetrySample> rows;
        for (int i = 0; i < 6000; ++i)
            rows.append(TelemetrySample{device.id, "temperature", -12.75, "\u00b0C", start.addMSecs(i)});
        rows.append(TelemetrySample{device.id, "temperature", 42, "\u00b0C", end});
        rows.append(TelemetrySample{device.id, "temperature", 42, "\u00b0C", start.addMSecs(-1)});
        rows.append(TelemetrySample{QUuid::createUuid(), "temperature", 42, "\u00b0C", start});
        rows.append(TelemetrySample{device.id, "pressure", 3.25, "bar", start});
        QVERIFY(SqliteTelemetryRepository(&db).saveBatch(rows));

        HistoryService service([path](const TelemetryFilter &filter) {
            return SqliteTelemetryRepository::readPage(path, filter);
        });
        HistoryViewModel history(service);
        AlarmHistoryViewModel alarms([path](const AlarmFilter &filter) {
            return SqliteAlarmRepository::readPage(path, filter);
        });
        ExportController controller(path, 30, history, alarms);
        QSignalSpy finished(&controller, &ExportController::finished);
        history.loadChart(device.id, "temperature", "\u00b0C", start, end);
        QTRY_VERIFY(!history.loading());
        QVERIFY(history.samples().size() <= 1200);
        const auto output = dir.filePath("samples.csv");
        QVERIFY(controller.prepareTelemetry(false));
        controller.save(QUrl::fromLocalFile(output));
        QVERIFY(controller.busy());
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY2(finished.first()[2].toString().isEmpty(), qPrintable(finished.first()[2].toString()));
        QCOMPARE(finished.first()[0].toLongLong(), 6000);
        const auto data = contents(output);
        QCOMPARE(data.count("\r\n"), 6001);
        QVERIFY(data.startsWith("timestamp_utc,device_id,device_name,metric_key,value,unit\r\n"));
        QVERIFY(data.contains(QStringLiteral("\"'=Pump, \"\"A\"\"\n\u041e\u0434\u0438\u043d\"").toUtf8()));
        QVERIFY(data.contains(QStringLiteral(",\"temperature\",-12.75,\"\u00b0C\"\r\n").toUtf8()));
        QVERIFY(!data.contains("pressure"));
        QVERIFY(controller.prepareTelemetry(true));
        history.loadChart(device.id, "pressure", "bar", start, end);
        controller.save(QUrl::fromLocalFile(output));
        QTRY_COMPARE(finished.count(), 2);
        QCOMPARE(finished.last()[0].toLongLong(), 6001);
        QVERIFY(contents(output).contains("\"pressure\",3.25,\"bar\""));
    }

    /// Checks journal filters and exports beyond the visible page.
    void exportsAllMatchingAlarmPages()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("monitor.sqlite");
        SqliteDatabase db(path);
        QVERIFY(db.open());
        SqliteAlarmRepository repository(&db);
        Alarm event;
        event.deviceId = SqliteDeviceRepository(&db).devices().first().id;
        event.metricKey = "voltage";
        event.threshold = 12;
        event.measuredValue = 15.125;
        event.state = AlarmState::Resolved;
        event.severity = AlarmSeverity::Critical;
        event.raisedAt = QDateTime::fromString("2026-03-10T00:00:00.123Z", Qt::ISODateWithMs);
        event.acknowledgedAt = event.raisedAt.addSecs(1);
        event.resolvedAt = event.raisedAt.addMSecs(2510);
        const auto id = event.deviceId;
        const auto add = [&] {
            event.id = QUuid::createUuid();
            return repository.save(event);
        };
        for (int i = 0; i < 70; ++i)
            QVERIFY(add());
        event.deviceId = QUuid::createUuid();
        QVERIFY(add());
        event.deviceId = id;
        event.severity = AlarmSeverity::Warning;
        QVERIFY(add());
        event.severity = AlarmSeverity::Critical;
        event.state = AlarmState::Active;
        QVERIFY(add());
        event.state = AlarmState::Resolved;
        event.raisedAt = event.raisedAt.addDays(7);
        QVERIFY(add());

        HistoryService service([](const TelemetryFilter &) { return TelemetryPage{}; });
        HistoryViewModel history(service);
        AlarmHistoryViewModel alarms([path](const AlarmFilter &filter) {
            return SqliteAlarmRepository::readPage(path, filter);
        });
        ExportController controller(path, 30, history, alarms);
        alarms.search(id.toString(), 2, 2, "2026-03-09", "2026-03-12");
        QTRY_VERIFY(!alarms.loading());
        QCOMPARE(alarms.entries().size(), 50);
        alarms.nextPage();
        QTRY_VERIFY(!alarms.loading());
        QCOMPARE(alarms.entries().size(), 20);
        QVERIFY(controller.prepareAlarms());
        QSignalSpy finished(&controller, &ExportController::finished);
        const auto output = dir.filePath("alarms.csv");
        controller.save(QUrl::fromLocalFile(output));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.first()[0].toLongLong(), 70);
        const auto data = contents(output);
        QCOMPARE(data.count("\r\n"), 71);
        QCOMPARE(data.count("Critical,Resolved,2026-03-10T00:00:00.123Z,2026-03-10T00:00:01.123Z,2026-03-10T00:00:02.633Z,2510\r\n"), 70);
        alarms.search({}, -1, -1, "invalid", {});
        QVERIFY(!controller.prepareAlarms());
    }

    /// Verifies that failed and cancelled writes leave the previous file intact.
    void failureAndCancellationPreserveDestination()
    {
        QTemporaryDir dir;
        const auto output = dir.filePath("existing.csv");
        QFile file(output);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("original");
        file.close();
        std::atomic_bool stop{false};
        const auto path = dir.filePath("monitor.sqlite");
        QVERIFY(!CsvExporter::save(path, output, AlarmFilter{}, stop).error.isEmpty());
        QCOMPARE(contents(output), QByteArray("original"));
        SqliteDatabase db(path);
        QVERIFY(db.open());
        stop.store(true);
        QVERIFY(!CsvExporter::save(path, output, AlarmFilter{}, stop).error.isEmpty());
        QCOMPARE(contents(output), QByteArray("original"));
        stop.store(false);
        const auto empty = CsvExporter::save(path, output, AlarmFilter{}, stop);
        QVERIFY(empty.error.isEmpty());
        QCOMPARE(empty.count, 0);
        QCOMPARE(contents(output).count("\r\n"), 1);
    }
};

QTEST_GUILESS_MAIN(TestCsvExport)
#include "test_csv_export.moc"
