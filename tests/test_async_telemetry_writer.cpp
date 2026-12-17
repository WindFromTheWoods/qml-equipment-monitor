/******************************************************************************
 * @file    test_async_telemetry_writer.cpp
 * @brief   Contains asynchronous telemetry queue and load integration tests.
 *
 * @author  Zheludchenko Yehor
 * @date    2026-08-30
 * @version 0.1.0
 *
 * @copyright Copyright (c) 2026 Equipment Monitor.
 *
 * Target: Qt 6.8 or newer (C++20)
 ******************************************************************************/

#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"

#include <QCoreApplication>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

namespace equipment {

/**
 * @brief Creates a normalized sample for asynchronous persistence tests.
 *
 * @param[in] deviceId Identifier of the sample producer.
 * @param[in] metricKey Stable metric key.
 * @param[in] value Numeric sample value.
 * @param[in] timestamp UTC sample timestamp.
 *
 * @return A populated telemetry sample.
 */
[[nodiscard]] TelemetrySample telemetrySample(
    const QUuid &deviceId,
    const QString &metricKey,
    double value,
    const QDateTime &timestamp)
{
    return TelemetrySample{
        .deviceId = deviceId,
        .metricKey = metricKey,
        .value = value,
        .unit = metricKey == QStringLiteral("temperature")
            ? QStringLiteral("\u00B0C")
            : QStringLiteral("bar"),
        .timestamp = timestamp,
    };
}

/**
 * @brief Verifies bounded queues, batch writes, and retention under load.
 */
class TestAsyncTelemetryWriter final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Checks bounded expiry across devices and the exact UTC boundary. */
    void deletesOnlyExpiredTelemetry();

    /** @brief Checks startup expiry and periodic retries without incoming telemetry. */
    void expiresIdleHistoryAndRetriesFailures();

    /** @brief Verifies backpressure and acknowledgement targeting under contention. */
    void boundsAlarmQueueAndIgnoresStaleAcknowledgement();

    /** @brief Verifies queue overflow rejection and partial-batch flushing. */
    void rejectsSamplesBeyondQueueCapacity();

    /** @brief Verifies timer-based persistence of an incomplete batch. */
    void flushesPartialBatchOnTimer();

    /** @brief Verifies batched persistence under load. */
    void persistsLargeLoad();
};

void TestAsyncTelemetryWriter::deletesOnlyExpiredTelemetry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteDatabase database(directory.filePath(QStringLiteral("cutoff.sqlite")));
    QString error;
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-3);
    const auto other = QUuid::createUuid();
    const QString pressure = QStringLiteral("pressure");
    Alarm alarm;
    alarm.id = QUuid::createUuid();
    alarm.deviceId = QUuid::createUuid();
    alarm.metricKey = QStringLiteral("temperature");
    alarm.raisedAt = cutoff.addDays(-1);
    QVERIFY2(alarms.save(alarm, &error), qPrintable(error));
    QVERIFY2(telemetry.saveBatch({
        telemetrySample(alarm.deviceId, alarm.metricKey, 85, cutoff.addMSecs(-1)),
        telemetrySample(alarm.deviceId, alarm.metricKey, 75, cutoff),
        telemetrySample(other, pressure, 10, cutoff.addDays(-1)),
        telemetrySample(other, pressure, 11, cutoff.addMSecs(1)),
    }, &error), qPrintable(error));

    SqliteTelemetryRepository history(&database, cutoff);
    QCOMPARE(history.sampleCount(alarm.deviceId, alarm.metricKey), 1);
    const auto restored = history.recentSamples(alarm.deviceId, alarm.metricKey, 10);
    QCOMPARE(restored.size(), 1);
    QCOMPARE(restored.first().timestamp, cutoff);
    QCOMPARE(telemetry.sampleCount(alarm.deviceId, alarm.metricKey), 2);

    QCOMPARE(telemetry.deleteExpiredBatch({}, 10, &error), -1);
    QVERIFY(!error.isEmpty());
    QCOMPARE(telemetry.deleteExpiredBatch(cutoff, 0, &error), -1);
    QVERIFY(!error.isEmpty());
    const auto offsetCutoff = cutoff.toOffsetFromUtc(7200);
    QCOMPARE(telemetry.deleteExpiredBatch(offsetCutoff, 1, &error), 1);
    QCOMPARE(telemetry.deleteExpiredBatch(offsetCutoff, 10, &error), 1);
    QCOMPARE(telemetry.deleteExpiredBatch(offsetCutoff, 10, &error), 0);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto temperatures = telemetry.recentSamples(alarm.deviceId, alarm.metricKey, 10, &error);
    QCOMPARE(temperatures.size(), 1);
    QCOMPARE(temperatures.first().timestamp, cutoff);
    const auto pressures = telemetry.recentSamples(other, pressure, 10, &error);
    QCOMPARE(pressures.size(), 1);
    QCOMPARE(pressures.first().timestamp, cutoff.addMSecs(1));
    const auto current = alarms.activeAlarm(alarm.deviceId, alarm.metricKey, &error);
    QVERIFY2(current.has_value(), qPrintable(error));
    QCOMPARE(current->id, alarm.id);
}

void TestAsyncTelemetryWriter::expiresIdleHistoryAndRetriesFailures()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("idle.sqlite"));
    SqliteDatabase database(path);
    QString error;
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    const auto deviceId = QUuid::createUuid();
    const QString metric = QStringLiteral("temperature");
    const auto now = QDateTime::currentDateTimeUtc();
    const auto expired = telemetrySample(deviceId, metric, 74, now.addDays(-4));
    const auto recent = telemetrySample(deviceId, metric, 75, now.addDays(-2));
    QList<TelemetrySample> backlog(4'001, expired);
    backlog.append(recent);
    QVERIFY2(telemetry.saveBatch(backlog, &error), qPrintable(error));
    {
        AsyncTelemetryWriter writer(path, {.retentionDays = 3, .cleanupIntervalMs = 60'000});
        QVERIFY2(writer.start(&error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(telemetry.sampleCount(deviceId, metric, &error), 1, 2'000);
    }

    AsyncTelemetryWriter writer(path, {.retentionDays = 3, .cleanupIntervalMs = 50});
    QSignalSpy errors(&writer, &ITelemetryWriter::persistenceError);
    QVERIFY2(writer.start(&error), qPrintable(error));
    QSqlQuery query(database.connection());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TRIGGER reject_cleanup BEFORE DELETE ON telemetry_samples "
        "BEGIN SELECT RAISE(ABORT, 'cleanup rejected'); END")));
    QVERIFY2(telemetry.save(expired, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(!errors.isEmpty(), 2'000);
    QVERIFY(errors.first().first().toString().contains(QStringLiteral("cleanup rejected")));
    QCOMPARE(telemetry.sampleCount(deviceId, metric, &error), 2);
    QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_cleanup")));
    QTRY_COMPARE_WITH_TIMEOUT(telemetry.sampleCount(deviceId, metric, &error), 1, 2'000);
    const auto samples = telemetry.recentSamples(deviceId, metric, 10, &error);
    QCOMPARE(samples.size(), 1);
    QCOMPARE(samples.first().timestamp, recent.timestamp);
}

void TestAsyncTelemetryWriter::boundsAlarmQueueAndIgnoresStaleAcknowledgement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("alarms.sqlite"));
    QString error;
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteAlarmRepository repository(&database);
    AsyncTelemetryWriter writer(path, {.maximumQueueSize = 1});
    QVERIFY2(writer.start(&error), qPrintable(error));
    QSignalSpy errors(&writer, &ITelemetryWriter::persistenceError);
    QSignalSpy changes(&writer, &ITelemetryWriter::alarmPersisted);
    Alarm alarm;
    alarm.id = QUuid::createUuid();
    alarm.deviceId = QUuid::createUuid();
    alarm.metricKey = QStringLiteral("temperature");
    alarm.raisedAt = QDateTime::currentDateTimeUtc();
    QSqlQuery query(database.connection());
    QVERIFY(query.exec(QStringLiteral("BEGIN IMMEDIATE")));
    const AlarmWrite create{alarm.deviceId, alarm.metricKey, alarm, {}};
    QVERIFY(writer.enqueueAlarm(create));
    QVERIFY(!writer.enqueueAlarm(create));
    QCOMPARE(errors.count(), 1);
    QVERIFY(query.exec(QStringLiteral("COMMIT")));
    QVERIFY2(writer.flush(&error), qPrintable(error));
    QVERIFY(writer.enqueueAlarm({alarm.deviceId, alarm.metricKey, {}, QUuid::createUuid()}));
    QVERIFY2(writer.flush(&error), qPrintable(error));
    QTRY_COMPARE(changes.count(), 1);
    const auto current = repository.activeAlarm(alarm.deviceId, alarm.metricKey, &error);
    QVERIFY2(current.has_value(), qPrintable(error));
    QCOMPARE(current->id, alarm.id);
    QCOMPARE(current->state, AlarmState::Active);
}

void TestAsyncTelemetryWriter::rejectsSamplesBeyondQueueCapacity()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString databasePath = temporaryDirectory.filePath(
        QStringLiteral("bounded-queue.sqlite"));

    SqliteDatabase database(databasePath);
    QString errorMessage;
    QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
    SqliteTelemetryRepository repository(&database);
    AsyncTelemetryWriter writer(
        databasePath,
        AsyncTelemetryWriterOptions{
            .batchSize = 100,
            .maximumQueueSize = 10,
            .flushIntervalMs = 60'000,
        });
    QVERIFY2(writer.start(&errorMessage), qPrintable(errorMessage));
    QSignalSpy persistenceErrors(&writer, &ITelemetryWriter::persistenceError);

    const QUuid deviceId = QUuid::createUuid();
    const QDateTime baseTime = QDateTime::currentDateTimeUtc().addSecs(-10);
    for (int index = 0; index < 10; ++index) {
        QVERIFY(writer.enqueue(telemetrySample(
            deviceId,
            QStringLiteral("temperature"),
            index,
            baseTime.addMSecs(index))));
    }

    QVERIFY(!writer.enqueue(telemetrySample(
        deviceId,
        QStringLiteral("temperature"),
        10.0,
        baseTime.addMSecs(10))));
    QCOMPARE(writer.pendingSampleCount(), 10);
    QCOMPARE(writer.rejectedSampleCount(), 1);
    QCOMPARE(persistenceErrors.count(), 1);

    QVERIFY2(writer.flush(&errorMessage), qPrintable(errorMessage));
    QCOMPARE(writer.pendingSampleCount(), 0);
    QCOMPARE(
        repository.sampleCount(
            deviceId,
            QStringLiteral("temperature"),
            &errorMessage),
        10);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
}

void TestAsyncTelemetryWriter::flushesPartialBatchOnTimer()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString databasePath = temporaryDirectory.filePath(
        QStringLiteral("timer-flush.sqlite"));

    SqliteDatabase database(databasePath);
    QString errorMessage;
    QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
    SqliteTelemetryRepository repository(&database);
    AsyncTelemetryWriter writer(
        databasePath,
        AsyncTelemetryWriterOptions{
            .batchSize = 100,
            .maximumQueueSize = 1'000,
            .flushIntervalMs = 20,
        });
    QVERIFY2(writer.start(&errorMessage), qPrintable(errorMessage));
    QSignalSpy persistedBatches(&writer, &AsyncTelemetryWriter::batchPersisted);

    const QUuid deviceId = QUuid::createUuid();
    QVERIFY(writer.enqueue(telemetrySample(
        deviceId,
        QStringLiteral("temperature"),
        75.0,
        QDateTime::currentDateTimeUtc())));

    QTRY_COMPARE_WITH_TIMEOUT(persistedBatches.count(), 1, 2'000);
    QCOMPARE(
        repository.sampleCount(
            deviceId,
            QStringLiteral("temperature"),
            &errorMessage),
        1);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
}

void TestAsyncTelemetryWriter::persistsLargeLoad()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QString databasePath = temporaryDirectory.filePath(
        QStringLiteral("load.sqlite"));

    SqliteDatabase database(databasePath);
    QString errorMessage;
    QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
    SqliteTelemetryRepository repository(&database);
    AsyncTelemetryWriter writer(
        databasePath,
        AsyncTelemetryWriterOptions{
            .batchSize = 128,
            .maximumQueueSize = 10'000,
            .flushIntervalMs = 60'000,
        });
    QVERIFY2(writer.start(&errorMessage), qPrintable(errorMessage));
    QSignalSpy persistenceErrors(&writer, &ITelemetryWriter::persistenceError);
    QSignalSpy persistedBatches(&writer, &AsyncTelemetryWriter::batchPersisted);

    const QUuid deviceId = QUuid::createUuid();
    const QDateTime baseTime = QDateTime::currentDateTimeUtc().addSecs(-10);
    constexpr int sampleCount = 5'000;
    for (int index = 0; index < sampleCount; ++index) {
        const QString metricKey = index % 2 == 0
            ? QStringLiteral("temperature")
            : QStringLiteral("pressure");
        QVERIFY(writer.enqueue(telemetrySample(
            deviceId,
            metricKey,
            index,
            baseTime.addMSecs(index))));
    }

    QVERIFY2(writer.flush(&errorMessage), qPrintable(errorMessage));
    QCOMPARE(writer.pendingSampleCount(), 0);
    QCOMPARE(writer.rejectedSampleCount(), 0);
    QCoreApplication::processEvents();
    QVERIFY(persistedBatches.count() > 1);
    QCOMPARE(persistenceErrors.count(), 0);

    QCOMPARE(
        repository.sampleCount(
            deviceId,
            QStringLiteral("temperature"),
            &errorMessage),
        sampleCount / 2);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(
        repository.sampleCount(
            deviceId,
            QStringLiteral("pressure"),
            &errorMessage),
        sampleCount / 2);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));

    const QList<TelemetrySample> temperatures = repository.recentSamples(
        deviceId,
        QStringLiteral("temperature"),
        500,
        &errorMessage);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(temperatures.size(), 500);
    QCOMPARE(temperatures.constFirst().value, 4'000.0);
    QCOMPARE(temperatures.constLast().value, 4'998.0);

    const QList<TelemetrySample> pressures = repository.recentSamples(
        deviceId,
        QStringLiteral("pressure"),
        500,
        &errorMessage);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(pressures.size(), 500);
    QCOMPARE(pressures.constFirst().value, 4'001.0);
    QCOMPARE(pressures.constLast().value, 4'999.0);
}

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestAsyncTelemetryWriter)

#include "test_async_telemetry_writer.moc"
