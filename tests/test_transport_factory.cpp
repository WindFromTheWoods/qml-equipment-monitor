#include "infrastructure/TransportFactory.h"
#include "infrastructure/SimulatedTransport.h"
#ifdef EQUIPMENT_WITH_MQTT
#include "infrastructure/MqttTransport.h"
#endif

#include <QSignalSpy>
#include <QTest>

namespace equipment {

/** @brief Verifies factory dispatch, independent ownership and optional MQTT support. */
class TestTransportFactory final : public QObject {
    Q_OBJECT

private slots:
    /** @brief New transports are stopped, independently owned and bound to their UUID. */
    void createsIndependentSimulators()
    {
        const DeviceConfig a{.id = QUuid::createUuid()};
        const DeviceConfig b{.id = QUuid::createUuid()};
        auto first = TransportFactory::create(a);
        auto second = TransportFactory::create(b);
        QVERIFY(qobject_cast<SimulatedTransport *>(first.get()));
        QVERIFY(qobject_cast<SimulatedTransport *>(second.get()));
        QVERIFY(!first->parent() && !second->parent());
        QSignalSpy dataA(first.get(), &IDeviceTransport::telemetryReceived);
        QSignalSpy dataB(second.get(), &IDeviceTransport::telemetryReceived);
        first->start();
        QTRY_VERIFY(!dataA.isEmpty());
        QCOMPARE(dataA.first().first().value<TelemetrySample>().deviceId, a.id);
        QVERIFY(dataB.isEmpty());
        first.reset();
        second->start();
        QTRY_VERIFY(!dataB.isEmpty());
        QCOMPARE(dataB.first().first().value<TelemetrySample>().deviceId, b.id);
        second->stop();
    }

    /** @brief MQTT never falls back to synthetic measurements. */
    void selectsMqttByBuild()
    {
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
#ifdef EQUIPMENT_WITH_MQTT
        QVERIFY(TransportFactory::mqttAvailable());
        QVERIFY(qobject_cast<MqttTransport *>(source.get()));
        QVERIFY(!source->parent());
#else
        QVERIFY(!TransportFactory::mqttAvailable());
        QVERIFY(!source);
#endif
    }

    /** @brief Unknown protocols cannot open a device session. */
    void rejectsUnknownTransport()
    {
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = static_cast<TransportType>(99)};
        QVERIFY(!TransportFactory::create(config));
    }
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestTransportFactory)
#include "test_transport_factory.moc"
