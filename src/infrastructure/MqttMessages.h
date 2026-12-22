#pragma once

#include "domain/DeviceState.h"
#include "domain/TelemetrySample.h"

#include <QList>
#include <optional>

namespace equipment {

/** @brief Validates v1 messages and tracks one device's accepted sequence. */
class MqttMessages {
public:
    /** @brief Builds exact topic names for a registered device. */
    explicit MqttMessages(QUuid id);

    /** @brief Returns all known samples or an empty list for an invalid or stale frame. */
    QList<TelemetrySample> telemetry(const QByteArray &payload);
    /** @brief Parses an availability event independently of telemetry sequencing. */
    std::optional<DeviceStatus> status(const QByteArray &payload) const;

    const QByteArray telemetryTopic; ///< Measurement channel.
    const QByteArray statusTopic; ///< Device availability channel.

private:
    const QUuid m_id; ///< Expected source identifier.
    qint64 m_sequence{-1}; ///< Last accepted sequence for this session.
};

} // namespace equipment
