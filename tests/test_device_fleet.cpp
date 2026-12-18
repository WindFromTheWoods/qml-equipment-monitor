/**
 * @file test_device_fleet.cpp
 * @brief Verifies dashboard selection and independent monitoring through shared storage.
 */

#include "app/DeviceFleet.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/DeviceListModel.h"
#include "presentation/TelemetryViewModel.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

namespace equipment {

class TestDeviceFleet final : public QObject {
    Q_OBJECT

private slots:
    void updatesOnlyAffectedRowsAndRoles();
    void isolatesDevicesAcrossSelectionAndRestart();
};

void TestDeviceFleet::updatesOnlyAffectedRowsAndRoles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("model.sqlite"));
    QString error;
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    AsyncTelemetryWriter writer(path);
    QVERIFY2(writer.start(&error), qPrintable(error));
    DeviceFleet fleet(&writer, &telemetry, &alarms);
    const auto devices = fleet.devices();
    using Model = DeviceListModel;
    Model model;
    const auto names = model.roleNames();
    QCOMPARE(names.value(Model::IdRole), QByteArray("id"));
    QCOMPARE(names.value(Model::NameRole), QByteArray("name"));
    QCOMPARE(names.value(Model::TypeRole), QByteArray("type"));
    QCOMPARE(names.value(Model::StatusRole), QByteArray("status"));
    QCOMPARE(names.value(Model::TemperatureRole), QByteArray("temperature"));
    QCOMPARE(names.value(Model::AlarmStateRole), QByteArray("alarmState"));
    QCOMPARE(names.value(Model::LastSeenRole), QByteArray("lastSeen"));
    QCOMPARE(names.value(Model::EnabledRole), QByteArray("enabled"));
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QSignalSpy inserted(&model, &Model::rowsInserted);
    QSignalSpy removed(&model, &Model::rowsRemoved);
    QSignalSpy changed(&model, &Model::dataChanged);
    QSignalSpy reset(&model, &Model::modelReset);
    QSignalSpy selection(&model, &Model::currentDeviceChanged);
    QSignalSpy onlineChanges(&model, &Model::onlineCountChanged);
    QCOMPARE(model.onlineCount(), 0);
    QCOMPARE(model.currentIndex(), -1);
    QVERIFY(!model.currentDevice());
    QVERIFY(!model.insertDevice(0, nullptr));
    QVERIFY(!model.insertDevice(1, devices[0]));
    QVERIFY(model.insertDevice(0, devices[1]));
    QVERIFY(!model.insertDevice(0, devices[1]));
    QVERIFY(model.insertDevice(0, devices[0]));
    QCOMPARE(inserted.count(), 2);
    QCOMPARE(model.currentDevice(), devices[1]);
    QCOMPARE(model.currentIndex(), 1);
    QCOMPARE(selection.count(), 1);

    devices[0]->startMonitoring();
    QCOMPARE(model.onlineCount(), 1);
    QCOMPARE(onlineChanges.count(), 1);
    QVERIFY(!changed.isEmpty());
    for (const auto &event : changed) {
        QCOMPARE(event[0].toModelIndex(), model.index(0));
        QCOMPARE(event[1].toModelIndex(), model.index(0));
    }
    devices[0]->stopMonitoring();
    QCOMPARE(model.onlineCount(), 0);
    QCOMPARE(onlineChanges.count(), 2);
    changed.clear();

    const auto pump = model.index(1);
    QCOMPARE(pump.data(Model::IdRole).toUuid(), devices[1]->deviceId());
    QCOMPARE(pump.data(Model::NameRole).toString(), devices[1]->deviceName());
    QCOMPARE(pump.data(Model::TypeRole).toString(), devices[1]->deviceType());
    QCOMPARE(pump.data(Model::AlarmStateRole).toString(), QStringLiteral("Normal"));
    QVERIFY(pump.data(Model::EnabledRole).toBool());
    devices[1]->startMonitoring();
    QCOMPARE(pump.data(Model::TemperatureRole).toDouble(), devices[1]->currentTemperature());
    QCOMPARE(pump.data(Model::StatusRole).toString(), devices[1]->statusText());
    QList<int> roles;
    for (const auto &event : changed) {
        QCOMPARE(event[0].toModelIndex(), pump);
        QCOMPARE(event[1].toModelIndex(), pump);
        const auto updates = event[2].value<QList<int>>();
        QVERIFY(!updates.isEmpty());
        roles.append(updates);
    }
    QList<int> expected{Model::StatusRole, Model::StatusTextRole, Model::OnlineRole,
                        Model::TemperatureRole, Model::LastSeenRole};
    std::sort(expected.begin(), expected.end());
    std::sort(roles.begin(), roles.end());
    QCOMPARE(roles, expected);

    QVERIFY(model.removeRow(0));
    QCOMPARE(model.currentIndex(), 0);
    QCOMPARE(model.currentDevice(), devices[1]);
    QVERIFY(model.insertDevice(1, devices[2]));
    QVERIFY(model.removeRow(0));
    QCOMPARE(model.currentIndex(), 0);
    QCOMPARE(model.currentDevice(), devices[2]);
    QCOMPARE(model.onlineCount(), 0);
    QCOMPARE(selection.count(), 2);
    changed.clear();
    devices[1]->stopMonitoring();
    QVERIFY(changed.isEmpty());
    QVERIFY(model.insertDevice(1, devices[1]));
    devices[1]->startMonitoring();
    changed.clear();
    devices[1]->stopMonitoring();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first()[0].toModelIndex(), model.index(1));
    QVERIFY(!model.removeRows(1, 2));
    QVERIFY(model.removeRows(0, 2));
    QCOMPARE(removed.count(), 3);
    QCOMPARE(model.currentIndex(), -1);
    QVERIFY(!model.currentDevice());
    QVERIFY(model.insertDevice(0, devices[0]));
    QCOMPARE(model.currentDevice(), devices[0]);
    QVERIFY(model.removeRow(0));
    {
        DeviceFleet temporary(&writer, &telemetry, &alarms);
        temporary.devices().first()->startMonitoring();
        QVERIFY(model.insertDevice(0, temporary.devices().first()));
        QVERIFY(model.insertDevice(1, devices[1]));
        QCOMPARE(model.onlineCount(), 1);
    }
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.onlineCount(), 0);
    QCOMPARE(model.currentDevice(), devices[1]);
    QVERIFY(model.insertDevice(1, devices[2]));
    devices[1]->setAlarmThreshold(40);
    devices[1]->startMonitoring();
    const auto previousSamples = devices[1]->sampleCount();
    onlineChanges.clear();
    model.setCurrentIndex(1);
    QTRY_VERIFY(devices[1]->sampleCount() > previousSamples && devices[1]->alarmActive());
    QCOMPARE(model.currentDevice(), devices[2]);
    QCOMPARE(model.onlineCount(), 1);
    QVERIFY(onlineChanges.isEmpty());
    QVERIFY(reset.isEmpty());
}

void TestDeviceFleet::isolatesDevicesAcrossSelectionAndRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("fleet.sqlite"));
    QString error;
    SqliteDatabase database(path);
    QVERIFY2(database.open(&error), qPrintable(error));
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    AsyncTelemetryWriter writer(path);
    QVERIFY2(writer.start(&error), qPrintable(error));

    QList<QVariantList> series;
    {
        DeviceFleet fleet(&writer, &telemetry, &alarms);
        fleet.restoreHistory();
        const auto devices = fleet.devices();
        QCOMPARE(devices.size(), 3);
        DeviceListModel model(devices);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model.rowCount(), devices.size());
        QCOMPARE(model.currentIndex(), 0);
        QCOMPARE(model.currentDevice(), devices[0]);
        QCOMPARE(devices[0]->deviceName(), QStringLiteral("Compressor A-17"));
        QCOMPARE(devices[0]->deviceType(), QStringLiteral("Compressor"));
        QCOMPARE(devices[1]->deviceType(), QStringLiteral("Pump"));
        QCOMPARE(devices[2]->deviceType(), QStringLiteral("Motor"));
        const auto second = model.index(1, 0);
        QCOMPARE(second.data(DeviceListModel::DeviceNameRole).toString(), devices[1]->deviceName());
        QCOMPARE(second.data(DeviceListModel::DeviceIdRole).toUuid(), devices[1]->deviceId());
        QCOMPARE(second.data(DeviceListModel::DeviceTypeRole).toString(), QStringLiteral("Pump"));
        QVERIFY(!second.data(DeviceListModel::DescriptionRole).toString().isEmpty());
        QCOMPARE(second.data(DeviceListModel::TransportTypeRole).toString(), QStringLiteral("Simulator"));
        QVERIFY(second.data(DeviceListModel::DeviceEnabledRole).toBool());
        QVERIFY(!second.data(DeviceListModel::LastSeenRole).toDateTime().isValid());

        devices[2]->setAlarmThreshold(120);
        fleet.start();
        QCOMPARE(model.onlineCount(), 3);
        QCOMPARE(second.data(DeviceListModel::LastSeenRole).toDateTime(), devices[1]->lastSeen());
        for (auto *device : devices) {
            QVERIFY(device->deviceEnabled());
            QVERIFY(device->lastSeen().isValid());
            QVERIFY(device->online());
            QCOMPARE(device->sampleCount(), 1);
        }

        model.setCurrentIndex(1);
        QCOMPARE(model.currentDevice(), devices[1]);
        model.setCurrentIndex(-1);
        model.setCurrentIndex(model.rowCount());
        QCOMPARE(model.currentIndex(), 1);
        auto *selected = qobject_cast<TelemetryViewModel *>(model.currentDevice());
        QVERIFY(selected);
        QCOMPARE(second.data(DeviceListModel::OnlineRole), QVariant(true));
        selected->stopMonitoring();
        QCOMPARE(model.onlineCount(), 2);
        QCOMPARE(second.data(DeviceListModel::OnlineRole), QVariant(false));
        QVERIFY(!selected->online());
        QVERIFY(devices[0]->online());
        QVERIFY(devices[2]->online());
        selected->startMonitoring();
        QCOMPARE(selected->sampleCount(), 2);

        // Freeze the simulator clocks before processing queued worker notifications.
        for (auto *device : devices) {
            device->stopMonitoring();
            series.append(device->temperatureSeries());
        }
        selected->setAlarmThreshold(40);
        model.setCurrentIndex(0);
        QCOMPARE(devices[0]->alarmThreshold(), 80);
        devices[0]->setAlarmThreshold(40);
        QTRY_VERIFY(selected->alarmActive() && devices[0]->alarmActive());
        QCOMPARE(second.data(DeviceListModel::AlarmActiveRole), QVariant(true));
        QCOMPARE(second.data(DeviceListModel::AlarmStateRole).toString(), QStringLiteral("Active"));
        QSignalSpy changed(&model, &DeviceListModel::dataChanged);
        selected->acknowledgeAlarm();
        QTRY_VERIFY(selected->alarmAcknowledged());
        QCOMPARE(second.data(DeviceListModel::AlarmStateRole).toString(), QStringLiteral("Acknowledged"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.first()[0].toModelIndex(), second);
        QCOMPARE(changed.first()[2].value<QList<int>>(), QList<int>{DeviceListModel::AlarmStateRole});
        QVERIFY(!devices[0]->alarmAcknowledged());
        QVERIFY(!devices[2]->alarmActive());
        QVERIFY2(writer.flush(&error), qPrintable(error));
    }

    const QUuid legacyId(QStringLiteral("{9ad485f6-d455-4e19-92df-828aacdac061}"));
    QCOMPARE(telemetry.sampleCount(legacyId, QStringLiteral("temperature")), 1);
    DeviceFleet restored(&writer, &telemetry, &alarms);
    restored.restoreHistory();
    const auto devices = restored.devices();
    QCOMPARE(devices.size(), series.size());
    for (qsizetype i = 0; i < devices.size(); ++i) {
        QVERIFY(!devices[i]->lastSeen().isValid());
        QCOMPARE(devices[i]->temperatureSeries(), series[i]);
        QCOMPARE(devices[i]->sampleCount(), i == 1 ? 2 : 1);
    }
    QVERIFY(devices[0]->alarmActive());
    QVERIFY(!devices[0]->alarmAcknowledged());
    QVERIFY(devices[1]->alarmAcknowledged());
    QVERIFY(!devices[2]->alarmActive());
}

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestDeviceFleet)

#include "test_device_fleet.moc"
