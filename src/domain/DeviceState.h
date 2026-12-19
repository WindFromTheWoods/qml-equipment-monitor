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
    Offline,   ///< The device is not connected.
    Connecting, ///< A connection attempt is in progress.
    Online,    ///< The device is connected and can provide telemetry.
    Error      ///< The transport encountered an unrecoverable error.
};

/** @brief Tracks transient connection information independently of stored settings. */
struct DeviceState {
    /** @brief Latest connection state reported by the transport. */
    DeviceStatus status{DeviceStatus::Offline};
    QDateTime lastSeen; ///< UTC receipt time, invalid until the first live sample.
};

} // namespace equipment

Q_DECLARE_METATYPE(equipment::DeviceStatus)
