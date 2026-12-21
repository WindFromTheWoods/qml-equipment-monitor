#pragma once

#include "application/IDeviceTransport.h"
#include "domain/DeviceConfig.h"

#include <memory>

namespace equipment {

/** @brief Selects a transport from the device catalog entry. */
struct TransportFactory {
    /** Returns a stopped, independently owned transport or nullptr for unsupported protocols. */
    [[nodiscard]] static std::unique_ptr<IDeviceTransport> create(
        const DeviceConfig &config, const QByteArray &password = {});
    /** @brief Whether this build includes the MQTT client. */
    static bool mqttAvailable();
};

} // namespace equipment
