#pragma once

#include "application/IDeviceTransport.h"
#include "infrastructure/MqttMessages.h"

#include <QTimer>
#include <memory>

namespace equipment {

/** @brief MQTT 3.1.1 client for one registered device. */
class MqttTransport final : public IDeviceTransport {
    Q_OBJECT

public:
    /** @brief Binds both v1 topics to the supplied UUID. */
    explicit MqttTransport(QUuid deviceId);
    ~MqttTransport() override;
    void start() override;
    void stop() override;

private:
    struct Connection;
    void subscribe(); ///< Requests both subscriptions after CONNACK.
    void receive(const QByteArray &topic, const QByteArray &payload); ///< Routes validated messages.
    void setStatus(DeviceStatus status); ///< Publishes transitions only.
    void finish(DeviceStatus status); ///< Releases the client and cancels pending callbacks.

    MqttMessages m_messages; ///< Device identity and last accepted sequence.
    std::unique_ptr<Connection> m_client; ///< Owns the Paho callback context.
    quint64 m_generation{0}; ///< Identifies callbacks queued before a restart.
    int m_pending{0}; ///< Outstanding subscription acknowledgements.
    QTimer m_timeout; ///< Bounds setup time.
    DeviceStatus m_status{DeviceStatus::Offline}; ///< Last published state.
    DeviceStatus m_availability{DeviceStatus::Online}; ///< Retained status may precede the last SUBACK.
};

} // namespace equipment
