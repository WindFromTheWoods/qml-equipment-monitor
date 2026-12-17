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
 * @brief Verifies bounded queues and batch writes under load.
 */
class TestAsyncTelemetryWriter final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Verifies backpressure and acknowledgement targeting under contention. */
    void boundsAlarmQueueAndIgnoresStaleAcknowledgement();

    /** @brief Verifies queue overflow rejection and partial-batch flushing. */
    void rejectsSamplesBeyondQueueCapacity();

    /** @brief Verifies timer-based persistence of an incomplete batch. */
    void flushesPartialBatchOnTimer();

    /** @brief Verifies batched persistence under load. */
    void persistsLargeLoad();
};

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
    const QDateTime baseTime = QDateTime::fromString(
        QStringLiteral("2026-01-01T12:00:00.000Z"),
        Qt::ISODateWithMs);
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
    const QDateTime baseTime = QDateTime::fromString(
        QStringLiteral("2026-01-01T12:00:00.000Z"),
        Qt::ISODateWithMs);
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
