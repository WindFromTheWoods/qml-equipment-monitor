#include "app/DeviceFleet.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteAlarmRuleRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteDeviceRepository.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/DeviceListModel.h"

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

namespace equipment {
namespace {

// ListView delegates belong to the visual tree, not necessarily the QObject tree.
QQuickItem *findItem(QQuickItem *item, const QString &name)
{
    if (item->objectName() == name) {
        return item;
    }
    for (auto *child : item->childItems()) {
        if (auto *match = findItem(child, name)) {
            return match;
        }
    }
    return nullptr;
}

} // namespace

/** @brief Exercises the QML dashboard against live simulator sessions. */
class TestDashboard final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Checks selection, independent chart data and control routing during live updates. */
    void switchesLiveDevicesAndRoutesCommands();
};

void TestDashboard::switchesLiveDevicesAndRoutesCommands()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("dashboard.sqlite"));
    QString error;
    SqliteDatabase database(path);
    QVERIFY2(database.openForUi(&error), qPrintable(error));
    SqliteDeviceRepository catalog(&database);
    SqliteAlarmRuleRepository rules(&database);
    SqliteTelemetryRepository telemetry(&database);
    SqliteAlarmRepository alarms(&database);
    AsyncTelemetryWriter writer(path);
    QVERIFY2(writer.start(&error), qPrintable(error));
    DeviceFleet fleet(&writer, &telemetry, &alarms);
    QVERIFY2(fleet.loadConfiguration(catalog, rules, error), qPrintable(error));
    const auto devices = fleet.devices();
    QCOMPARE(devices.size(), 3);

    // Keep the thresholds outside the simulator range, regardless of random phase.
    constexpr int thresholds[] = {40, 45, 120};
    DeviceListModel model(devices);
    for (int i = 0; i < model.rowCount(); ++i) {
        devices[i]->setAlarmThreshold(thresholds[i]);
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("deviceModel"), QVariant::fromValue(&model)}});
    engine.loadFromModule(QStringLiteral("EquipmentMonitor"), QStringLiteral("Main"));
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    QVERIFY(window);
    window->resize(940, 640);
    const auto find = [window](const QString &name) {
        return findItem(window->contentItem(), name);
    };
    const auto click = [&find](const QString &name) {
        auto *button = find(name);
        return button && button->isVisible() && button->isEnabled()
            && QMetaObject::invokeMethod(button, "click");
    };
    const auto read = [&find](const QString &name, const char *property) {
        auto *item = find(name);
        return item ? item->property(property) : QVariant{};
    };

    fleet.start();
    QTRY_VERIFY(find("deviceSelector2") && find("temperatureChart"));
    QTRY_VERIFY(devices[0]->alarmActive() && devices[1]->alarmActive());
    QTRY_VERIFY(devices[0]->sampleCount() >= 2 && devices[1]->sampleCount() >= 2
                && devices[2]->sampleCount() >= 2);
    QCOMPARE(read("onlineCount", "text").toString(), QStringLiteral("3 Online"));
    QVERIFY(click("deviceSelector1"));
    QVERIFY(click("acknowledgeButton"));
    QTRY_VERIFY(devices[1]->alarmAcknowledged());

    for (int i : {2, 0, 1}) {
        QVERIFY(click(QStringLiteral("deviceSelector%1").arg(i)));
        auto *device = devices[i];
        QCOMPARE(model.currentDevice(), device);
        QCOMPARE(read("deviceTitle", "text").toString(), device->deviceName());
        QCOMPARE(read("temperatureChart", "series").toList(), device->temperatureSeries());
        QCOMPARE(read("temperatureChart", "threshold").toDouble(), double(thresholds[i]));
        QCOMPARE(read("thresholdInput", "value").toInt(), thresholds[i]);
        QCOMPARE(read("temperatureCard", "value").toString(),
                 QString::number(device->currentTemperature(), 'f', 1) + QStringLiteral(" \u00b0C"));
        QCOMPARE(read("statusCard", "value").toString(),
                 i == 2 ? QStringLiteral("Normal") : QStringLiteral("Alarm"));
        QCOMPARE(read("alarmPanel", "alarmActive").toBool(), i != 2);
        QCOMPARE(read("alarmPanel", "acknowledged").toBool(), i == 1);
        QCOMPARE(read("alarmPanel", "message").toString(), device->alarmMessage());
    }

    QVERIFY(click("monitoringButton"));
    QCOMPARE(read("onlineCount", "text").toString(), QStringLiteral("2 Online"));
    QVERIFY(!devices[1]->online());
    const auto frozen = devices[1]->temperatureSeries();
    const auto first = devices[0]->sampleCount();
    const auto third = devices[2]->sampleCount();
    QTRY_VERIFY(devices[0]->sampleCount() > first && devices[2]->sampleCount() > third);
    QCOMPARE(read("temperatureChart", "series").toList(), frozen);
    QVERIFY(click("monitoringButton"));
    QVERIFY(devices[1]->online());
    QCOMPARE(read("onlineCount", "text").toString(), QStringLiteral("3 Online"));

    // Removing the selected session must update the dashboard even if the row stays at 1.
    const auto selectedId = devices[1]->deviceId();
    QVERIFY2(fleet.removeDevice(selectedId, error), qPrintable(error));
    QCOMPARE(model.currentDevice(), devices[2]);
    QTRY_COMPARE(read("deviceTitle", "text").toString(), devices[2]->deviceName());
    QCOMPARE(read("onlineCount", "text").toString(), QStringLiteral("2 Online"));
    QCOMPARE(read("temperatureChart", "series").toList(), devices[2]->temperatureSeries());
    QCOMPARE(read("thresholdInput", "value").toInt(), thresholds[2]);
    QCOMPARE(read("statusCard", "value").toString(), QStringLiteral("Normal"));
}

} // namespace equipment

QTEST_MAIN(equipment::TestDashboard)

#include "test_dashboard.moc"
