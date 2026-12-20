#include "infrastructure/TransportFactory.h"

#include "infrastructure/SimulatedTransport.h"
#ifdef EQUIPMENT_WITH_MQTT
#include "infrastructure/MqttTransport.h"
#endif

namespace equipment {

std::unique_ptr<IDeviceTransport> TransportFactory::create(const DeviceConfig &config)
{
    switch (config.transportType) {
    case TransportType::Simulator:
        return std::make_unique<SimulatedTransport>(config.id);
    case TransportType::MQTT:
#ifdef EQUIPMENT_WITH_MQTT
        return std::make_unique<MqttTransport>(config.id);
#else
        return nullptr;
#endif
    }
    return nullptr;
}

} // namespace equipment
