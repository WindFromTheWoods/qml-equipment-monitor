#pragma once

#include "domain/DeviceConfig.h"

#include <QList>

namespace equipment {

/** Stores only equipment settings, never connection state or live samples. */
class IDeviceRepository {
public:
    virtual ~IDeviceRepository() = default;

    /** @brief Returns the ordered catalog. An empty result with an error indicates a read failure. */
    [[nodiscard]] virtual QList<DeviceConfig> devices(QString *error = nullptr) const = 0;
    /** @brief Inserts or updates the configuration identified by its UUID. */
    virtual bool save(const DeviceConfig &config, QString *error = nullptr) = 0;
    /** @brief Deletes the device and its rules while preserving telemetry and alarm history. */
    virtual bool remove(const QUuid &id, QString *error = nullptr) = 0;
};

} // namespace equipment
