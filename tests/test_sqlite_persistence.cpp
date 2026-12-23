/**
 * @file test_sqlite_persistence.cpp
 * @brief Contains SQLite repository and monitoring restoration tests.
 */

#include "application/MonitoringService.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/MqttMessages.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteAlarmRuleRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteDeviceRepository.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/TelemetryViewModel.h"

#include <QElapsedTimer>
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
        emit statusChanged(DeviceStatus::Disconnected);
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

/** @brief Builds an enabled simulator configuration with the supplied test UUID. */
[[nodiscard]] DeviceConfig testDevice(const QUuid &id)
{
    DeviceConfig config;
    config.id = id;
    config.name = QStringLiteral("Device");
    config.type = QStringLiteral("Sensor");
    config.description = QStringLiteral("Test sensor");
    return config;
}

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
    /// Checks delayed activation, hysteresis boundaries and persisted transition times.
    void delayedAlarmLifecycle()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("alarms.sqlite");
        SqliteDatabase db(path);
        QVERIFY(db.open());
        SqliteAlarmRepository alarms(&db);
        SqliteAlarmRuleRepository rules(&db);
        SqliteTelemetryRepository telemetry(&db);
        const auto config = SqliteDeviceRepository(&db).devices().first();
        AsyncTelemetryWriter writer(path);
        QVERIFY(writer.start());
        FakeTransport transport;
        auto rule = temperatureRule();
        rule.hysteresis = 5;
        rule.delayMs = 2000;
        QVERIFY(rules.save(config.id, rule));
        auto stored = rules.rule(config.id, rule.metricKey);
        QVERIFY(stored);
        QCOMPARE(stored->delayMs, 2000);
        QCOMPARE(stored->hysteresis, 5.);
        MonitoringService service(&transport, &writer, &telemetry, &alarms, config, *stored, &rules);
        const auto start = QDateTime::currentDateTimeUtc().addSecs(-20);
        const auto send = [&](double value, int ms) {
            transport.publish(temperatureSample(config.id, value, start.addMSecs(ms)));
        };
        send(81, 0);
        send(80, 1000);
        send(81, 2000);
        send(82, 3999);
        QVERIFY(!service.alarmConditionMet());
        QVERIFY(writer.flush());
        QVERIFY(!alarms.activeAlarm(config.id, rule.metricKey));
        send(82, 4000);
        send(76, 4100);
        send(75, 4200);
        QTRY_VERIFY(service.currentAlarm());
        QCOMPARE(service.currentAlarm()->raisedAt, start.addMSecs(4000));
        service.acknowledgeAlarm();
        QTRY_VERIFY(service.currentAlarm()->acknowledgedAt.isValid());
        const auto ack = service.currentAlarm()->acknowledgedAt;
        send(79, 4300);
        send(75, 4400);
        QVERIFY(writer.flush());
        QCOMPARE(alarms.activeAlarm(config.id, rule.metricKey)->state, AlarmState::Acknowledged);
        const auto end = ack.addSecs(10);
        transport.publish(temperatureSample(config.id, 74.99, end));
        QTRY_VERIFY(!service.currentAlarm());
        const auto page = SqliteAlarmRepository::readPage(path, {});
        QVERIFY2(page.error.isEmpty(), qPrintable(page.error));
        QCOMPARE(page.entries.size(), 1);
        const auto &event = page.entries.first().alarm;
        QCOMPARE(event.state, AlarmState::Resolved);
        QCOMPARE(event.acknowledgedAt, ack);
        QCOMPARE(event.resolvedAt, end);
        QCOMPARE(event.durationMs(), event.raisedAt.msecsTo(end));
        rule.operation = ComparisonOperation::LessThan;
        AlarmEngine engine;
        QVERIFY(!engine.clears(temperatureSample(config.id, 85, end), rule));
        QVERIFY(engine.clears(temperatureSample(config.id, 85.1, end), rule));
        rule.hysteresis = -1;
        QVERIFY(!rules.save(config.id, rule));
        QVERIFY(!service.setAlarmRule(rule));
    }

    /// Verifies combined journal filters and pagination across tied timestamps.
    void filtersAlarmJournal()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("journal.sqlite");
        SqliteDatabase db(path);
        QVERIFY(db.open());
        SqliteAlarmRepository repository(&db);
        const auto config = SqliteDeviceRepository(&db).devices().first();
        const auto now = QDateTime::currentDateTimeUtc();
        auto alarm = *AlarmEngine{}.evaluate(temperatureSample(config.id, 99, now), temperatureRule());
        alarm.severity = AlarmSeverity::Critical;
        QVERIFY(repository.save(alarm));
        alarm.id = QUuid::createUuid();
        QVERIFY(repository.save(alarm));
        alarm.id = QUuid::createUuid();
        alarm.deviceId = QUuid::createUuid();
        QVERIFY(repository.save(alarm));
        alarm.deviceId = config.id;
        alarm.severity = AlarmSeverity::Warning;
        alarm.id = QUuid::createUuid();
        QVERIFY(repository.save(alarm));
        alarm.id = QUuid::createUuid();
        alarm.severity = AlarmSeverity::Critical;
        alarm.state = AlarmState::Resolved;
        QVERIFY(repository.save(alarm));
        QCOMPARE(alarm.durationMs(), -1);
        QCOMPARE(SqliteAlarmRepository::readPage(path, {}).entries.size(), 5);
        AlarmFilter filter;
        filter.from = now;
        filter.until = now.addMSecs(1);
        filter.deviceId = config.id;
        filter.state = AlarmState::Active;
        filter.severity = AlarmSeverity::Critical;
        filter.limit = 1;
        const auto first = SqliteAlarmRepository::readPage(path, filter);
        QVERIFY(first.next);
        QCOMPARE(first.entries.size(), 1);
        QCOMPARE(first.entries.first().deviceName, config.name);
        filter.before = first.next;
        const auto second = SqliteAlarmRepository::readPage(path, filter);
        QVERIFY(!second.next);
        QCOMPARE(second.entries.size(), 1);
        QVERIFY(first.entries.first().alarm.id != second.entries.first().alarm.id);
        filter.before.reset();
        filter.from = now.addSecs(-1);
        filter.until = now;
        QVERIFY(SqliteAlarmRepository::readPage(path, filter).entries.isEmpty());
    }

    /// Checks independent alarm lifecycles, bounded buffers and rule restoration.
    void isolatesMetricStateAndRestoresRules()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("channels.sqlite"));
        SqliteDatabase database(path);
        QVERIFY(database.open());
        SqliteDeviceRepository catalog(&database);
        const auto config = catalog.devices().first();
        SqliteTelemetryRepository telemetry(&database);
        SqliteAlarmRuleRepository rules(&database);
        SqliteAlarmRepository alarms(&database);
        AsyncTelemetryWriter writer(path);
        QVERIFY(writer.start());
        FakeTransport transport;
        const auto now = QDateTime::currentDateTimeUtc();
        const QString voltage = QStringLiteral("voltage");
        const QString temp = QStringLiteral("temperature");
        {
            MonitoringService service(&transport, &writer, &telemetry, &alarms, config,
                                      rules.rulesForDevice(config.id), &rules);
            QVERIFY(service.restoreHistory(2));
            TelemetryViewModel view(&service);
            transport.publish({config.id, voltage, 10.1, "V", now});
            QVERIFY(!service.alarmConditionMet(voltage));
            QVERIFY(service.setAlarmRule({.metricKey = voltage,
                                          .operation = ComparisonOperation::LessThan,
                                          .threshold = 11.25}));
            QVERIFY(service.alarmConditionMet(voltage));
            transport.publish(temperatureSample(config.id, 85, now));
            transport.publish(temperatureSample(config.id, 86, now.addSecs(1)));
            transport.publish(temperatureSample(config.id, 87, now.addSecs(2)));
            QTRY_VERIFY(service.currentAlarm(temp) && service.currentAlarm(voltage));
            QVERIFY(service.currentAlarm(temp)->id != service.currentAlarm(voltage)->id);
            QCOMPARE(service.lastSample(voltage)->value, 10.1);
            QCOMPARE(service.lastSample(temp)->value, 87.);
            QCOMPARE(service.recentSamples(temp).size(), 2);
            QCOMPARE(service.recentSamples(temp).first().value, 86.);
            QCOMPARE(service.sampleCount(temp), 3);
            view.setMetricIndex(2);
            QCOMPARE(view.currentValue(), 10.1);
            QCOMPARE(view.series(), QVariantList{10.1});
            QCOMPARE(view.sampleCount(), 1);
            view.acknowledgeAlarm();
            QTRY_VERIFY(view.alarmAcknowledged());
            QCOMPARE(service.currentAlarm(temp)->state, AlarmState::Active);
            QCOMPARE(view.deviceAlarmState(), QStringLiteral("Active"));
            QVERIFY(writer.flush());
        }
        MonitoringService restored(&transport, &writer, &telemetry, &alarms, config,
                                   rules.rulesForDevice(config.id), &rules);
        QVERIFY(restored.restoreHistory(2));
        QCOMPARE(restored.alarmRule(voltage).threshold, 11.25);
        QCOMPARE(restored.alarmRule(temp).threshold, 80.);
        QCOMPARE(restored.recentSamples(temp).size(), 2);
        QCOMPARE(restored.sampleCount(temp), 3);
        QCOMPARE(restored.sampleCount(voltage), 1);
        QVERIFY(restored.currentAlarm(voltage) && restored.currentAlarm(temp));
        QCOMPARE(restored.currentAlarm(voltage)->state, AlarmState::Acknowledged);
        transport.publish(temperatureSample(config.id, 65, now.addSecs(3)));
        QTRY_VERIFY(!restored.currentAlarm(temp));
        QVERIFY(restored.currentAlarm(voltage));
        QVERIFY(restored.anyAlarmActive());
        auto rule = restored.alarmRule(voltage);
        rule.enabled = false;
        QVERIFY(restored.setAlarmRule(rule));
        QTRY_VERIFY(!restored.anyAlarmActive());
        QVERIFY(!rules.rule(config.id, voltage)->enabled);
        QVERIFY(rules.rule(config.id, temp)->enabled);
    }

    /** @brief Keeps additional MQTT metrics in storage and out of the temperature series. */
    void storesMqttMetrics()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath(QStringLiteral("mqtt.sqlite"));
        QString error;
        SqliteDatabase database(path);
        QVERIFY2(database.open(&error), qPrintable(error));
        SqliteTelemetryRepository telemetry(&database);
        SqliteAlarmRepository alarms(&database);
        AsyncTelemetryWriter writer(path);
        QVERIFY2(writer.start(&error), qPrintable(error));
        FakeTransport transport;
        auto config = testDevice(QUuid::createUuid());
        config.transportType = TransportType::MQTT;
        MonitoringService service(&transport, &writer, &telemetry, &alarms, config, temperatureRule());
        TelemetryViewModel view(&service);
        service.start();
        MqttMessages decoder(config.id);
        const auto frame = QStringLiteral(
            "{\"device_id\":\"%1\",\"timestamp\":\"%2\",\"sequence\":0,"
            "\"metrics\":{\"temperature\":76.4,\"humidity\":34.2,\"voltage\":12.1}}")
            .arg(config.id.toString(QUuid::WithoutBraces), QDateTime::currentDateTimeUtc().toString(Qt::ISODate))
            .toUtf8();
        const auto samples = decoder.telemetry(frame);
        QCOMPARE(samples.size(), 3);
        for (const auto &sample : samples) {
            transport.publish(sample);
        }
        QVERIFY2(writer.flush(&error), qPrintable(error));
        for (const auto &sample : samples) {
            QCOMPARE(telemetry.sampleCount(config.id, sample.metricKey), 1);
        }
        QCOMPARE(view.currentTemperature(), 76.4);
        QCOMPARE(view.sampleCount(), 1);
    }

    /** @brief Checks receipt times for matching live samples and rejects disabled sources. */
    void tracksLiveReceiptsForEnabledDevicesOnly();

    /** @brief Supplies each schema version that predates the device catalog. */
    void upgradesExistingDatabase_data();
    /** @brief Checks that migration preserves measurements and acknowledged alarms across UUIDs. */
    void upgradesExistingDatabase();
    /** @brief Verifies catalog and rule updates, cascading deletion and reopening an empty catalog. */
    void persistsDeviceConfigurationAndRules();

    /** @brief Verifies limited history order and total sample counting. */
    void loadsRecentTelemetryInChronologicalOrder();

    /** @brief Verifies that history and alarm state survive a DB restart. */
    void restoresMonitoringStateAfterRestart();

    /** @brief Covers every alarm write operation. */
    void rejectsFailedAlarmWrites_data();

    /** @brief Checks that failed alarm writes are invisible and retryable. */
    void rejectsFailedAlarmWrites();

    /** @brief Exercises ordered alarm writes while SQLite is busy and at shutdown. */
    void queuesAlarmTransitionsUnderWriteLock();
};

void TestSqlitePersistence::tracksLiveReceiptsForEnabledDevicesOnly()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("devices.sqlite"));
    QString error;
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    AsyncTelemetryWriter writer(path);
    QVERIFY2(writer.start(&error), qPrintable(error));

    FakeTransport transport;
    const auto config = testDevice(QUuid::createUuid());
    MonitoringService service(&transport, &writer, &telemetry, &alarms, config, temperatureRule());
    QVERIFY(service.device().config.enabled);
    QCOMPARE(service.device().config.transportType, TransportType::Simulator);
    QCOMPARE(service.device().state.status, DeviceStatus::Disconnected);
    service.start();
    QCOMPARE(service.device().state.status, DeviceStatus::Online);
    const auto oldTime = QDateTime::currentDateTimeUtc().addDays(-1);
    transport.publish(temperatureSample(QUuid::createUuid(), 71.0, oldTime));
    QVERIFY(!service.device().state.lastSeen.isValid());

    auto sample = temperatureSample(config.id, 1.0, oldTime);
    sample.metricKey = QStringLiteral("pressure");
    sample.unit = QStringLiteral("bar");
    const auto before = QDateTime::currentDateTimeUtc();
    transport.publish(sample);
    const auto seen = service.device().state.lastSeen;
    QCOMPARE(seen.timeSpec(), Qt::UTC);
    QVERIFY(seen >= before && seen <= QDateTime::currentDateTimeUtc());
    service.stop();
    QCOMPARE(service.device().state.status, DeviceStatus::Disconnected);
    QCOMPARE(service.device().state.lastSeen, seen);
    QCOMPARE(service.device().config.description, config.description);

    FakeTransport disabledTransport;
    auto disabled = testDevice(QUuid::createUuid());
    disabled.enabled = false;
    disabled.transportType = TransportType::MQTT;
    MonitoringService inactive(
        &disabledTransport, &writer, &telemetry, &alarms, disabled, temperatureRule());
    TelemetryViewModel viewModel(&inactive);
    QVERIFY(!viewModel.deviceEnabled());
    QCOMPARE(viewModel.statusText(), QStringLiteral("Disabled"));
    QCOMPARE(viewModel.transportType(), QStringLiteral("MQTT"));
    QSignalSpy changes(&disabledTransport, &IDeviceTransport::statusChanged);
    viewModel.startMonitoring();
    QCOMPARE(changes.count(), 0);
    QCOMPARE(inactive.device().config.transportType, TransportType::MQTT);
    disabledTransport.publish(temperatureSample(disabled.id, 95.0, oldTime));
    QVERIFY(!inactive.device().state.lastSeen.isValid());
    QVERIFY(!inactive.lastSample().has_value());
    QVERIFY2(writer.flush(&error), qPrintable(error));
    QCOMPARE(telemetry.sampleCount(disabled.id, QStringLiteral("temperature")), 0);
}

void TestSqlitePersistence::upgradesExistingDatabase_data()
{
    QTest::addColumn<int>("version");
    QTest::newRow("version 1") << 1;
    QTest::newRow("version 2") << 2;
    QTest::newRow("version 3") << 3;
    QTest::newRow("version 4") << 4;
}

void TestSqlitePersistence::upgradesExistingDatabase()
{
    QFETCH(int, version);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("upgrade.sqlite"));
    QString error;
    const QUuid device(QStringLiteral("{9ad485f6-d455-4e19-92df-828aacdac061}"));
    // Include a historical device that is absent from the migration's default catalog.
    const QUuid legacy(QStringLiteral("{fa41d244-0544-41ed-89e2-7f6f178b9fee}"));
    const auto start = QDateTime::fromString(QStringLiteral("2025-03-04T12:15:00.123Z"), Qt::ISODateWithMs);
    const QList<TelemetrySample> compressor{
        temperatureSample(device, 72.5, start),
        temperatureSample(device, 95.25, start.addMSecs(500)),
    };
    const QList<TelemetrySample> archived{
        temperatureSample(legacy, 67.75, start),
        temperatureSample(legacy, 69.5, start.addMSecs(500)),
    };
    auto alarm = AlarmEngine{}.evaluate(compressor.last(), temperatureRule());
    QVERIFY(alarm.has_value());
    alarm->state = AlarmState::Acknowledged;
    {
        SqliteDatabase database(path);
        QVERIFY2(database.open(&error), qPrintable(error));
        QSqlQuery query(database.connection());
        SqliteAlarmRepository alarms(&database);
        QVERIFY(alarms.save(*alarm));
        // Roll the fixture back to an older schema, retaining the original alarm row.
        QVERIFY(query.exec("DROP INDEX idx_alarm_history"));
        QVERIFY(query.exec("DROP INDEX idx_alarm_device_history"));
        QVERIFY(query.exec("ALTER TABLE alarms DROP COLUMN acknowledged_at_utc"));
        QVERIFY(query.exec("ALTER TABLE alarms DROP COLUMN resolved_at_utc"));
        QVERIFY(query.exec("ALTER TABLE alarm_rules DROP COLUMN hysteresis"));
        QVERIFY(query.exec("ALTER TABLE alarm_rules DROP COLUMN delay_ms"));
        if (version < 3) {
            QVERIFY(query.exec(QStringLiteral("DROP TABLE alarm_rules")));
            QVERIFY(query.exec(QStringLiteral("DROP TABLE devices")));
        } else if (version == 3) {
            for (const auto *column : {"mqtt_host", "mqtt_port", "mqtt_username"}) {
                QVERIFY(query.exec(QStringLiteral("ALTER TABLE devices DROP COLUMN ") + column));
            }
        }
        if (version == 1) {
            QVERIFY(query.exec(QStringLiteral("DROP INDEX idx_telemetry_time")));
        }
        QVERIFY(query.exec(QStringLiteral("DELETE FROM schema_migrations WHERE version > %1").arg(version)));
        SqliteTelemetryRepository telemetry(&database);
        QVERIFY2(telemetry.saveBatch(compressor + archived, &error), qPrintable(error));
    }

    {
        SqliteDatabase database(path);
        QVERIFY2(database.open(&error), qPrintable(error));
        QSqlQuery query(database.connection());
        QVERIFY(query.exec(QStringLiteral("SELECT MAX(version) FROM schema_migrations")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 5);
        QVERIFY(query.exec(QStringLiteral("PRAGMA index_info(idx_telemetry_time)")));
        QVERIFY(query.next());
        QCOMPARE(query.value(2).toString(), QStringLiteral("timestamp_utc"));
    }

    // Reopen the migrated file to check the committed history and catalog.
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    for (const auto &expected : {compressor, archived}) {
        const auto id = expected.first().deviceId;
        QCOMPARE(telemetry.sampleCount(id, alarm->metricKey), expected.size());
        const auto actual = telemetry.recentSamples(id, alarm->metricKey, expected.size(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(actual.size(), expected.size());
        for (qsizetype i = 0; i < expected.size(); ++i) {
            QCOMPARE(actual[i].deviceId, expected[i].deviceId);
            QCOMPARE(actual[i].metricKey, expected[i].metricKey);
            QCOMPARE(actual[i].value, expected[i].value);
            QCOMPARE(actual[i].unit, expected[i].unit);
            QCOMPARE(actual[i].timestamp, expected[i].timestamp);
        }
    }
    SqliteAlarmRepository alarms(&database);
    const auto restored = alarms.activeAlarm(device, alarm->metricKey, &error);
    QVERIFY2(restored.has_value(), qPrintable(error));
    QCOMPARE(restored->id, alarm->id);
    QCOMPARE(restored->deviceId, alarm->deviceId);
    QCOMPARE(restored->metricKey, alarm->metricKey);
    QCOMPARE(restored->measuredValue, alarm->measuredValue);
    QCOMPARE(restored->threshold, alarm->threshold);
    QCOMPARE(restored->severity, alarm->severity);
    QCOMPARE(restored->state, alarm->state);
    QCOMPARE(restored->raisedAt, alarm->raisedAt);
    QVERIFY(!restored->acknowledgedAt.isValid());
    QVERIFY(!restored->resolvedAt.isValid());
    SqliteDeviceRepository devices(&database);
    SqliteAlarmRuleRepository rules(&database);
    const auto catalog = devices.devices(&error);
    QCOMPARE(catalog.size(), 3);
    QCOMPARE(catalog.first().id, device);
    for (const auto &config : catalog) {
        const auto rule = rules.rule(config.id, alarm->metricKey, &error);
        QVERIFY2(rule.has_value(), qPrintable(error));
        QCOMPARE(rule->threshold, 80.0);
        QCOMPARE(rule->operation, ComparisonOperation::GreaterThan);
        QCOMPARE(rule->severity, AlarmSeverity::Critical);
        QVERIFY(rule->enabled);
    }
}

void TestSqlitePersistence::persistsDeviceConfigurationAndRules()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("configuration.sqlite"));
    QString error;
    auto config = testDevice(QUuid::createUuid());
    auto rule = temperatureRule();
    qint64 ruleId = 0;
    {
        SqliteDatabase database(path);
        QVERIFY2(database.open(&error), qPrintable(error));
        SqliteDeviceRepository devices(&database);
        SqliteAlarmRuleRepository rules(&database);
        for (const auto &item : devices.devices()) {
            QVERIFY(devices.remove(item.id));
            QVERIFY(!rules.rule(item.id, rule.metricKey, &error));
            QVERIFY2(error.isEmpty(), qPrintable(error));
        }
        QVERIFY(!rules.save(config.id, rule, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY2(devices.save(config, &error), qPrintable(error));
        QVERIFY2(rules.save(config.id, rule, &error), qPrintable(error));
        const auto stored = rules.rule(config.id, rule.metricKey);
        QVERIFY(stored.has_value());
        ruleId = stored->id;
        QVERIFY(ruleId > 0);
        config.name = QStringLiteral("Operator's pump");
        config.transportType = TransportType::MQTT;
        config.enabled = false;
        config.mqtt = {QStringLiteral("sensor.local"), 2883, QStringLiteral("operator")};
        QVERIFY2(devices.save(config, &error), qPrintable(error));
        rule.threshold = 62.5;
        rule.operation = ComparisonOperation::LessThanOrEqual;
        rule.severity = AlarmSeverity::Information;
        rule.enabled = false;
        QVERIFY2(rules.save(config.id, rule, &error), qPrintable(error));
    }
    {
        SqliteDatabase database(path);
        QVERIFY2(database.open(&error), qPrintable(error));
        SqliteDeviceRepository devices(&database);
        SqliteAlarmRuleRepository rules(&database);
        const auto catalog = devices.devices();
        QCOMPARE(catalog.size(), 1);
        const auto &device = catalog.first();
        QCOMPARE(device.id, config.id);
        QCOMPARE(device.name, config.name);
        QCOMPARE(device.type, config.type);
        QCOMPARE(device.description, config.description);
        QCOMPARE(device.transportType, config.transportType);
        QCOMPARE(device.enabled, config.enabled);
        QVERIFY(device.mqtt == config.mqtt);
        const auto restored = rules.rule(device.id, rule.metricKey);
        QVERIFY(restored.has_value());
        QCOMPARE(restored->id, ruleId);
        QCOMPARE(restored->threshold, rule.threshold);
        QCOMPARE(restored->operation, rule.operation);
        QCOMPARE(restored->severity, rule.severity);
        QCOMPARE(restored->enabled, rule.enabled);
        QVERIFY(rules.remove(device.id, rule.metricKey));
        QVERIFY(!rules.rule(device.id, rule.metricKey));
        QVERIFY(devices.remove(device.id));
    }
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    QVERIFY(SqliteDeviceRepository(&database).devices(&error).isEmpty());
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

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
    const QString databasePath = directory.filePath(QStringLiteral("failure.sqlite"));
    SqliteDatabase database(databasePath);
    QString error;
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    AsyncTelemetryWriter writer(databasePath);
    QVERIFY2(writer.start(&error), qPrintable(error));
    FakeTransport transport;
    const QUuid deviceId = QUuid::createUuid();
    const AlarmRule rule = temperatureRule();
    MonitoringService service(&transport, &writer, &telemetry, &alarms, testDevice(deviceId), rule);
    TelemetryViewModel viewModel(&service);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (existing) {
        transport.publish(temperatureSample(deviceId, 85.0, now));
        QTRY_VERIFY(service.currentAlarm().has_value());
    }

    QSignalSpy changes(&service, &MonitoringService::alarmChanged);
    QSignalSpy errors(&service, &MonitoringService::persistenceError);
    QSqlQuery query(database.connection());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TRIGGER reject_alarm BEFORE INSERT ON alarms "
        "BEGIN SELECT RAISE(ABORT, 'alarm write rejected'); END")));
    const auto attempt = [&] {
        if (acknowledge) {
            viewModel.acknowledgeAlarm();
        } else {
            transport.publish(temperatureSample(deviceId, value, now.addSecs(1)));
        }
    };
    attempt();
    QTRY_COMPARE(errors.count(), 1);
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
    QTRY_COMPARE(changes.count(), 1);
    QCOMPARE(errors.count(), 1);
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

void TestSqlitePersistence::queuesAlarmTransitionsUnderWriteLock()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("queued.sqlite"));
    SqliteDatabase database(path);
    QString error;
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    const QUuid deviceId = QUuid::createUuid();
    const AlarmRule rule = temperatureRule();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    {
        AsyncTelemetryWriter writer(path, {.batchSize = 1});
        QVERIFY2(writer.start(&error), qPrintable(error));
        FakeTransport transport;
        MonitoringService service(&transport, &writer, &telemetry, &alarms, testDevice(deviceId), rule);
        QSignalSpy changes(&service, &MonitoringService::alarmChanged);
        QSignalSpy errors(&service, &MonitoringService::persistenceError);
        QSqlQuery query(database.connection());
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TRIGGER reject_ack BEFORE INSERT ON alarms WHEN NEW.state = %1 "
            "BEGIN SELECT RAISE(ABORT, 'ack rejected'); END")
                .arg(static_cast<int>(AlarmState::Acknowledged))));

        // The producer must return before this connection releases its write lock.
        QVERIFY(query.exec(QStringLiteral("BEGIN IMMEDIATE")));
        QElapsedTimer timer;
        timer.start();
        transport.publish(temperatureSample(deviceId, 85.0, now));
        transport.publish(temperatureSample(deviceId, 90.0, now.addSecs(1)));
        transport.publish(temperatureSample(deviceId, 70.0, now.addSecs(2)));
        transport.publish(temperatureSample(deviceId, 87.0, now.addSecs(3)));
        const auto elapsed = timer.elapsed();
        QVERIFY(query.exec(QStringLiteral("COMMIT")));
        QVERIFY(elapsed < 1000);
        QCOMPARE(changes.count(), 0);
        QTRY_COMPARE(changes.count(), 4);
        QVERIFY(service.currentAlarm().has_value());
        const QUuid id = service.currentAlarm()->id;
        QCOMPARE(service.currentAlarm()->measuredValue, 87.0);
        QCOMPARE(errors.count(), 0);

        service.acknowledgeAlarm();
        transport.publish(temperatureSample(deviceId, 92.0, now.addSecs(4)));
        QTRY_COMPARE(changes.count(), 5);
        QCOMPARE(errors.count(), 1);
        QVERIFY(errors.first().first().toString().contains(QStringLiteral("ack rejected")));
        QVERIFY(service.currentAlarm().has_value());
        QCOMPARE(service.currentAlarm()->id, id);
        QCOMPARE(service.currentAlarm()->state, AlarmState::Active);
        QCOMPARE(service.currentAlarm()->measuredValue, 92.0);

        // Destroy the service and writer without pumping events or flushing explicitly.
        transport.publish(temperatureSample(deviceId, 65.0, now.addSecs(5)));
    }
    QVERIFY(!alarms.activeAlarm(deviceId, rule.metricKey, &error).has_value());
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(telemetry.sampleCount(deviceId, rule.metricKey, &error), 6);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QSqlQuery query(database.connection());
    QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM alarms")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 2);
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
    const QDateTime baseTime = QDateTime::currentDateTimeUtc().addSecs(-3);

    {
        SqliteDatabase database(databasePath);
        QString errorMessage;
        QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
        SqliteTelemetryRepository telemetryRepository(&database);
        SqliteAlarmRepository alarmRepository(&database);
        AsyncTelemetryWriter telemetryWriter(databasePath);
        QVERIFY2(telemetryWriter.start(&errorMessage), qPrintable(errorMessage));
        FakeTransport transport;
        MonitoringService service(
            &transport,
            &telemetryWriter,
            &telemetryRepository,
            &alarmRepository,
            testDevice(deviceId),
            temperatureRule());
        QSignalSpy persistenceErrors(&service, &MonitoringService::persistenceError);

        transport.publish(temperatureSample(deviceId, 72.0, baseTime));
        transport.publish(temperatureSample(deviceId, 85.0, baseTime.addSecs(1)));
        QTRY_VERIFY(service.currentAlarm().has_value());
        QCOMPARE(service.currentAlarm()->state, AlarmState::Active);

        service.acknowledgeAlarm();
        QTRY_COMPARE(service.currentAlarm()->state, AlarmState::Acknowledged);
        QCOMPARE(persistenceErrors.count(), 0);
    }

    {
        SqliteDatabase database(databasePath);
        QString errorMessage;
        QVERIFY2(database.open(&errorMessage), qPrintable(errorMessage));
        SqliteTelemetryRepository telemetryRepository(&database);
        SqliteAlarmRepository alarmRepository(&database);
        AsyncTelemetryWriter telemetryWriter(databasePath);
        QVERIFY2(telemetryWriter.start(&errorMessage), qPrintable(errorMessage));
        FakeTransport transport;
        MonitoringService service(
            &transport,
            &telemetryWriter,
            &telemetryRepository,
            &alarmRepository,
            testDevice(deviceId),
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
        QVERIFY(!service.device().state.lastSeen.isValid());
        QCOMPARE(restoredSamples.size(), 2);
        QCOMPARE(restoredSamples.constFirst().value, 72.0);
        QCOMPARE(restoredSamples.constLast().value, 85.0);
        QCOMPARE(restoredSampleCount, 2);
        QVERIFY(service.currentAlarm().has_value());
        QCOMPARE(service.currentAlarm()->state, AlarmState::Acknowledged);

        transport.publish(temperatureSample(deviceId, 70.0, baseTime.addSecs(2)));
        QTRY_VERIFY(!service.currentAlarm().has_value());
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
