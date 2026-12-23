/**
 * @file main.cpp
 * @brief Composes and starts the Equipment Monitor desktop application.
 */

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
#include "presentation/platform/WindowStyle.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>

#include <cstdlib>

/**
 * @brief Creates application services, exposes the view model, and runs Qt.
 * @param argc Number of command-line arguments.
 * @param argv Command-line argument values.
 * @return The Qt event loop exit code.
 */
int main(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Equipment Monitor"));
    QGuiApplication::setOrganizationName(QStringLiteral("Equipment Monitor"));
    QGuiApplication::setWindowIcon(
        QIcon(QStringLiteral(":/qt/qml/EquipmentMonitor/icons/application.png")));

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption retentionOption(
        QStringLiteral("retention-days"),
        QStringLiteral("Keep telemetry for 1 to 36500 days (default 30)."),
        QStringLiteral("days"),
        QStringLiteral("30"));
    parser.addOption(retentionOption);
    parser.process(application);
    bool validDays = false;
    const int retentionDays = parser.value(retentionOption).toInt(&validDays);
    if (!validDays || retentionDays < 1 || retentionDays > 36'500) {
        qCritical() << "--retention-days requires an integer from 1 to 36500.";
        return EXIT_FAILURE;
    }

    qRegisterMetaType<equipment::TelemetrySample>();
    qRegisterMetaType<equipment::DeviceStatus>();

    const QString applicationDataPath = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);
    const QString databasePath = QDir(applicationDataPath).filePath(
        QStringLiteral("equipment-monitor.sqlite"));

    equipment::SqliteDatabase database(databasePath);
    QString databaseError;
    if (!database.openForUi(&databaseError)) {
        qCritical().noquote() << databaseError;
        return EXIT_FAILURE;
    }

    equipment::SqliteAlarmRepository alarmRepository(&database);
    equipment::SqliteDeviceRepository deviceRepository(&database);
    equipment::SqliteAlarmRuleRepository ruleRepository(&database);
    equipment::AsyncTelemetryWriter telemetryWriter(
        databasePath,
        equipment::AsyncTelemetryWriterOptions{
            .batchSize = 128,
            .maximumQueueSize = 10'000,
            .flushIntervalMs = 250,
            .retentionDays = retentionDays,
        });
    if (!telemetryWriter.start(&databaseError)) {
        qCritical().noquote() << databaseError;
        return EXIT_FAILURE;
    }

    // History restoration can run before the worker finishes its first sweep.
    equipment::SqliteTelemetryRepository telemetryRepository(
        &database, QDateTime::currentDateTimeUtc().addDays(-retentionDays));
    equipment::DeviceFleet fleet(&telemetryWriter, &telemetryRepository, &alarmRepository);
    if (!fleet.loadConfiguration(deviceRepository, ruleRepository, databaseError)) {
        qCritical().noquote() << databaseError;
        return EXIT_FAILURE;
    }
    equipment::DeviceListModel deviceModel(fleet.devices());
    equipment::DeviceManager deviceManager(fleet, deviceModel);
    QObject::connect(
        &telemetryWriter,
        &equipment::ITelemetryWriter::persistenceError,
        &application,
        [](const QString &message) { qWarning().noquote() << message; });
    fleet.restoreHistory();

    QSettings preferences;
    const auto selectionKey = QStringLiteral("dashboard/selectedDevice");
    const auto themeKey = QStringLiteral("appearance/lightTheme");
    const auto sizeKey = QStringLiteral("window/size");
    const auto maximizedKey = QStringLiteral("window/maximized");
    const auto selectedId = preferences.value(selectionKey).toUuid();
    for (int row = 0; row < deviceModel.rowCount(); ++row) {
        if (deviceModel.index(row).data(equipment::DeviceListModel::IdRole).toUuid() == selectedId) {
            deviceModel.setCurrentIndex(row);
            break;
        }
    }

    equipment::HistoryService historyService([databasePath, retentionDays](
                                                const equipment::TelemetryFilter &filter) {
        return equipment::SqliteTelemetryRepository::readPage(
            databasePath, filter, QDateTime::currentDateTimeUtc().addDays(-retentionDays));
    });
    equipment::HistoryViewModel historyViewModel(historyService);
    equipment::AlarmHistoryViewModel alarmHistory([databasePath](const equipment::AlarmFilter &filter) {
        return equipment::SqliteAlarmRepository::readPage(databasePath, filter);
    });
    equipment::ExportController csv(databasePath, retentionDays, historyViewModel, alarmHistory);
    QVariantMap initialProperties{
        {QStringLiteral("csv"), QVariant::fromValue(&csv)},
        {QStringLiteral("alarmHistory"), QVariant::fromValue(&alarmHistory)},
        {QStringLiteral("historyViewModel"), QVariant::fromValue(&historyViewModel)},
        {QStringLiteral("deviceManager"), QVariant::fromValue(&deviceManager)},
        {QStringLiteral("deviceModel"), QVariant::fromValue(&deviceModel)},
        {QStringLiteral("lightTheme"), preferences.value(themeKey, false).toBool()},
    };
    const auto size = preferences.value(sizeKey).toSize();
    if (!size.isEmpty()) {
        initialProperties.insert(QStringLiteral("initialSize"),
                                 size.boundedTo(application.primaryScreen()->availableSize()));
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties(initialProperties);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &application,
        [] { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("EquipmentMonitor"), QStringLiteral("Main"));
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0))) {
        const auto updateCaption = [window] {
            equipment::applyWindowStyle(
                window,
                window->property("captionColor").value<QColor>(),
                window->property("captionTextColor").value<QColor>());
        };
        updateCaption();
        QObject::connect(window, &QQuickWindow::colorChanged, window, updateCaption, Qt::QueuedConnection);

        if (preferences.value(maximizedKey, false).toBool()) {
            window->showMaximized();
        }
        QObject::connect(&application, &QCoreApplication::aboutToQuit, window, [&, window] {
            const auto states = window->windowStates();
            if (states == Qt::WindowNoState) {
                preferences.setValue(sizeKey, window->size());
            }
            preferences.setValue(maximizedKey, states.testFlag(Qt::WindowMaximized));
            preferences.setValue(themeKey, window->property("lightTheme"));
            const auto selected = deviceModel.index(deviceModel.currentIndex());
            const auto id = selected.data(equipment::DeviceListModel::IdRole).toUuid();
            preferences.setValue(selectionKey, id.toString(QUuid::WithoutBraces));
            preferences.sync();
            if (preferences.status() != QSettings::NoError) {
                qWarning() << "Could not save dashboard preferences.";
            }
        });
    }
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &deviceModel, [&fleet] {
        fleet.stop();
    });
    QObject::connect(&application, &QCoreApplication::aboutToQuit,
                     &deviceManager, &equipment::DeviceManager::cancelTest);
    fleet.start();

    return application.exec();
}
