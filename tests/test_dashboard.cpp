#include "app/DeviceFleet.h"
#include "app/DeviceManager.h"
#include "app/ExportController.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteAlarmRuleRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteDeviceRepository.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/DeviceListModel.h"
#include "presentation/HistoryViewModel.h"
#include "presentation/AlarmHistoryViewModel.h"

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTcpServer>
#include <QTcpSocket>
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
    DeviceManager manager(fleet, model);
    HistoryService historyService([path](const TelemetryFilter &filter) {
        return SqliteTelemetryRepository::readPage(path, filter);
    });
    HistoryViewModel history(historyService);
    AlarmHistoryViewModel alarmHistory([path](const AlarmFilter &filter) {
        return SqliteAlarmRepository::readPage(path, filter);
    });
    ExportController csv(path, 30, history, alarmHistory);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("deviceModel"), QVariant::fromValue(&model)},
                                 {QStringLiteral("csv"), QVariant::fromValue(&csv)},
                                 {QStringLiteral("alarmHistory"), QVariant::fromValue(&alarmHistory)},
                                 {QStringLiteral("historyViewModel"), QVariant::fromValue(&history)},
                                 {QStringLiteral("deviceManager"), QVariant::fromValue(&manager)}});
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

    const auto now = QDateTime::currentDateTimeUtc();
    QVERIFY(telemetry.saveBatch({
        {devices[0]->deviceId(), "temperature", 22, "\u00b0C", now.addSecs(-1800)},
        {devices[0]->deviceId(), "temperature", 56, "\u00b0C", now.addSecs(-600)},
        {devices[1]->deviceId(), "humidity", 62, "%", now.addSecs(-300)}}));
    QVERIFY(click("historyToggle"));
    QTRY_COMPARE(read("historySamples", "text").toString(), QStringLiteral("2"));
    QVERIFY(find("exportTelemetry") && find("exportTelemetry")->isEnabled());
    QVERIFY(csv.prepareTelemetry(false));
    const auto sampleFile = directory.filePath("history.csv");
    csv.save(QUrl::fromLocalFile(sampleFile));
    QTRY_VERIFY(!csv.busy());
    QVERIFY(QFileInfo(sampleFile).size() > 0);
    QTRY_VERIFY(find("csvResultButton") && find("csvResultButton")->isVisible());
    QVERIFY(click("csvResultButton"));
    QCOMPARE(read("historyChart", "threshold").toDouble(), 40.);
    QVERIFY(read("historyChart", "ruleEnabled").toBool());
    QVERIFY(click("range_1h"));
    QTRY_COMPARE(read("historyChart", "series").toList().size(), 2);
    auto *plot = find("historyPlot");
    QVERIFY(plot);
    QTRY_VERIFY(plot->width() > 200);
    const auto center = plot->mapToScene(plot->boundingRect().center()).toPoint();
    const auto beforePan = read("historyChart", "from").toDouble();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, center);
    QTest::mouseMove(window, center + QPoint(60, 0), 30);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, center + QPoint(60, 0));
    QTRY_VERIFY(read("historyChart", "from").toDouble() < beforePan);
    const auto shifted = read("historyChart", "from").toDouble();
    QVERIFY(click("refreshHistory"));
    QCOMPARE(read("historyChart", "from").toDouble(), shifted);
    QVERIFY(click("resetHistory"));
    QTRY_COMPARE(read("historyChart", "series").toList().size(), 2);
    QVERIFY(click("zoomIn"));
    QTRY_COMPARE(read("historyChart", "span").toDouble(), 1800000.);
    QTRY_VERIFY(!history.loading() && !read("historyDashboard", "pending").toBool());
    QVERIFY(click("zoomOut"));
    QTRY_COMPARE(read("historyChart", "series").toList().size(), 2);
    QVERIFY(click("metric_humidity"));
    QTRY_COMPARE(read("historySamples", "text").toString(), QStringLiteral("0"));
    QVERIFY(!read("historyChart", "ruleEnabled").toBool());
    QVERIFY(click("deviceSelector1"));
    QTRY_COMPARE(read("historyAverage", "text").toString(), QStringLiteral("62.00 %"));
    QVERIFY(click("fitHistory"));
    QTRY_COMPARE(read("historyChart", "series").toList().size(), 1);
    QCOMPARE(read("historyChart", "span").toDouble(), 1000.);
    QVERIFY(click("deviceSelector0"));
    QVERIFY(click("historyToggle"));
    fleet.start();
    QTRY_VERIFY(find("deviceSelector2") && find("temperatureChart"));
    QTRY_VERIFY(devices[0]->alarmActive() && devices[1]->alarmActive());
    QTRY_VERIFY(devices[0]->sampleCount() >= 2 && devices[1]->sampleCount() >= 2
                && devices[2]->sampleCount() >= 2);
    QCOMPARE(read("onlineCount", "text").toString(), QStringLiteral("3 Online"));
    QVERIFY(click("live_pressure"));
    QCOMPARE(read("temperatureCard", "label").toString(), QStringLiteral("Pressure"));
    QVERIFY(read("temperatureCard", "value").toString().endsWith(" bar"));
    QVERIFY(!devices[0]->ruleEnabled());
    devices[0]->setAlarmThreshold(3.75);
    QCOMPARE(read("thresholdInput", "value").toInt(), 375);
    QCOMPARE(read("thresholdInput", "suffix").toString(), QStringLiteral("bar"));
    QVERIFY(click("ruleToggle"));
    QTRY_VERIFY(devices[0]->alarmActive());
    QCOMPARE(read("temperatureChart", "threshold").toDouble(), 3.75);
    auto *thresholdInput = find("thresholdInput");
    QVERIFY(thresholdInput);
    const auto increment = thresholdInput->mapToScene(
        QPointF(thresholdInput->width() - 15, thresholdInput->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, increment.toPoint());
    QTRY_COMPARE(devices[0]->alarmThreshold(), 3.76);
    QCOMPARE(rules.rule(devices[0]->deviceId(), "pressure")->threshold, 3.76);
    QVERIFY(click("acknowledgeButton"));
    QTRY_VERIFY(devices[0]->alarmAcknowledged());
    QVERIFY(click("alarmSettingsButton"));
    QTRY_VERIFY(find("hysteresisField"));
    QVERIFY(find("hysteresisField")->setProperty("text", QStringLiteral("1")));
    QVERIFY(find("delayField")->setProperty("text", QStringLiteral("2")));
    QVERIFY(click("saveAlarmRule"));
    QCOMPARE(rules.rule(devices[0]->deviceId(), "pressure")->delayMs, 2000);
    QCOMPARE(rules.rule(devices[0]->deviceId(), "pressure")->hysteresis, 1.);
    QVERIFY(click("alarmHistoryButton"));
    QTRY_VERIFY(find("alarmList") && alarmHistory.entries().size() >= 3);
    QVERIFY(click("allAlarmDevices"));
    QTRY_COMPARE(alarmHistory.entries().size(), 2);
    QVERIFY(find("journalStatus")->setProperty("currentIndex", 2));
    QVERIFY(click("journalSearch"));
    QTRY_COMPARE(alarmHistory.entries().size(), 1);
    QCOMPARE(alarmHistory.entries().first().toMap()["metric"].toString(), "Pressure");
    QVERIFY(find("exportAlarms") && find("exportAlarms")->isEnabled());
    QVERIFY(csv.prepareAlarms());
    const auto alarmFile = directory.filePath("alarms.csv");
    csv.save(QUrl::fromLocalFile(alarmFile));
    QTRY_VERIFY(!csv.busy());
    QVERIFY(QFileInfo(alarmFile).size() > 0);
    QTRY_VERIFY(find("csvResultButton") && find("csvResultButton")->isVisible());
    QVERIFY(click("csvResultButton"));
    QVERIFY(find("journalFrom")->setProperty("text", QStringLiteral("invalid")));
    QVERIFY(!find("exportAlarms")->isEnabled());
    QVERIFY(click("journalSearch"));
    QVERIFY(!alarmHistory.errorMessage().isEmpty());
    QVERIFY(click("closeJournal"));
    QVERIFY(click("live_temperature"));
    QVERIFY(devices[0]->alarmActive());
    QVERIFY(!devices[0]->alarmAcknowledged());
    QCOMPARE(devices[0]->alarmThreshold(), 40.);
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

    // Exercise the real popup, including its confirmation and live session changes.
    QVERIFY(click("manageDevices"));
    QTRY_VERIFY(find("deviceNameField"));
    QTRY_COMPARE(read("deviceNameField", "text").toString(), devices[2]->deviceName());
    QVERIFY(click("manageRow0"));
    QCOMPARE(read("deviceNameField", "text").toString(), devices[0]->deviceName());
    QVERIFY(click("addDevice"));
    QVERIFY(find("deviceNameField")->setProperty("text", QStringLiteral("Test pump")));
    QVERIFY(find("deviceDescription")->setProperty("text", QStringLiteral("Second circuit")));
    QVERIFY(click("testConnection"));
    QTRY_COMPARE(read("managementMessage", "text").toString(), QStringLiteral("Test measurement received."));
    QCOMPARE(model.rowCount(), 2);
    QVERIFY(click("saveDevice"));
    QTRY_COMPARE(model.rowCount(), 3);
    const auto added = fleet.devices().last();
    const auto id = added->deviceId();
    QCOMPARE(model.currentDevice(), added);
    QVERIFY(added->online());
    QCOMPARE(added->description(), QStringLiteral("Second circuit"));
    QVERIFY(find("deviceNameField")->setProperty("text", QStringLiteral("Renamed pump")));
    QVERIFY(click("deviceEnabled"));
    QVERIFY(click("saveDevice"));
    QCOMPARE(added->deviceName(), QStringLiteral("Renamed pump"));
    QCOMPARE(model.index(2).data(DeviceListModel::NameRole).toString(), added->deviceName());
    QVERIFY(!added->deviceEnabled());
    QVERIFY(!added->online());
    QVERIFY(click("deviceEnabled"));
    QVERIFY(click("saveDevice"));
    QVERIFY(added->online());
    QVERIFY(find("deviceTransport")->setProperty("currentIndex", 1));
    QTRY_COMPARE(read("deviceTransport", "currentIndex").toInt(), 1);
    if (manager.mqttAvailable()) {
        QVERIFY(find("brokerPort")->setProperty("text", QStringLiteral("0")));
        QVERIFY(click("saveDevice"));
        QVERIFY(!read("managementMessage", "text").toString().isEmpty());
        QCOMPARE(added->transportType(), QStringLiteral("Simulator"));
        QTcpServer broker;
        QVERIFY(broker.listen(QHostAddress::LocalHost));
        QVERIFY(find("brokerHost")->setProperty("text", QStringLiteral("127.0.0.1")));
        QVERIFY(find("brokerPort")->setProperty("text", QString::number(broker.serverPort())));
        QVERIFY(find("brokerUsername")->setProperty("text", QStringLiteral("operator")));
        const auto token = QUuid::createUuid().toString(QUuid::Id128);
        QVERIFY(find("brokerPassword")->setProperty("text", token));
        QVERIFY(click("testConnection"));
        QTRY_VERIFY(broker.hasPendingConnections());
        auto *peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        const auto length = static_cast<quint8>(peer->peek(2)[1]);
        QTRY_COMPARE(peer->bytesAvailable(), 2 + length);
        QVERIFY(peer->readAll().endsWith(token.toUtf8()));
        peer->write(QByteArray::fromHex("20020000"));
        for (int i = 0; i < 2; ++i) {
            QTRY_VERIFY(peer->bytesAvailable() >= 2);
            const int size = 2 + static_cast<quint8>(peer->peek(2)[1]);
            QTRY_VERIFY(peer->bytesAvailable() >= size);
            const auto subscribe = peer->read(size);
            QCOMPARE(subscribe[0], char(0x82));
            peer->write(QByteArray::fromHex("9003") + subscribe.mid(2, 2) + char(1));
        }
        QTRY_VERIFY(read("managementMessage", "text").toString().startsWith("Broker connected"));
        QTRY_COMPARE(peer->state(), QAbstractSocket::UnconnectedState);
        QCOMPARE(added->transportType(), QStringLiteral("Simulator"));
        QVERIFY(added->online());
        QVERIFY(click("deviceEnabled"));
        QVERIFY(click("saveDevice"));
        QCOMPARE(added->transportType(), QStringLiteral("MQTT"));
        QCOMPARE(fleet.configuration(id)->mqtt.port, broker.serverPort());
        QVERIFY(read("brokerPassword", "text").toString().isEmpty());
        const auto draft = manager.draft(id.toString());
        QVERIFY(!draft.contains("password"));
        QSqlQuery stored(database.connection());
        stored.prepare(QStringLiteral("SELECT * FROM devices WHERE id=?"));
        stored.addBindValue(id.toString(QUuid::WithoutBraces));
        QVERIFY(stored.exec() && stored.next());
        QCOMPARE(stored.value("mqtt_username").toString(), QStringLiteral("operator"));
        for (int i = 0; i < stored.record().count(); ++i) {
            QVERIFY(!stored.value(i).toString().contains(token));
        }
        stored.finish();
        QVERIFY(!added->deviceEnabled());
    }
    QVERIFY(click("deleteDevice"));
    QVERIFY(click("cancelDevice"));
    QCOMPARE(model.rowCount(), 3);
    QVERIFY(click("deleteDevice"));
    QVERIFY(click("confirmDelete"));
    QCOMPARE(model.rowCount(), 2);
    QVERIFY(!fleet.configuration(id));
    const auto recorded = telemetry.sampleCount(id, QStringLiteral("temperature"));
    QVERIFY(recorded > 0);
    auto draft = manager.draft({});
    draft["uuid"] = id.toString(QUuid::WithoutBraces);
    draft["name"] = QStringLiteral("Restored pump");
    draft["enabled"] = false;
    QCOMPARE(manager.save({}, draft, {}), QString{});
    QCOMPARE(fleet.devices().last()->sampleCount(), recorded);
    QVERIFY(!manager.save({}, draft, {}).isEmpty());
    QCOMPARE(model.rowCount(), 3);
    for (const auto &config : catalog.devices()) {
        QVERIFY(manager.remove(config.id.toString()).isEmpty());
    }
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(click("addDevice"));
    QVERIFY(find("deviceNameField")->setProperty("text", QStringLiteral("First sensor")));
    QVERIFY(click("saveDevice"));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.currentIndex(), 0);
    QVERIFY(fleet.devices().first()->online());
}

} // namespace equipment

QTEST_MAIN(equipment::TestDashboard)

#include "test_dashboard.moc"
