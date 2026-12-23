/**
 * @file SqliteDatabase.cpp
 * @brief Implements SQLite connection ownership and schema migrations.
 */

#include "infrastructure/SqliteDatabase.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <utility>

namespace equipment {

SqliteDatabase::SqliteDatabase(QString databasePath, QString connectionName)
    : m_databasePath(std::move(databasePath))
    , m_connectionName(connectionName.isEmpty()
              ? QStringLiteral("equipment-monitor-%1")
                    .arg(QUuid::createUuid().toString(QUuid::WithoutBraces))
              : std::move(connectionName))
{
}

SqliteDatabase::~SqliteDatabase()
{
    if (m_database.isValid()) {
        m_database.close();
        m_database = QSqlDatabase{};
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool SqliteDatabase::openReadOnly(QString *errorMessage)
{
    if (m_database.isValid()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Read-only access requires a new SQLite connection.");
        return false;
    }
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(m_databasePath);
    m_database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=3000"));
    const bool opened = m_database.open();
    if (errorMessage)
        *errorMessage = opened ? QString{} : m_database.lastError().text();
    return opened;
}

bool SqliteDatabase::open(QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }

    if (isOpen()) {
        return true;
    }

    if (m_databasePath != QStringLiteral(":memory:")) {
        const QFileInfo databaseFile(m_databasePath);
        QDir parentDirectory = databaseFile.absoluteDir();
        if (!parentDirectory.exists() && !parentDirectory.mkpath(QStringLiteral("."))) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("Cannot create database directory: %1")
                                    .arg(parentDirectory.absolutePath());
            }
            return false;
        }
    }

    if (!m_database.isValid()) {
        m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
        m_database.setDatabaseName(m_databasePath);
    }
    if (!m_database.open()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot open SQLite database: %1")
                                .arg(m_database.lastError().text());
        }
        return false;
    }

    QSqlQuery pragmaQuery(m_database);
    if (!pragmaQuery.exec(QStringLiteral("PRAGMA foreign_keys = ON"))) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot enable SQLite foreign keys: %1")
                                .arg(pragmaQuery.lastError().text());
        }
        m_database.close();
        return false;
    }
    if (!pragmaQuery.exec(QStringLiteral("PRAGMA busy_timeout = 5000"))) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot configure SQLite busy timeout: %1")
                                .arg(pragmaQuery.lastError().text());
        }
        m_database.close();
        return false;
    }
    if (m_databasePath != QStringLiteral(":memory:")
        && !pragmaQuery.exec(QStringLiteral("PRAGMA journal_mode = WAL"))) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot enable SQLite WAL mode: %1")
                                .arg(pragmaQuery.lastError().text());
        }
        m_database.close();
        return false;
    }
    pragmaQuery.finish();

    if (!migrate(errorMessage)) {
        m_database.close();
        return false;
    }

    return true;
}

bool SqliteDatabase::openForUi(QString *errorMessage)
{
    if (!open(errorMessage)) {
        return false;
    }

    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("PRAGMA busy_timeout = 100"))) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot configure the UI lock timeout: %1")
                                .arg(query.lastError().text());
        }
        m_database.close();
        return false;
    }
    return true;
}

bool SqliteDatabase::isOpen() const
{
    return m_database.isValid() && m_database.isOpen();
}

QSqlDatabase SqliteDatabase::connection() const
{
    return m_database;
}

QString SqliteDatabase::databasePath() const
{
    return m_databasePath;
}

bool SqliteDatabase::migrate(QString *errorMessage)
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS schema_migrations ("
            "version INTEGER PRIMARY KEY, "
            "applied_at_utc TEXT NOT NULL)"))) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot create migration table: %1")
                                .arg(query.lastError().text());
        }
        return false;
    }

    if (!query.exec(QStringLiteral(
            "SELECT COALESCE(MAX(version), 0) FROM schema_migrations"))
        || !query.next()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot read schema version: %1")
                                .arg(query.lastError().text());
        }
        return false;
    }

    const int currentVersion = query.value(0).toInt();
    query.finish();
    const QStringList initialSchema{
        QStringLiteral(
            "CREATE TABLE telemetry_samples ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "device_id TEXT NOT NULL, "
            "metric_key TEXT NOT NULL, "
            "value REAL NOT NULL, "
            "unit TEXT NOT NULL, "
            "timestamp_utc TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE INDEX idx_telemetry_device_metric_time "
            "ON telemetry_samples(device_id, metric_key, timestamp_utc DESC)"),
        QStringLiteral(
            "CREATE TABLE alarms ("
            "id TEXT PRIMARY KEY, "
            "device_id TEXT NOT NULL, "
            "metric_key TEXT NOT NULL, "
            "measured_value REAL NOT NULL, "
            "threshold REAL NOT NULL, "
            "severity INTEGER NOT NULL, "
            "state INTEGER NOT NULL, "
            "raised_at_utc TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE INDEX idx_alarms_device_metric_state_time "
            "ON alarms(device_id, metric_key, state, raised_at_utc DESC)"),
    };

    const QStringList retentionIndex{
        QStringLiteral("CREATE INDEX idx_telemetry_time ON telemetry_samples(timestamp_utc)"),
    };

    // Keep the original UUIDs so existing history remains linked after upgrade.
    // Seed only as part of this migration, even if the user later removes every device.
    const QStringList configuration{
        QStringLiteral(
            "CREATE TABLE devices ("
            "id TEXT NOT NULL PRIMARY KEY, "
            "name TEXT NOT NULL CHECK(length(trim(name)) > 0), "
            "type TEXT NOT NULL CHECK(length(trim(type)) > 0), "
            "description TEXT NOT NULL DEFAULT '', "
            "enabled INTEGER NOT NULL DEFAULT 1 CHECK(enabled IN (0,1)), "
            "transport_type INTEGER NOT NULL CHECK(transport_type IN (0,1)))"),
        QStringLiteral(
            "CREATE TABLE alarm_rules ("
            "id INTEGER PRIMARY KEY, "
            "device_id TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, "
            "metric_key TEXT NOT NULL CHECK(length(trim(metric_key)) > 0), "
            "threshold REAL NOT NULL CHECK(typeof(threshold) = 'real'), "
            "comparison INTEGER NOT NULL CHECK(comparison IN (0,1,2,3)), "
            "severity INTEGER NOT NULL CHECK(severity IN (0,1,2)), "
            "enabled INTEGER NOT NULL DEFAULT 1 CHECK(enabled IN (0,1)), "
            "UNIQUE(device_id, metric_key))"),
        QStringLiteral(
            "INSERT INTO devices(id,name,type,description,transport_type) VALUES "
            "('9ad485f6-d455-4e19-92df-828aacdac061','Compressor A-17','Compressor',"
            "'Compressed air supply',0),"
            "('6518a1b7-e095-4322-b0f4-f9f389744535','Pump B-04','Pump',"
            "'Cooling water circulation',0),"
            "('ae65db69-37ee-4bc3-9744-51f214517606','Motor C-12','Motor',"
            "'Conveyor drive',0)"),
        QStringLiteral(
            "INSERT INTO alarm_rules(device_id,metric_key,threshold,comparison,severity) "
            "SELECT id,'temperature',80.0,0,2 FROM devices"),
    };

    const QStringList mqtt{
        QStringLiteral("ALTER TABLE devices ADD COLUMN mqtt_host TEXT NOT NULL DEFAULT ''"),
        QStringLiteral("ALTER TABLE devices ADD COLUMN mqtt_port INTEGER NOT NULL DEFAULT 1883 "
                       "CHECK(mqtt_port BETWEEN 1 AND 65535)"),
        QStringLiteral("ALTER TABLE devices ADD COLUMN mqtt_username TEXT NOT NULL DEFAULT ''"),
    };
    const QStringList alarmHistory{
        QStringLiteral("ALTER TABLE alarms ADD COLUMN acknowledged_at_utc TEXT"),
        QStringLiteral("ALTER TABLE alarms ADD COLUMN resolved_at_utc TEXT"),
        QStringLiteral("ALTER TABLE alarm_rules ADD COLUMN hysteresis REAL NOT NULL DEFAULT 0 CHECK(hysteresis >= 0)"),
        QStringLiteral("ALTER TABLE alarm_rules ADD COLUMN delay_ms INTEGER NOT NULL DEFAULT 0 CHECK(delay_ms >= 0)"),
        QStringLiteral("CREATE INDEX idx_alarm_history ON alarms(raised_at_utc DESC, id DESC)"),
        QStringLiteral("CREATE INDEX idx_alarm_device_history ON alarms(device_id, raised_at_utc DESC, id DESC)"),
    };
    const QList<QStringList> migrations{initialSchema, retentionIndex, configuration, mqtt, alarmHistory};
    if (currentVersion >= migrations.size()) {
        return true;
    }

    if (!m_database.transaction()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot start schema migration: %1")
                                .arg(m_database.lastError().text());
        }
        return false;
    }

    for (int version = qMax(0, currentVersion) + 1; version <= migrations.size(); ++version) {
        for (const QString &statement : migrations.at(version - 1)) {
            if (!query.exec(statement)) {
                m_database.rollback();
                if (errorMessage != nullptr) {
                    *errorMessage = QStringLiteral("Cannot apply schema migration %1: %2")
                                        .arg(version).arg(query.lastError().text());
                }
                return false;
            }
        }

        query.prepare(QStringLiteral(
            "INSERT INTO schema_migrations(version, applied_at_utc) "
            "VALUES(:version, :applied_at_utc)"));
        query.bindValue(QStringLiteral(":version"), version);
        query.bindValue(
            QStringLiteral(":applied_at_utc"),
            QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        if (!query.exec()) {
            m_database.rollback();
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("Cannot record schema migration %1: %2")
                                    .arg(version).arg(query.lastError().text());
            }
            return false;
        }
    }

    if (!m_database.commit()) {
        m_database.rollback();
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Cannot commit schema migrations: %1")
                                .arg(m_database.lastError().text());
        }
        return false;
    }

    return true;
}

} // namespace equipment
