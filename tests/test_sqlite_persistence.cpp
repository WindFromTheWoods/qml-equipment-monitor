/**
 * @file test_sqlite_persistence.cpp
 * @brief Contains SQLite repository and monitoring restoration tests.
 */

#include "application/MonitoringService.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/TelemetryViewModel.h"

#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

namespace equipment {

/**
 * @brief Provides controllable telemetry events for integration tests.
 */
class FakeTransport final : public IDeviceTransport {
public:
    /**
     * @brief Creates a stopped fake transport.
     * @param parent Optional Qt object owner.
     */
    explicit FakeTransport(QObject *parent = nullptr)
        : IDeviceTransport(parent)
    {
    }

    /** @brief Marks the fake transport online. */
    void start() override
    {
        emit statusChanged(DeviceStatus::Online);
    }

    /** @brief Marks the fake transport offline. */
    void stop() override
    {
        emit statusChanged(DeviceStatus::Offline);
    }

    /**
     * @brief Publishes a sample synchronously to connected services.
     * @param sample Normalized sample to publish.
     */
    void publish(const TelemetrySample &sample)
    {
        emit telemetryReceived(sample);
    }
};

/**
 * @brief Creates a temperature sample with stable test metadata.
 * @param deviceId Identifier of the sample producer.
 * @param value Temperature value in degrees Celsius.
 * @param timestamp UTC sample timestamp.
 * @return A normalized temperature sample.
 */
[[nodiscard]] TelemetrySample temperatureSample(
    const QUuid &deviceId,
    double value,
    const QDateTime &timestamp)
{
    return TelemetrySample{
        .deviceId = deviceId,
        .metricKey = QStringLiteral("temperature"),
        .value = value,
        .unit = QStringLiteral("\u00B0C"),
        .timestamp = timestamp,
    };
}

/**
 * @brief Creates the temperature alarm rule used by persistence tests.
 * @return A strict high-temperature rule with an 80 degree threshold.
 */
[[nodiscard]] AlarmRule temperatureRule()
{
    return AlarmRule{
        .metricKey = QStringLiteral("temperature"),
        .operation = ComparisonOperation::GreaterThan,
        .threshold = 80.0,
        .severity = AlarmSeverity::Critical,
    };
}

/**
 * @brief Verifies SQLite repositories and restart restoration behavior.
 */
class TestSqlitePersistence final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Verifies limited history order and total sample counting. */
    void loadsRecentTelemetryInChronologicalOrder();

    /** @brief Verifies that history and alarm state survive a DB restart. */
    void restoresMonitoringStateAfterRestart();

    /** @brief Covers every alarm write operation. */
    void rejectsFailedAlarmWrites_data();

    /** @brief Checks that failed alarm writes are invisible and retryable. */
    void rejectsFailedAlarmWrites();
};

void TestSqlitePersistence::rejectsFailedAlarmWrites_data()
{
    QTest::addColumn<bool>("existing");
    QTest::addColumn<bool>("acknowledge");
    QTest::addColumn<double>("value");
    QTest::newRow("create") << false << false << 90.0;
    QTest::newRow("update") << true << false << 90.0;
    QTest::newRow("acknowledge") << true << true << 85.0;
    QTest::newRow("resolve") << true << false << 70.0;
}

void TestSqlitePersistence::rejectsFailedAlarmWrites()
{
    QFETCH(bool, existing);
    QFETCH(bool, acknowledge);
    QFETCH(double, value);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteDatabase database(directory.filePath(QStringLiteral("failure.sqlite")));
    QString error;
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    FakeTransport transport;
    const QUuid deviceId = QUuid::createUuid();
    const AlarmRule rule = temperatureRule();
    MonitoringService service(&transport, &telemetry, &alarms, deviceId, rule);
    TelemetryViewModel viewModel(&service, QStringLiteral("Device"), QStringLiteral("Sensor"));
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (existing) {
        transport.publish(temperatureSample(deviceId, 85.0, now));
        QVERIFY(service.currentAlarm().has_value());
    }

    QSignalSpy changes(&service, &MonitoringService::alarmChanged);
    QSignalSpy errors(&service, &MonitoringService::persistenceError);
    QSqlQuery query(database.connection());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TEMP TRIGGER reject_alarm BEFORE INSERT ON alarms "
        "BEGIN SELECT RAISE(ABORT, 'alarm write rejected'); END")));
    const auto attempt = [&] {
        if (acknowledge) {
            viewModel.acknowledgeAlarm();
        } else {
            transport.publish(temperatureSample(deviceId, value, now.addSecs(1)));
        }
    };
    attempt();
    QCOMPARE(errors.count(), 1);
    QVERIFY(errors.first().first().toString().contains(QStringLiteral("alarm write rejected")));
    QCOMPARE(changes.count(), 0);
    QCOMPARE(viewModel.persistenceErrorMessage(), errors.first().first().toString());
    QCOMPARE(viewModel.alarmActive(), existing);
    QVERIFY(!viewModel.alarmAcknowledged());
    viewModel.dismissPersistenceError();
    QVERIFY(viewModel.persistenceErrorMessage().isEmpty());
    const auto &current = service.currentAlarm();
    const auto stored = alarms.activeAlarm(deviceId, rule.metricKey, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(current.has_value(), existing);
    QCOMPARE(stored.has_value(), existing);
    if (existing) {
        QCOMPARE(current->id, stored->id);
        QCOMPARE(current->state, AlarmState::Active);
        QCOMPARE(current->state, stored->state);
        QCOMPARE(current->measuredValue, 85.0);
        QCOMPARE(current->measuredValue, stored->measuredValue);
    }

    QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_alarm")));
    attempt();
    QCOMPARE(errors.count(), 1);
    QCOMPARE(changes.count(), 1);
    const auto retried = alarms.activeAlarm(deviceId, rule.metricKey, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(current.has_value(), value > rule.threshold);
    QCOMPARE(retried.has_value(), current.has_value());
    if (current) {
        QCOMPARE(current->id, retried->id);
        QCOMPARE(current->state, acknowledge ? AlarmState::Acknowledged : AlarmState::Active);
        QCOMPARE(current->state, retried->state);
        QCOMPARE(current->measuredValue, value);
        QCOMPARE(current->measuredValue, retried->measuredValue);
    }
}

void TestSqlitePersistence::loadsRecentTelemetryInChronologicalOrder()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    SqliteDatabase database(temporaryDirectory.filePath(QStringLiteral("history.sqlite")));
    QString errorMessage;
    QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
    SqliteTelemetryRepository repository(&database);

    const QUuid deviceId = QUuid::createUuid();
    const QDateTime baseTime = QDateTime::fromString(
        QStringLiteral("2026-01-01T12:00:00.000Z"),
        Qt::ISODateWithMs);
    QVERIFY(repository.save(temperatureSample(deviceId, 71.0, baseTime), &errorMessage));
    QVERIFY(repository.save(temperatureSample(deviceId, 72.0, baseTime.addSecs(1)), &errorMessage));
    QVERIFY(repository.save(temperatureSample(deviceId, 73.0, baseTime.addSecs(2)), &errorMessage));

    const QList<TelemetrySample> samples = repository.recentSamples(
        deviceId,
        QStringLiteral("temperature"),
        2,
        &errorMessage);

    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(samples.size(), 2);
    QCOMPARE(samples.at(0).value, 72.0);
    QCOMPARE(samples.at(1).value, 73.0);
    QCOMPARE(samples.at(0).timestamp, baseTime.addSecs(1));
    QCOMPARE(samples.at(1).timestamp, baseTime.addSecs(2));
    QCOMPARE(
        repository.sampleCount(
            deviceId,
            QStringLiteral("temperature"),
            &errorMessage),
        3);
    QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
}

void TestSqlitePersistence::restoresMonitoringStateAfterRestart()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    const QString databasePath = temporaryDirectory.filePath(
        QStringLiteral("restart.sqlite"));
    const QUuid deviceId = QUuid::createUuid();
    const QDateTime baseTime = QDateTime::fromString(
        QStringLiteral("2026-01-01T12:00:00.000Z"),
        Qt::ISODateWithMs);

    {
        SqliteDatabase database(databasePath);
        QString errorMessage;
        QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
        SqliteTelemetryRepository telemetryRepository(&database);
        SqliteAlarmRepository alarmRepository(&database);
        FakeTransport transport;
        MonitoringService service(
            &transport,
            &telemetryRepository,
            &alarmRepository,
            deviceId,
            temperatureRule());
        QSignalSpy persistenceErrors(&service, &MonitoringService::persistenceError);

        transport.publish(temperatureSample(deviceId, 72.0, baseTime));
        transport.publish(temperatureSample(deviceId, 85.0, baseTime.addSecs(1)));
        QVERIFY(service.currentAlarm().has_value());
        QCOMPARE(service.currentAlarm()->state, AlarmState::Active);

        service.acknowledgeAlarm();
        QCOMPARE(service.currentAlarm()->state, AlarmState::Acknowledged);
        QCOMPARE(persistenceErrors.count(), 0);
    }

    {
        SqliteDatabase database(databasePath);
        QString errorMessage;
        QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
        SqliteTelemetryRepository telemetryRepository(&database);
        SqliteAlarmRepository alarmRepository(&database);
        FakeTransport transport;
        MonitoringService service(
            &transport,
            &telemetryRepository,
            &alarmRepository,
            deviceId,
            temperatureRule());
        QList<TelemetrySample> restoredSamples;
        qint64 restoredSampleCount = -1;
        connect(
            &service,
            &MonitoringService::historyRestored,
            &service,
            [&restoredSamples, &restoredSampleCount](
                const QList<TelemetrySample> &samples,
                qint64 totalSampleCount) {
                restoredSamples = samples;
                restoredSampleCount = totalSampleCount;
            });
        QSignalSpy persistenceErrors(&service, &MonitoringService::persistenceError);

        QVERIFY(service.restoreHistory());
        QCOMPARE(restoredSamples.size(), 2);
        QCOMPARE(restoredSamples.constFirst().value, 72.0);
        QCOMPARE(restoredSamples.constLast().value, 85.0);
        QCOMPARE(restoredSampleCount, 2);
        QVERIFY(service.currentAlarm().has_value());
        QCOMPARE(service.currentAlarm()->state, AlarmState::Acknowledged);

        transport.publish(temperatureSample(deviceId, 70.0, baseTime.addSecs(2)));
        QVERIFY(!service.currentAlarm().has_value());
        QVERIFY(!alarmRepository.activeAlarm(
            deviceId,
            QStringLiteral("temperature"),
            &errorMessage).has_value());
        QVERIFY2(errorMessage.isEmpty(), qPrintable(errorMessage));
        QCOMPARE(persistenceErrors.count(), 0);
    }
}

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestSqlitePersistence)

#include "test_sqlite_persistence.moc"
