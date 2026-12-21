#include "infrastructure/MqttMessages.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cmath>

namespace equipment {

MqttMessages::MqttMessages(QUuid id)
    : telemetryTopic("equipment/v1/devices/" + id.toByteArray(QUuid::WithoutBraces) + "/telemetry")
    , statusTopic("equipment/v1/devices/" + id.toByteArray(QUuid::WithoutBraces) + "/status")
    , m_id(id)
{
}

QList<TelemetrySample> MqttMessages::telemetry(const QByteArray &payload)
{
    const auto frame = QJsonDocument::fromJson(payload).object();
    const auto sequence = frame.value("sequence").toInteger(-1);
    if (sequence <= m_sequence || m_id.isNull()
        || QUuid(frame.value("device_id").toString()) != m_id) {
        return {};
    }

    const auto time = frame.value("timestamp").toString();
    static const QRegularExpression iso(
        QStringLiteral(R"(\A\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d{1,3})?(?:Z|[+-]\d\d:\d\d)\z)"));
    const auto timestamp = QDateTime::fromString(time, Qt::ISODateWithMs);
    if (!iso.match(time).hasMatch() || !timestamp.isValid()) {
        return {};
    }

    const auto metrics = frame.value("metrics").toObject();
    QList<TelemetrySample> samples;
    for (const auto &key : {QStringLiteral("temperature"), QStringLiteral("humidity"),
                            QStringLiteral("voltage")}) {
        const auto metric = metrics.value(key);
        if (metric.isUndefined()) {
            continue;
        }
        const double value = metric.toDouble();
        if (!metric.isDouble() || !std::isfinite(value)
            || (key == "humidity" && (value < 0 || value > 100))
            || (key == "temperature" && value < -273.15)) {
            return {};
        }
        const auto unit = key == "temperature" ? QStringLiteral("\u00b0C")
                        : key == "humidity" ? QStringLiteral("%") : QStringLiteral("V");
        samples.append(TelemetrySample{m_id, key, value, unit, timestamp.toUTC()});
    }
    if (!samples.isEmpty()) {
        m_sequence = sequence;
    }
    return samples;
}

std::optional<DeviceStatus> MqttMessages::status(const QByteArray &payload) const
{
    const auto frame = QJsonDocument::fromJson(payload).object();
    if (QUuid(frame.value("device_id").toString()) != m_id) {
        return std::nullopt;
    }
    const auto state = frame.value("status").toString();
    if (state == "online") {
        return DeviceStatus::Online;
    }
    if (state == "offline") {
        return DeviceStatus::Disconnected;
    }
    return std::nullopt;
}

} // namespace equipment
