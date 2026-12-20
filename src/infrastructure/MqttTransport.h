#pragma once

#include "application/IDeviceTransport.h"

#include <QTimer>

class QMqttClient;

namespace equipment {

/** Subscribes to one device's temperature topic on the configured broker. */
class MqttTransport final : public IDeviceTransport {
    Q_OBJECT

public:
    /** @brief Binds the MQTT topic to the given device UUID. */
    explicit MqttTransport(QUuid deviceId);
    /** @brief Connects to the configured MQTT broker. */
    void start() override;
    /** @brief Cancels the connection and releases the subscription. */
    void stop() override;

private:
    void subscribe(); ///< Requests temperature data after broker authentication.
    void finish(DeviceStatus status); ///< Tears down the current connection.

    const QUuid m_deviceId; ///< Source UUID attached to each sample.
    QMqttClient *m_client{nullptr}; ///< Qt-owned client for the current attempt.
    QMetaObject::Connection m_subscriptionState; ///< Subscription callback handle.
    QTimer m_timeout; ///< Bounds connection and subscription negotiation.
    DeviceStatus m_status{DeviceStatus::Offline}; ///< Last published connection state.
};

} // namespace equipment
