#pragma once

#include "application/IDeviceRepository.h"

namespace equipment {

class SqliteDatabase;

/** @brief Stores device settings keyed by UUID in SQLite. */
class SqliteDeviceRepository final : public IDeviceRepository {
public:
    /** @brief Uses the supplied database on its owning thread without taking ownership. */
    explicit SqliteDeviceRepository(SqliteDatabase *database);

    /** @brief Loads device configurations in insertion order. */
    [[nodiscard]] QList<DeviceConfig> devices(QString *error = nullptr) const override;
    /** @brief Updates settings in place to preserve the device order and its rules. */
    bool save(const DeviceConfig &config, QString *error = nullptr) override;
    /** @brief Deletes the catalog entry and its dependent rules in one statement. */
    bool remove(const QUuid &id, QString *error = nullptr) override;

private:
    SqliteDatabase *m_database; ///< Non-owning connection on the calling thread.
};

} // namespace equipment
