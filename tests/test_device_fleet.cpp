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
#include <QTemporaryDir>
#include <QTest>

namespace equipment {

class TestDeviceFleet final : public QObject {
    Q_OBJECT

private slots:
    void isolatesDevicesAcrossSelectionAndRestart();
};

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
        selected->acknowledgeAlarm();
        QTRY_VERIFY(selected->alarmAcknowledged());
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
