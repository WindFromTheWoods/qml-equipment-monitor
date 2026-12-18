#pragma once

#include "domain/DeviceConfig.h"
#include "domain/DeviceState.h"

namespace equipment {

struct Device {
    DeviceConfig config;
    DeviceState state;
};

} // namespace equipment
