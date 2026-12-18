/**
 * @file main.cpp
 * @brief Composes and starts the Equipment Monitor desktop application.
 */

#include "app/DeviceFleet.h"
#include "infrastructure/AsyncTelemetryWriter.h"
#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"
#include "presentation/DeviceListModel.h"
#include "presentation/platform/WindowStyle.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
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
    if (!database.open(&databaseError)) {
        qCritical().noquote() << databaseError;
        return EXIT_FAILURE;
    }

    equipment::SqliteAlarmRepository alarmRepository(&database);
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
    const auto devices = fleet.devices();
    if (devices.isEmpty()) {
        qCritical() << "No devices with supported transports in the catalog.";
        return EXIT_FAILURE;
    }
    equipment::DeviceListModel deviceModel(devices);
    QObject::connect(
        &telemetryWriter,
        &equipment::ITelemetryWriter::persistenceError,
        &application,
        [](const QString &message) { qWarning().noquote() << message; });
    fleet.restoreHistory();

    QQmlApplicationEngine engine;
    engine.setInitialProperties(QVariantMap{
        {QStringLiteral("deviceModel"), QVariant::fromValue(&deviceModel)},
    });

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &application,
        [] { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("EquipmentMonitor"), QStringLiteral("Main"));
    if (auto *window = qobject_cast<QWindow *>(engine.rootObjects().value(0))) {
        equipment::applyWindowStyle(
            window,
            window->property("captionColor").value<QColor>(),
            window->property("captionTextColor").value<QColor>());
    }
    fleet.start();

    return application.exec();
}
