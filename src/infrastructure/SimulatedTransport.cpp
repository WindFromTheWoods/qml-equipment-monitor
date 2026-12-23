/**
 * @file SimulatedTransport.cpp
 * @brief Implements the local simulated device transport.
 */

#include "infrastructure/SimulatedTransport.h"

#include "domain/TelemetrySample.h"
#include "domain/MetricCatalog.h"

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

    const auto time = QDateTime::currentDateTimeUtc();
    const auto publish = [&](const QString &key, double value) {
        for (const auto &metric : metricCatalog()) {
            if (metric.key == key) {
                emit telemetryReceived(TelemetrySample{m_deviceId, key, value, metric.unit, time});
                return;
            }
        }
    };
    publish("temperature", temperature);
    publish("humidity", 48 + 9 * wave + noise);
    publish("voltage", 230 + 2 * noise);
    publish("current", 5 + wave + 0.1 * noise);
    publish("rpm", std::round(1450 + 80 * wave + 5 * noise));
    publish("pressure", 6 + 0.5 * wave);
    publish("vibration", 2 + 0.2 * wave + 0.1 * noise);

    ++m_sampleIndex;
}

} // namespace equipment
