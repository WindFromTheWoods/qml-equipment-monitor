#include "infrastructure/TransportFactory.h"

#include "infrastructure/SimulatedTransport.h"
#ifdef EQUIPMENT_WITH_MQTT
#include "infrastructure/MqttTransport.h"
#endif

namespace equipment {

bool TransportFactory::mqttAvailable()
{
#ifdef EQUIPMENT_WITH_MQTT
    return true;
#else
    return false;
#endif
}

std::unique_ptr<IDeviceTransport> TransportFactory::create(
    const DeviceConfig &config, const QByteArray &password)
{
    switch (config.transportType) {
    case TransportType::Simulator:
        return std::make_unique<SimulatedTransport>(config.id);
    case TransportType::MQTT:
#ifdef EQUIPMENT_WITH_MQTT
        return std::make_unique<MqttTransport>(config.id, config.mqtt, password);
#else
        Q_UNUSED(password)
        return nullptr;
#endif
    }
    return nullptr;
}

} // namespace equipment
