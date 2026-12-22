#pragma once

#include <QString>
#include <QUuid>

namespace equipment {

/** @brief Identifies the telemetry source configured for a device. */
enum class TransportType {
    Simulator = 0,
    MQTT = 1
};

/** @brief Non-secret MQTT settings. Empty host uses the process defaults. */
struct MqttSettings {
    QString host; ///< Broker hostname without credentials or URI scheme.
    quint16 port{1883}; ///< Broker TCP port.
    QString username; ///< Optional broker login, never a password.
    /** @brief Compares the endpoint and login before reusing a session. */
    bool operator==(const MqttSettings &) const = default;
};

/** Persistent settings, independent of any monitoring session. */
struct DeviceConfig {
    /** @brief Stable key shared by the device, its measurements and its alarm rules. */
    QUuid id;
    /** @brief Operator-facing name displayed in the device selector. */
    QString name;
    /** @brief Equipment category, such as a pump or compressor. */
    QString type;
    /** @brief Optional description of the equipment and its purpose. */
    QString description;
    /** @brief Transport requested when creating a monitoring session. */
    TransportType transportType{TransportType::Simulator};
    /** @brief Allows monitoring to start without changing the saved configuration. */
    bool enabled{true};
    MqttSettings mqtt{}; ///< Per-device endpoint and login.

    /** @brief Stable protocol label shared by all device views. */
    [[nodiscard]] QString transportName() const
    {
        switch (transportType) {
        case TransportType::Simulator:
            return QStringLiteral("Simulator");
        case TransportType::MQTT:
            return QStringLiteral("MQTT");
        }
        return QStringLiteral("Unknown");
    }
};

} // namespace equipment
