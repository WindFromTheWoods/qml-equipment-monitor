#pragma once

#include <QString>
#include <QUuid>

namespace equipment {

/** @brief Identifies the telemetry source configured for a device. */
enum class TransportType {
    Simulator = 0,
    MQTT = 1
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
