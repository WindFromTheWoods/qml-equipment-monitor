#include "app/DeviceManager.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteAlarmRuleRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteDeviceRepository.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/DeviceListModel.h"

#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace equipment {
namespace {

// A new instance reopens the file with a fresh writer, repository set and fleet.
struct Runtime {
    SqliteDatabase db;
    SqliteDeviceRepository catalog{&db};
    SqliteAlarmRuleRepository rules{&db};
    SqliteTelemetryRepository history{&db};
    SqliteAlarmRepository alarms{&db};
    AsyncTelemetryWriter writer;
    DeviceFleet fleet{&writer, &history, &alarms};
    DeviceListModel model;
    DeviceManager manager{fleet, model};
    QString error;

    explicit Runtime(const QString &path) : db(path), writer(path) {}

    bool open()
    {
        if (!db.openForUi(&error) || !writer.start(&error)
            || !fleet.loadConfiguration(catalog, rules, error)) {
            return false;
        }
        for (auto *device : fleet.devices()) {
            if (!model.insertDevice(model.rowCount(), device)) {
                error = QStringLiteral("Cannot populate dashboard");
                return false;
            }
        }
        fleet.restoreHistory();
        fleet.start();
        return true;
    }
};

} // namespace

/** @brief Exercises live management commands backed by a real SQLite catalog. */
class TestDeviceManagement final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Remove a streaming device without interrupting another session or losing history. */
    void removesRunningDevice()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("devices.sqlite");
        const auto metric = QStringLiteral("temperature");
        const auto id = QUuid::createUuid();
        qint64 recorded = 0;
        {
            Runtime app(path);
            QVERIFY2(app.open(), qPrintable(app.error));
            auto *other = app.fleet.devices().first();
            const auto before = app.model.rowCount();
            auto fields = app.manager.draft({});
            fields["uuid"] = id.toString(QUuid::WithoutBraces);
            fields["name"] = "Live motor";
            QCOMPARE(app.manager.save({}, fields, {}), QString{});
            QCOMPARE(app.model.rowCount(), before + 1);
            QPointer<TelemetryViewModel> live = app.fleet.devices().last();
            QCOMPARE(app.model.currentDevice(), live.data());
            QVERIFY(live->online());
            QTRY_VERIFY(live->sampleCount() >= 2);
            QVERIFY(!app.manager.save({}, fields, {}).isEmpty());
            QCOMPARE(app.model.rowCount(), before + 1);
            recorded = live->sampleCount();
            const auto otherCount = other->sampleCount();
            QSignalSpy removed(&app.model, &DeviceListModel::rowsRemoved);
            QCOMPARE(app.manager.remove(id.toString()), QString{});
            QVERIFY(live.isNull());
            QCOMPARE(removed.size(), 1);
            QCOMPARE(app.model.rowCount(), before);
            QVERIFY(!app.fleet.configuration(id));
            QTRY_VERIFY(other->sampleCount() > otherCount);
            QVERIFY(other->online());
            QCOMPARE(app.history.sampleCount(id, metric), recorded);
        }
        Runtime reopened(path);
        QVERIFY2(reopened.open(), qPrintable(reopened.error));
        QVERIFY(!reopened.fleet.configuration(id));
        QCOMPARE(reopened.history.sampleCount(id, metric), recorded);
        auto fields = reopened.manager.draft({});
        fields["uuid"] = id.toString();
        fields["name"] = "Recovered motor";
        fields["enabled"] = false;
        QCOMPARE(reopened.manager.save({}, fields, {}), QString{});
        QCOMPARE(reopened.fleet.devices().last()->sampleCount(), recorded);
        QVERIFY(!reopened.fleet.devices().last()->monitoringActive());
    }

    /** @brief Restores saved identity, metadata, transport settings and enabled state from disk. */
    void restoresEditedConfiguration()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("restart.sqlite");
        const auto id = QUuid::createUuid();
        const auto uuid = id.toString(QUuid::WithoutBraces);
        qint64 recorded = 0;
        {
            Runtime app(path);
            QVERIFY2(app.open(), qPrintable(app.error));
            auto fields = app.manager.draft({});
            fields["uuid"] = uuid;
            fields["name"] = "Pump";
            QCOMPARE(app.manager.save({}, fields, {}), QString{});
            auto *device = app.fleet.devices().last();
            QVERIFY(device->online());
            recorded = device->sampleCount();
            QVERIFY(recorded > 0);
            fields["name"] = "Pump B";
            fields["category"] = "Pump";
            fields["description"] = "Secondary cooling loop";
            fields["enabled"] = false;
            if (app.manager.mqttAvailable()) {
                fields["transport"] = "MQTT";
                fields["host"] = "pump.example";
                fields["port"] = "2883";
                fields["username"] = "operator";
            }
            QCOMPARE(app.manager.save(uuid, fields, {}), QString{});
            QCOMPARE(app.model.currentDevice(), device);
            QVERIFY(!device->monitoringActive());
            QVERIFY2(app.writer.flush(&app.error), qPrintable(app.error));
        }

        Runtime app(path);
        QVERIFY2(app.open(), qPrintable(app.error));
        const auto config = app.fleet.configuration(id);
        QVERIFY(config.has_value());
        QCOMPARE(config->name, QStringLiteral("Pump B"));
        QCOMPARE(config->description, QStringLiteral("Secondary cooling loop"));
        QCOMPARE(config->type, QStringLiteral("Pump"));
        QVERIFY(!config->enabled);
        if (app.manager.mqttAvailable()) {
            QCOMPARE(config->transportType, TransportType::MQTT);
            QCOMPARE(config->mqtt.host, QStringLiteral("pump.example"));
            QCOMPARE(config->mqtt.port, 2883);
            QCOMPARE(config->mqtt.username, QStringLiteral("operator"));
        } else {
            QCOMPARE(config->transportType, TransportType::Simulator);
        }
        auto *device = app.fleet.devices().last();
        QCOMPARE(device->deviceId(), id);
        QCOMPARE(device->sampleCount(), recorded);
        QVERIFY(!device->monitoringActive());
        auto fields = app.manager.draft(uuid);
        fields["enabled"] = true;
        fields["transport"] = "Simulator";
        QCOMPARE(app.manager.save(uuid, fields, {}), QString{});
        QVERIFY(device->online());
        QTRY_VERIFY(device->sampleCount() > recorded);
    }
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestDeviceManagement)
#include "test_device_management.moc"
