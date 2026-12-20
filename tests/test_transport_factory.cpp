#include "infrastructure/TransportFactory.h"

#include <QSignalSpy>
#include <QTest>

#ifdef EQUIPMENT_WITH_MQTT
#include <QTcpServer>
#include <QTcpSocket>
#endif

namespace equipment {

/** @brief Exercises transport selection and MQTT on loopback. */
class TestTransportFactory final : public QObject {
    Q_OBJECT

private slots:
    /** @brief Verifies source identity and unsupported transport handling. */
    void selectsTransport()
    {
        DeviceConfig config{.id = QUuid::createUuid()};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QVERIFY(!source->parent());
        QSignalSpy samples(source.get(), &IDeviceTransport::telemetryReceived);
        source->start();
        QTRY_VERIFY(!samples.isEmpty());
        QCOMPARE(samples.first().first().value<TelemetrySample>().deviceId, config.id);
        source->stop();

        config.transportType = static_cast<TransportType>(99);
        QVERIFY(!TransportFactory::create(config));
#ifndef EQUIPMENT_WITH_MQTT
        config.transportType = TransportType::MQTT;
        QVERIFY(!TransportFactory::create(config));
#endif
    }

#ifdef EQUIPMENT_WITH_MQTT
    /** @brief Provides successful and rejected subscriptions. */
    void mqttSubscription_data()
    {
        QTest::addColumn<bool>("accepted");
        QTest::newRow("accepted") << true;
        QTest::newRow("denied") << false;
    }

    /** @brief Tests MQTT packet exchange and sample normalization. */
    void mqttSubscription()
    {
        QFETCH(bool, accepted);
        QTcpServer broker;
        QVERIFY(broker.listen(QHostAddress::LocalHost));
        qputenv("EQUIPMENT_MQTT_HOST", "127.0.0.1");
        qputenv("EQUIPMENT_MQTT_PORT", QByteArray::number(broker.serverPort()));
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QSignalSpy states(source.get(), &IDeviceTransport::statusChanged);
        QSignalSpy samples(source.get(), &IDeviceTransport::telemetryReceived);
        source->start();
        source->start();
        QCOMPARE(states.size(), 1);
        QCOMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Connecting);

        // MQTT 3.1.1 fixture with short packets and one QoS 0 topic.
        QTRY_VERIFY(broker.hasPendingConnections());
        auto *peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        const int length = static_cast<quint8>(peer->peek(2)[1]);
        QTRY_COMPARE(peer->bytesAvailable(), 2 + length);
        QVERIFY(peer->readAll().startsWith(char(0x10)));
        peer->write(QByteArray::fromHex("20020000")); // CONNACK
        const auto topic = "equipment/" + config.id.toByteArray(QUuid::WithoutBraces) + "/temperature";
        const auto field = QByteArray(1, '\0') + char(topic.size()) + topic;
        QTRY_COMPARE(peer->bytesAvailable(), 5 + field.size());
        const auto request = peer->readAll();
        QCOMPARE(request.at(0), char(0x82));
        QCOMPARE(request.mid(4), field + char(0));
        QCOMPARE(states.size(), 1);
        peer->write(QByteArray::fromHex("9003") + request.mid(2, 2) + char(accepted ? 0 : 0x80));
        QTRY_COMPARE(states.last().first().value<DeviceStatus>(),
                     accepted ? DeviceStatus::Online : DeviceStatus::Error);
        if (accepted) {
            for (const QByteArray payload : {"invalid", "nan", "72.5"}) {
                peer->write(QByteArray(1, char(0x30)) + char(field.size() + payload.size())
                            + field + payload);
            }
            QTRY_COMPARE(samples.size(), 1);
            const auto sample = samples.first().first().value<TelemetrySample>();
            QCOMPARE(sample.deviceId, config.id);
            QCOMPARE(sample.value, 72.5);
            QCOMPARE(sample.metricKey, QStringLiteral("temperature"));
            QVERIFY(sample.timestamp.isValid());
        }
        source->stop();
        source->stop();
        QCOMPARE(states.size(), 3);
        QCOMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Offline);
    }
#endif
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestTransportFactory)
#include "test_transport_factory.moc"
