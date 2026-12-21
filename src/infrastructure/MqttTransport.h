#pragma once

#include "application/IDeviceTransport.h"
#include "domain/DeviceConfig.h"
#include "infrastructure/MqttMessages.h"

#include <QTimer>
#include <memory>

namespace equipment {

/** @brief MQTT 3.1.1 client for one registered device. */
class MqttTransport final : public IDeviceTransport {
    Q_OBJECT

public:
    /** @brief Binds both v1 topics to the supplied UUID. */
    explicit MqttTransport(QUuid deviceId, MqttSettings settings, QByteArray password);
    ~MqttTransport() override;
    /** @brief Starts monitoring, including automatic retries. */
    void start() override;
    /** @brief Cancels all timers and closes the broker session. */
    void stop() override;

private:
    struct Connection;
    void connectBroker(); ///< Opens a fresh session for the current attempt.
    void retry(); ///< Drops the failed client and schedules a bounded exponential delay.
    void closeBroker(); ///< Cancels timers and invalidates queued callbacks.
    void setBrokerStatus(BrokerStatus status); ///< Publishes broker transitions only.
    void subscribe(); ///< Requests both subscriptions after CONNACK.
    void receive(const QByteArray &topic, const QByteArray &payload); ///< Routes validated messages.
    void setStatus(DeviceStatus status); ///< Publishes transitions only.
    void subscribed(); ///< Arms the first-sample deadline after both subscriptions.

    const MqttSettings m_settings; ///< Per-device broker settings.
    const QByteArray m_password; ///< Session-only credential for reconnects.
    MqttMessages m_messages; ///< Device identity and last accepted sequence.
    std::unique_ptr<Connection> m_client; ///< Owns the Paho callback context.
    quint64 m_generation{0}; ///< Identifies callbacks queued before a restart.
    int m_pending{0}; ///< Outstanding subscription acknowledgements.
    QTimer m_setup; ///< Connection and subscription deadline.
    QTimer m_watchdog; ///< Time since subscription or last valid measurement.
    QTimer m_retry; ///< Next connection attempt.
    int m_delayMs{1000}; ///< Backoff for the next failure.
    bool m_running{false}; ///< Stop takes precedence over queued work.
    bool m_offline{false}; ///< Explicit device offline notice.
    DeviceStatus m_status{DeviceStatus::Disconnected}; ///< Last published device state.
    BrokerStatus m_broker{BrokerStatus::Disconnected}; ///< Independent broker state.
};

} // namespace equipment
