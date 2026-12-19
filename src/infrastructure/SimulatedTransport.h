/**
 * @file SimulatedTransport.h
 * @brief Declares a deterministic-style telemetry source for local development.
 */

#pragma once

#include "application/IDeviceTransport.h"

#include <QTimer>
#include <QUuid>

namespace equipment {

/**
 * @brief Generates realistic temperature samples without external equipment.
 *
 * The adapter implements the same application port as future MQTT or
 * WebSocket transports, allowing the complete monitoring flow to be exercised
 * locally.
 */
class SimulatedTransport final : public IDeviceTransport {
    Q_OBJECT

public:
    /**
     * @brief Creates a stopped simulator for a virtual device.
     * @param deviceId UUID attached to each generated sample.
     * @param parent Optional Qt object owner.
     */
    explicit SimulatedTransport(QUuid deviceId, QObject *parent = nullptr);

    /** @brief Connects the simulated device and begins publishing samples. */
    void start() override;

    /** @brief Stops publishing samples and marks the device offline. */
    void stop() override;

private:
    /** @brief Generates and publishes the next temperature sample. */
    void produceSample();

    QTimer m_timer; ///< Controls the telemetry publication interval.
    /** @brief Stable source identifier attached to every generated sample. */
    const QUuid m_deviceId;
    const double m_phase; ///< Offset the cycles while starting below the default threshold.
    quint64 m_sampleIndex{0}; ///< Monotonic position in the generated waveform.
};

} // namespace equipment
