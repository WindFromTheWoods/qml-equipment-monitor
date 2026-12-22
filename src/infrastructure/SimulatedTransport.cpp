/**
 * @file SimulatedTransport.cpp
 * @brief Implements the local simulated device transport.
 */

#include "infrastructure/SimulatedTransport.h"

#include "domain/TelemetrySample.h"

#include <QDateTime>
#include <QRandomGenerator>

#include <cmath>
#include <numbers>

namespace equipment {

SimulatedTransport::SimulatedTransport(QUuid deviceId, QObject *parent)
    : IDeviceTransport(parent)
    , m_deviceId(deviceId)
    , m_phase(-QRandomGenerator::global()->generateDouble() * std::numbers::pi)
{
    m_timer.setInterval(500);
    m_timer.setTimerType(Qt::PreciseTimer);

    connect(&m_timer, &QTimer::timeout, this, &SimulatedTransport::produceSample);
}

void SimulatedTransport::start()
{
    if (m_timer.isActive()) {
        return;
    }

    m_timer.start();
    emit statusChanged(DeviceStatus::Online);
    if (m_timer.isActive()) {
        produceSample();
    }
}

void SimulatedTransport::stop()
{
    if (!m_timer.isActive()) {
        return;
    }

    m_timer.stop();
    emit statusChanged(DeviceStatus::Disconnected);
}

void SimulatedTransport::produceSample()
{
    const double wave = std::sin(static_cast<double>(m_sampleIndex) * 0.23 + m_phase);
    const double noise = (QRandomGenerator::global()->generateDouble() * 2.0) - 1.0;
    const double temperature = 72.0 + (13.0 * wave) + noise;

    emit telemetryReceived(TelemetrySample{
        .deviceId = m_deviceId,
        .metricKey = QStringLiteral("temperature"),
        .value = temperature,
        .unit = QStringLiteral("°C"),
        .timestamp = QDateTime::currentDateTimeUtc(),
    });

    ++m_sampleIndex;
}

} // namespace equipment
