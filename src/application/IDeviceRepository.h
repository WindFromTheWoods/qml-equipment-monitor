#pragma once

#include "domain/DeviceConfig.h"

#include <QList>

namespace equipment {

/** Stores only equipment settings, never connection state or live samples. */
class IDeviceRepository {
public:
    virtual ~IDeviceRepository() = default;

    [[nodiscard]] virtual QList<DeviceConfig> devices(QString *error = nullptr) const = 0;
    virtual bool save(const DeviceConfig &config, QString *error = nullptr) = 0;
    virtual bool remove(const QUuid &id, QString *error = nullptr) = 0;
};

} // namespace equipment
