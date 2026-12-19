#include "infrastructure/SqliteDeviceRepository.h"

#include "infrastructure/SqliteDatabase.h"

#include <QSqlError>
#include <QSqlQuery>

namespace equipment {
namespace {

bool validDevice(const DeviceConfig &config)
{
    return !config.id.isNull() && !config.name.trimmed().isEmpty()
        && !config.type.trimmed().isEmpty()
        && (config.transportType == TransportType::Simulator
            || config.transportType == TransportType::MQTT);
}

} // namespace

SqliteDeviceRepository::SqliteDeviceRepository(SqliteDatabase *database)
    : m_database(database)
{
    Q_ASSERT(m_database);
}

QList<DeviceConfig> SqliteDeviceRepository::devices(QString *error) const
{
    if (error) {
        error->clear();
    }
    QSqlQuery query(m_database->connection());
    if (!query.exec(QStringLiteral(
            "SELECT id,name,type,description,transport_type,enabled FROM devices ORDER BY rowid"))) {
        if (error) {
            *error = QStringLiteral("Cannot load devices: %1").arg(query.lastError().text());
        }
        return {};
    }

    QList<DeviceConfig> result;
    while (query.next()) {
        const auto id = query.value(0).toString();
        DeviceConfig config{
            .id = QUuid(id),
            .name = query.value(1).toString(),
            .type = query.value(2).toString(),
            .description = query.value(3).toString(),
            .transportType = static_cast<TransportType>(query.value(4).toInt()),
            .enabled = query.value(5).toBool(),
        };
        if (!validDevice(config) || config.id.toString(QUuid::WithoutBraces) != id) {
            if (error) {
                *error = QStringLiteral("Invalid device configuration: %1").arg(id);
            }
            return {};
        }
        result.append(config);
    }
    if (query.lastError().isValid()) {
        if (error) {
            *error = QStringLiteral("Cannot read devices: %1").arg(query.lastError().text());
        }
        return {};
    }
    return result;
}

bool SqliteDeviceRepository::save(const DeviceConfig &config, QString *error)
{
    if (error) {
        error->clear();
    }
    if (!validDevice(config)) {
        if (error) {
            *error = QStringLiteral("Invalid device configuration.");
        }
        return false;
    }

    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral(
        "INSERT INTO devices(id,name,type,description,transport_type,enabled) "
        "VALUES(:id,:name,:type,COALESCE(:description,''),:transport_type,:enabled) "
        "ON CONFLICT(id) DO UPDATE SET name=excluded.name, type=excluded.type, "
        "description=excluded.description, transport_type=excluded.transport_type, "
        "enabled=excluded.enabled"));
    query.bindValue(QStringLiteral(":id"), config.id.toString(QUuid::WithoutBraces));
    query.bindValue(QStringLiteral(":name"), config.name);
    query.bindValue(QStringLiteral(":type"), config.type);
    query.bindValue(QStringLiteral(":description"), config.description);
    query.bindValue(QStringLiteral(":transport_type"), static_cast<int>(config.transportType));
    query.bindValue(QStringLiteral(":enabled"), config.enabled);
    if (!query.exec()) {
        if (error) {
            *error = QStringLiteral("Cannot save device: %1").arg(query.lastError().text());
        }
        return false;
    }
    return true;
}

bool SqliteDeviceRepository::remove(const QUuid &id, QString *error)
{
    if (error) {
        error->clear();
    }
    if (id.isNull()) {
        if (error) {
            *error = QStringLiteral("Missing device ID.");
        }
        return false;
    }
    QSqlQuery query(m_database->connection());
    query.prepare(QStringLiteral("DELETE FROM devices WHERE id=:id"));
    query.bindValue(QStringLiteral(":id"), id.toString(QUuid::WithoutBraces));
    if (!query.exec()) {
        if (error) {
            *error = QStringLiteral("Cannot remove device: %1").arg(query.lastError().text());
        }
        return false;
    }
    return true;
}

} // namespace equipment
