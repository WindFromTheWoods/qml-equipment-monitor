/**
 * @file DeviceState.h
 * @brief Defines transient connection state for one monitoring session.
 */

#pragma once

#include <QMetaType>
#include <QDateTime>

namespace equipment {

/**
 * @brief Describes the current connection state of a monitored device.
 */
enum class DeviceStatus {
    Disconnected, ///< No active device connection or no data yet.
    Connecting, ///< A connection attempt is in progress.
    Online, ///< Fresh telemetry is arriving.
    Stale, ///< No fresh telemetry within the configured interval.
    Reconnecting, ///< Restoring a lost connection.
    Error ///< Connection or subscription failed.
};

/** @brief Broker session state independent of physical device availability. */
enum class BrokerStatus {
    Disconnected, ///< No broker session.
    Connected, ///< Broker accepted the connection.
    Subscribed ///< Both device subscriptions were acknowledged.
};

/** @brief Tracks transient connection information independently of stored settings. */
struct DeviceState {
    /** @brief Latest connection state reported by the transport. */
    DeviceStatus status{DeviceStatus::Disconnected};
    BrokerStatus broker{BrokerStatus::Disconnected}; ///< MQTT session, if applicable.
    bool monitoringActive{false}; ///< User intent, including retries and silent devices.
    QDateTime lastSeen; ///< UTC receipt time, invalid until the first live sample.
};

} // namespace equipment

Q_DECLARE_METATYPE(equipment::DeviceStatus)
Q_DECLARE_METATYPE(equipment::BrokerStatus)
