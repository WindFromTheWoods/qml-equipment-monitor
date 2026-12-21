#include "infrastructure/TransportFactory.h"

#include "infrastructure/MqttMessages.h"

#include <QSignalSpy>
#include <QTest>

#ifdef EQUIPMENT_WITH_MQTT
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#endif

namespace equipment {

/** @brief Exercises transport selection and MQTT on loopback. */
class TestTransportFactory final : public QObject {
    Q_OBJECT

    /** @brief Reference frame used by parser and wire tests. */
    static QByteArray frame(const QUuid &id)
    {
        return "{\"device_id\":\"" + id.toByteArray(QUuid::WithoutBraces)
            + "\",\"timestamp\":\"2026-12-20T15:30:00+01:00\",\"sequence\":1245,"
              "\"metrics\":{\"temperature\":76.4,\"humidity\":34.2,\"voltage\":12.1,\"unused\":7}}";
    }

private slots:
    /** @brief Rejects invalid frames atomically without consuming their sequence. */
    void validatesMessages()
    {
        const auto id = QUuid::createUuid();
        MqttMessages decoder(id);
        QVERIFY(decoder.telemetry("bad JSON").isEmpty());
        QVERIFY(decoder.telemetry(frame(QUuid::createUuid())).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("+01:00", "")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("12-20", "02-30")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("34.2", "101")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("12.1", "null")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("76.4", "\"76\"")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("1245", "1.5")).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("1245", "-1")).isEmpty());
        const auto samples = decoder.telemetry(frame(id));
        QCOMPARE(samples.size(), 3);
        QCOMPARE(samples[0].timestamp.toString(Qt::ISODate), QStringLiteral("2026-12-20T14:30:00Z"));
        QCOMPARE(samples[1].metricKey, QStringLiteral("humidity"));
        QCOMPARE(samples[1].value, 34.2);
        QCOMPARE(samples[1].unit, QStringLiteral("%"));
        QCOMPARE(samples[2].metricKey, QStringLiteral("voltage"));
        QCOMPARE(samples[2].value, 12.1);
        QCOMPARE(samples[2].unit, QStringLiteral("V"));
        QVERIFY(decoder.telemetry(frame(id)).isEmpty());
        QVERIFY(decoder.telemetry(frame(id).replace("1245", "1244")).isEmpty());
        QCOMPARE(decoder.telemetry(frame(id).replace("1245", "1246")).size(), 3);
        QVERIFY(!decoder.status("{\"status\":\"online\"}"));
    }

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
    /** @brief End-to-end test with the Compose broker and one-shot publisher. */
    void mosquitto()
    {
        if (!qEnvironmentVariableIsSet("EQUIPMENT_TEST_MOSQUITTO")) {
            QSKIP("Requires the Compose broker started in the project directory");
        }
        const auto id = QUuid::createUuid();
        const DeviceConfig config{.id = id, .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QSignalSpy states(source.get(), &IDeviceTransport::statusChanged);
        QSignalSpy samples(source.get(), &IDeviceTransport::telemetryReceived);
        source->start();
        QTRY_COMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Online);
        QProcess publisher;
        publisher.start("docker", {"compose", "run", "--rm", "--no-deps", "-e",
                                   "DEVICE_ID=" + id.toString(QUuid::WithoutBraces), "publish"});
        QVERIFY(publisher.waitForFinished(30000));
        QVERIFY2(publisher.exitCode() == 0, publisher.readAllStandardError().constData());
        QTRY_COMPARE(samples.size(), 3);
        QCOMPARE(samples.first().first().value<TelemetrySample>().deviceId, id);
        QCOMPARE(samples.first().first().value<TelemetrySample>().value, 76.4);
        source->stop();
    }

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

        QTRY_VERIFY(broker.hasPendingConnections());
        auto *peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        const int length = static_cast<quint8>(peer->peek(2)[1]);
        QTRY_COMPARE(peer->bytesAvailable(), 2 + length);
        QVERIFY(peer->readAll().startsWith(char(0x10)));
        peer->write(QByteArray::fromHex("20020000")); // CONNACK
        const auto root = "equipment/v1/devices/" + config.id.toByteArray(QUuid::WithoutBraces);
        const QByteArray telemetry = root + "/telemetry";
        const QByteArray status = root + "/status";
        for (const auto &topic : {telemetry, status}) {
            QTRY_VERIFY(peer->bytesAvailable() >= 7 + topic.size());
            const auto request = peer->read(7 + topic.size());
            QCOMPARE(request.at(0), char(0x82));
            QCOMPARE(request.mid(6), topic + char(1));
            QCOMPARE(states.size(), 1);
            const bool deny = !accepted && topic == status;
            peer->write(QByteArray::fromHex("9003") + request.mid(2, 2) + char(deny ? 0x80 : 1));
        }
        QTRY_COMPARE(states.last().first().value<DeviceStatus>(),
                     accepted ? DeviceStatus::Online : DeviceStatus::Error);
        if (accepted) {
            const auto publish = [peer](const QByteArray &topic, const QByteArray &payload) {
                const auto body = QByteArray(1, '\0') + char(topic.size()) + topic + payload;
                QByteArray packet(1, char(0x30));
                auto remaining = body.size();
                do {
                    packet.append(char((remaining % 128) | (remaining >= 128 ? 128 : 0)));
                    remaining /= 128;
                } while (remaining);
                peer->write(packet + body);
            };
            publish(telemetry, "malformed");
            publish(root + "/other", frame(config.id));
            publish(telemetry, frame(QUuid::createUuid()));
            publish(telemetry, frame(config.id));
            publish(telemetry, frame(config.id));
            const auto offline = "{\"device_id\":\"" + config.id.toByteArray(QUuid::WithoutBraces)
                + "\",\"status\":\"offline\"}";
            publish(status, offline);
            QTRY_COMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Offline);
            QCOMPARE(samples.size(), 3);
            const auto sample = samples.first().first().value<TelemetrySample>();
            QCOMPARE(sample.deviceId, config.id);
            QCOMPARE(sample.value, 76.4);
            QCOMPARE(sample.metricKey, QStringLiteral("temperature"));
            publish(status, QByteArray(offline).replace("offline", "online"));
            QTRY_COMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Online);
        }
        source->stop();
        source->stop();
        QCOMPARE(states.size(), accepted ? 5 : 3);
        QCOMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Offline);
    }
#endif
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestTransportFactory)
#include "test_transport_factory.moc"
