#pragma once

#include "application/IDeviceRepository.h"

namespace equipment {

class SqliteDatabase;

class SqliteDeviceRepository final : public IDeviceRepository {
public:
    explicit SqliteDeviceRepository(SqliteDatabase *database);

    [[nodiscard]] QList<DeviceConfig> devices(QString *error = nullptr) const override;
    bool save(const DeviceConfig &config, QString *error = nullptr) override;
    bool remove(const QUuid &id, QString *error = nullptr) override;

private:
    SqliteDatabase *m_database; ///< Non-owning connection on the calling thread.
};

} // namespace equipment
