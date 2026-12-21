#include "infrastructure/TransportFactory.h"

#include <QSignalSpy>
#include <QTest>

#include <QElapsedTimer>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>

namespace equipment {

/** @brief Verifies MQTT wire behavior, loss of connectivity and session isolation. */
class TestMqttTransport final : public QObject {
    Q_OBJECT

    /** @brief Reference frame used for wire tests. */
    static QByteArray frame(const QUuid &id)
    {
        return "{\"device_id\":\"" + id.toByteArray(QUuid::WithoutBraces)
            + "\",\"timestamp\":\"2026-12-20T15:30:00+01:00\",\"sequence\":1245,"
              "\"metrics\":{\"temperature\":76.4,\"humidity\":34.2,\"voltage\":12.1,\"unused\":7}}";
    }

    /** @brief Accepts CONNECT and verifies both device-specific SUBSCRIBE packets. */
    static void handshake(QTcpServer &broker, QTcpSocket *&peer, QUuid id, bool accepted)
    {
        QTRY_VERIFY(broker.hasPendingConnections());
        peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        const int length = static_cast<quint8>(peer->peek(2)[1]);
        QTRY_COMPARE(peer->bytesAvailable(), 2 + length);
        QVERIFY(peer->readAll().startsWith(char(0x10)));
        peer->write(QByteArray::fromHex("20020000")); // CONNACK
        const auto root = "equipment/v1/devices/" + id.toByteArray(QUuid::WithoutBraces);
        const QByteArray telemetry = root + "/telemetry";
        const QByteArray status = root + "/status";
        for (const auto &topic : {telemetry, status}) {
            QTRY_VERIFY(peer->bytesAvailable() >= 7 + topic.size());
            const auto request = peer->read(7 + topic.size());
            QCOMPARE(request.at(0), char(0x82));
            QCOMPARE(request.mid(6), topic + char(1));
            const bool deny = !accepted && topic == status;
            peer->write(QByteArray::fromHex("9003") + request.mid(2, 2) + char(deny ? 0x80 : 1));
        }
    }

    /** @brief Sends one MQTT 3.1.1 PUBLISH packet to the client. */
    static void publish(QTcpSocket *peer, const QByteArray &topic, const QByteArray &payload,
                        bool retained = false)
    {
        const auto body = QByteArray(1, '\0') + char(topic.size()) + topic + payload;
        QByteArray packet(1, char(retained ? 0x31 : 0x30));
        auto remaining = body.size();
        do {
            packet.append(char((remaining % 128) | (remaining >= 128 ? 128 : 0)));
            remaining /= 128;
        } while (remaining);
        peer->write(packet + body);
    }

private slots:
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
        QSignalSpy sessions(source.get(), &IDeviceTransport::brokerStatusChanged);
        source->start();
        QTRY_VERIFY(!sessions.isEmpty() && sessions.last().first().value<BrokerStatus>() == BrokerStatus::Subscribed);
        QVERIFY(states.last().first().value<DeviceStatus>() != DeviceStatus::Online);
        QProcess publisher;
        publisher.start("docker", {"compose", "run", "--rm", "--no-deps", "-e",
                                   "DEVICE_ID=" + id.toString(QUuid::WithoutBraces), "publish"});
        QVERIFY(publisher.waitForFinished(30000));
        QVERIFY2(publisher.exitCode() == 0, publisher.readAllStandardError().constData());
        QTRY_COMPARE(samples.size(), 3);
        QCOMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Online);
        QCOMPARE(samples.first().first().value<TelemetrySample>().deviceId, id);
        QCOMPARE(samples.first().first().value<TelemetrySample>().value, 76.4);
        source->stop();
    }

    /** @brief Drives the real Qt receiver with each independent Python publisher mode. */
    void externalSimulator()
    {
        const auto python = qEnvironmentVariable("EQUIPMENT_TEST_PYTHON");
        if (python.isEmpty()) {
            QSKIP("Requires a running MQTT broker and a Python interpreter with paho-mqtt");
        }
        const auto script = QFINDTESTDATA("../tools/mqtt-simulator/simulator.py");
        QVERIFY(!script.isEmpty());
        qputenv("EQUIPMENT_TELEMETRY_TIMEOUT_MS", "500");
        const auto id = QUuid::createUuid();
        const DeviceConfig config{.id = id, .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QSignalSpy sessions(source.get(), &IDeviceTransport::brokerStatusChanged);
        QSignalSpy samples(source.get(), &IDeviceTransport::telemetryReceived);
        QSignalSpy states(source.get(), &IDeviceTransport::statusChanged);
        source->start();
        QTRY_VERIFY(!sessions.isEmpty() && sessions.last().first().value<BrokerStatus>() == BrokerStatus::Subscribed);
        for (const QString &scenario : QStringList{"normal", "overheat", "spikes", "disconnect",
                                                   "silent", "invalid", "high-rate"}) {
            const int count = scenario == "invalid" ? 9 : scenario == "high-rate" ? 100 : 30;
            const int frames = scenario == "invalid" ? 2 : count;
            QStringList args{script, "--device-id", id.toString(QUuid::WithoutBraces),
                             "--scenario", scenario == "silent" ? "disconnect" : scenario,
                             "--seed", "42", "--count", QString::number(count),
                             "--rate", "100", "--disconnect-after", "15", "--offline-seconds", "1"};
            if (scenario == "silent") {
                args << "--silent";
            }
            samples.clear();
            states.clear();
            QProcess publisher;
            publisher.start(python, args);
            QVERIFY(publisher.waitForStarted());
            QTRY_COMPARE_WITH_TIMEOUT(publisher.state(), QProcess::NotRunning, 20000);
            QVERIFY2(publisher.exitCode() == 0, publisher.readAllStandardError().constData());
            QTRY_COMPARE(samples.size(), frames * 3);
            QTRY_VERIFY(!states.isEmpty() && states.last().first().value<DeviceStatus>() == DeviceStatus::Disconnected);
            bool hot = false;
            for (int i = 0; i < samples.size(); i += 3) {
                const auto sample = samples.at(i).first().value<TelemetrySample>();
                QCOMPARE(sample.deviceId, id);
                QCOMPARE(sample.metricKey, QStringLiteral("temperature"));
                hot |= sample.value > 80;
            }
            QCOMPARE(hot, scenario == "overheat" || scenario == "spikes");
            if (scenario == "disconnect" || scenario == "silent") {
                const auto gap = scenario == "silent" ? DeviceStatus::Stale : DeviceStatus::Disconnected;
                QVERIFY(states.size() >= 4);
                QCOMPARE(states.at(1).first().value<DeviceStatus>(), gap);
                QCOMPARE(states.at(2).first().value<DeviceStatus>(), DeviceStatus::Online);
            }
        }
        source->stop();
    }

    /** @brief Uses the device endpoint and runtime-only credentials in MQTT CONNECT. */
    void perDeviceEndpoint()
    {
        QTcpServer broker;
        QVERIFY(broker.listen(QHostAddress::LocalHost));
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = TransportType::MQTT,
                                  .mqtt = {QStringLiteral("127.0.0.1"), broker.serverPort(),
                                           QStringLiteral("operator")}};
        const auto token = QUuid::createUuid().toByteArray(QUuid::Id128);
        auto source = TransportFactory::create(config, token);
        QVERIFY(source);
        source->start();
        QTRY_VERIFY(broker.hasPendingConnections());
        auto *peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        const auto length = static_cast<quint8>(peer->peek(2)[1]);
        QTRY_COMPARE(peer->bytesAvailable(), 2 + length);
        const auto packet = peer->readAll();
        QCOMPARE(packet.at(9) & 0xc0, 0xc0);
        QVERIFY(packet.endsWith(QByteArray("operator") + char(0) + char(token.size()) + token));
        source->stop();
    }

    /** @brief Stop during setup and destruction after subscription both release the socket. */
    void cancelsMqttSession()
    {
        QTcpServer broker;
        QVERIFY(broker.listen(QHostAddress::LocalHost));
        qputenv("EQUIPMENT_MQTT_HOST", "127.0.0.1");
        qputenv("EQUIPMENT_MQTT_PORT", QByteArray::number(broker.serverPort()));
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QSignalSpy sessions(source.get(), &IDeviceTransport::brokerStatusChanged);
        QSignalSpy states(source.get(), &IDeviceTransport::statusChanged);
        source->start();
        QTRY_VERIFY(broker.hasPendingConnections());
        auto *peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() > 0);
        source->stop();
        QTRY_COMPARE(peer->state(), QAbstractSocket::UnconnectedState);
        QCOMPARE(states.last().first().value<DeviceStatus>(), DeviceStatus::Disconnected);

        source->start();
        handshake(broker, peer, config.id, true);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY(!sessions.isEmpty() && sessions.last().first().value<BrokerStatus>() == BrokerStatus::Subscribed);
        source.reset();
        QTRY_COMPARE(peer->state(), QAbstractSocket::UnconnectedState);
        QCOMPARE(sessions.last().first().value<BrokerStatus>(), BrokerStatus::Disconnected);
        QVERIFY(peer->readAll().endsWith(QByteArray::fromHex("e000")));
    }

    /** @brief Equal sequences are per device. A dropped connection cannot stall its peer. */
    void isolatesConcurrentDevices()
    {
        QTcpServer broker;
        QVERIFY(broker.listen(QHostAddress::LocalHost));
        const MqttSettings endpoint{QStringLiteral("127.0.0.1"), broker.serverPort(), {}};
        const DeviceConfig a{.id = QUuid::createUuid(), .transportType = TransportType::MQTT, .mqtt = endpoint};
        const DeviceConfig b{.id = QUuid::createUuid(), .transportType = TransportType::MQTT, .mqtt = endpoint};
        auto first = TransportFactory::create(a);
        auto second = TransportFactory::create(b);
        QVERIFY(first && second);
        QSignalSpy sessionsA(first.get(), &IDeviceTransport::brokerStatusChanged);
        QSignalSpy sessionsB(second.get(), &IDeviceTransport::brokerStatusChanged);
        QSignalSpy dataA(first.get(), &IDeviceTransport::telemetryReceived);
        QSignalSpy dataB(second.get(), &IDeviceTransport::telemetryReceived);
        QSignalSpy statesA(first.get(), &IDeviceTransport::statusChanged);
        QSignalSpy statesB(second.get(), &IDeviceTransport::statusChanged);
        QTcpSocket *peerA = nullptr;
        QTcpSocket *peerB = nullptr;
        first->start();
        handshake(broker, peerA, a.id, true);
        QVERIFY(!QTest::currentTestFailed());
        second->start();
        handshake(broker, peerB, b.id, true);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE(sessionsA.size(), 2);
        QTRY_COMPARE(sessionsB.size(), 2);
        const auto topicA = "equipment/v1/devices/" + a.id.toByteArray(QUuid::WithoutBraces) + "/telemetry";
        const auto topicB = "equipment/v1/devices/" + b.id.toByteArray(QUuid::WithoutBraces) + "/telemetry";
        publish(peerA, topicB, frame(b.id));
        publish(peerB, topicB, frame(a.id));
        publish(peerA, topicA, frame(a.id));
        publish(peerB, topicB, frame(b.id).replace("76.4", "91.5"));
        QTRY_COMPARE(dataA.size(), 3);
        QTRY_COMPARE(dataB.size(), 3);
        QCOMPARE(dataA.first().first().value<TelemetrySample>().deviceId, a.id);
        QCOMPARE(dataB.first().first().value<TelemetrySample>().deviceId, b.id);
        QCOMPARE(dataB.first().first().value<TelemetrySample>().value, 91.5);
        peerA->abort();
        QTRY_COMPARE(statesA.last().first().value<DeviceStatus>(), DeviceStatus::Reconnecting);
        publish(peerB, topicB, frame(b.id));
        publish(peerB, topicB, frame(b.id).replace("1245", "1246"));
        QTRY_COMPARE(dataB.size(), 6);
        QCOMPARE(dataB.last().first().value<TelemetrySample>().deviceId, b.id);
        QCOMPARE(statesB.last().first().value<DeviceStatus>(), DeviceStatus::Online);
        QCOMPARE(sessionsB.size(), 2);
        QCOMPARE(dataA.size(), 3);
        first->stop();
        second->stop();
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
        qputenv("EQUIPMENT_TELEMETRY_TIMEOUT_MS", "500");
        const DeviceConfig config{.id = QUuid::createUuid(), .transportType = TransportType::MQTT};
        auto source = TransportFactory::create(config);
        QVERIFY(source);
        QSignalSpy states(source.get(), &IDeviceTransport::statusChanged);
        QSignalSpy sessions(source.get(), &IDeviceTransport::brokerStatusChanged);
        QSignalSpy samples(source.get(), &IDeviceTransport::telemetryReceived);
        const auto state = [&] { return states.last().first().value<DeviceStatus>(); };
        const auto session = [&] { return sessions.last().first().value<BrokerStatus>(); };
        source->start();
        source->start();
        QCOMPARE(states.size(), 1);
        QCOMPARE(state(), DeviceStatus::Connecting);
        QTcpSocket *peer = nullptr;
        handshake(broker, peer, config.id, accepted);
        QVERIFY(!QTest::currentTestFailed());
        if (!accepted) {
            QTRY_COMPARE(state(), DeviceStatus::Error);
            QCOMPARE(session(), BrokerStatus::Disconnected);
            source->stop();
            QCOMPARE(state(), DeviceStatus::Disconnected);
            QTest::qWait(1300);
            QVERIFY(!broker.hasPendingConnections());
            QCOMPARE(state(), DeviceStatus::Disconnected);
            return;
        }
        QTRY_VERIFY(!sessions.isEmpty() && session() == BrokerStatus::Subscribed);
        QCOMPARE(state(), DeviceStatus::Disconnected);
        const auto root = "equipment/v1/devices/" + config.id.toByteArray(QUuid::WithoutBraces);
        const auto telemetry = root + "/telemetry";
        const auto status = root + "/status";
        const auto offline = "{\"device_id\":\"" + config.id.toByteArray(QUuid::WithoutBraces)
            + "\",\"status\":\"offline\"}";
        const auto online = QByteArray(offline).replace("offline", "online");
        publish(peer, status, online, true);
        publish(peer, telemetry, frame(config.id), true);
        publish(peer, telemetry, "malformed");
        publish(peer, root + "/other", frame(config.id));
        publish(peer, telemetry, frame(QUuid::createUuid()));
        QTRY_COMPARE(state(), DeviceStatus::Stale);
        QCOMPARE(session(), BrokerStatus::Subscribed);
        QVERIFY(samples.isEmpty());
        publish(peer, telemetry, frame(config.id));
        QTRY_COMPARE(state(), DeviceStatus::Online);
        QCOMPARE(samples.size(), 3);
        QCOMPARE(samples.first().first().value<TelemetrySample>().deviceId, config.id);
        QCOMPARE(samples.first().first().value<TelemetrySample>().value, 76.4);
        publish(peer, telemetry, frame(config.id));
        publish(peer, status, online);
        QTRY_COMPARE(state(), DeviceStatus::Stale);
        QCOMPARE(samples.size(), 3);
        publish(peer, telemetry, frame(config.id).replace("1245", "1246"));
        QTRY_COMPARE(state(), DeviceStatus::Online);
        publish(peer, status, offline);
        QTRY_COMPARE(state(), DeviceStatus::Disconnected);
        QCOMPARE(session(), BrokerStatus::Subscribed);
        publish(peer, status, online);
        QTRY_COMPARE(state(), DeviceStatus::Stale);

        // A dropped broker session retries after 1 s. A failed handshake doubles that delay.
        QElapsedTimer elapsed;
        elapsed.start();
        peer->abort();
        QTRY_COMPARE(state(), DeviceStatus::Reconnecting);
        QCOMPARE(session(), BrokerStatus::Disconnected);
        QTRY_VERIFY(broker.hasPendingConnections());
        QVERIFY(elapsed.elapsed() >= 950);
        peer = broker.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() > 0);
        elapsed.restart();
        peer->abort();
        QTRY_COMPARE(state(), DeviceStatus::Error);
        QTRY_VERIFY(broker.hasPendingConnections());
        QVERIFY(elapsed.elapsed() >= 1950);
        handshake(broker, peer, config.id, true);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE(session(), BrokerStatus::Subscribed);
        QCOMPARE(state(), DeviceStatus::Disconnected);
        // Reconnecting must not reset the device's deduplication watermark.
        publish(peer, telemetry, frame(config.id).replace("1245", "1246"));
        publish(peer, telemetry, frame(config.id).replace("1245", "1247"));
        QTRY_COMPARE(state(), DeviceStatus::Online);
        QCOMPARE(samples.size(), 9);
        publish(peer, telemetry, frame(config.id).replace("1245", "1248"));
        QTRY_COMPARE(samples.size(), 12);
        peer->abort();
        QTRY_COMPARE(state(), DeviceStatus::Reconnecting);
        source->stop();
        source->stop();
        QTest::qWait(1300);
        QCOMPARE(state(), DeviceStatus::Disconnected);
        QVERIFY(!broker.hasPendingConnections());
    }
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestMqttTransport)
#include "test_mqtt_transport.moc"
