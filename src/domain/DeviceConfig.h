#pragma once

#include <QString>
#include <QUuid>

namespace equipment {

enum class TransportType {
    Simulator,
    MQTT
};

/** Persistent settings, independent of any monitoring session. */
struct DeviceConfig {
    QUuid id;
    QString name;
    QString type;
    QString description;
    TransportType transportType{TransportType::Simulator};
    bool enabled{true};
};

} // namespace equipment
