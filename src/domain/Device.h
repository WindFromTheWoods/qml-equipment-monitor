#pragma once

#include "domain/DeviceConfig.h"
#include "domain/DeviceState.h"

namespace equipment {

/** @brief Combines persistent equipment settings with the state of the current session. */
struct Device {
    /** @brief Identity and settings loaded from the device catalog. */
    DeviceConfig config;
    /** @brief Live connection and receipt information for this session. */
    DeviceState state;
};

} // namespace equipment
