#include "app/DeviceFleet.h"

#include "infrastructure/SimulatedTransport.h"

#include <QDebug>

namespace equipment {

struct DeviceFleet::Session {
    SimulatedTransport transport;
    MonitoringService service;
    TelemetryViewModel viewModel;

    Session(const DeviceConfig &config, ITelemetryWriter *writer,
            ITelemetryRepository *history, IAlarmRepository *alarms)
        : transport(config.id)
        , service(&transport, writer, history, alarms, config,
                  AlarmRule{
                      .metricKey = QStringLiteral("temperature"),
                      .operation = ComparisonOperation::GreaterThan,
                      .threshold = 80.0,
                      .severity = AlarmSeverity::Critical,
                  })
        , viewModel(&service)
    {
    }
};

DeviceFleet::DeviceFleet(
    ITelemetryWriter *writer, ITelemetryRepository *history, IAlarmRepository *alarms)
{
    // These UUIDs are also the keys for persisted telemetry and alarms.
    const DeviceConfig catalog[] = {
        {QUuid(QStringLiteral("{9ad485f6-d455-4e19-92df-828aacdac061}")),
         QStringLiteral("Compressor A-17"), QStringLiteral("Compressor"),
         QStringLiteral("Compressed air supply")},
        {QUuid(QStringLiteral("{6518a1b7-e095-4322-b0f4-f9f389744535}")),
         QStringLiteral("Pump B-04"), QStringLiteral("Pump"),
         QStringLiteral("Cooling water circulation")},
        {QUuid(QStringLiteral("{ae65db69-37ee-4bc3-9744-51f214517606}")),
         QStringLiteral("Motor C-12"), QStringLiteral("Motor"),
         QStringLiteral("Conveyor drive")},
    };
    for (const auto &device : catalog) {
        if (device.transportType != TransportType::Simulator) {
            qWarning() << "Unsupported transport for" << device.name;
            continue;
        }
        m_sessions.push_back(std::make_unique<Session>(device, writer, history, alarms));
    }
}

DeviceFleet::~DeviceFleet() = default;

QList<TelemetryViewModel *> DeviceFleet::devices() const
{
    QList<TelemetryViewModel *> result;
    for (const auto &session : m_sessions) {
        result.append(&session->viewModel);
    }
    return result;
}

void DeviceFleet::restoreHistory()
{
    for (const auto &session : m_sessions) {
        if (!session->service.restoreHistory()) {
            qWarning().noquote() << session->viewModel.deviceName()
                                 << session->viewModel.persistenceErrorMessage();
        }
    }
}

void DeviceFleet::start()
{
    for (const auto &session : m_sessions) {
        session->service.start();
    }
}

} // namespace equipment
