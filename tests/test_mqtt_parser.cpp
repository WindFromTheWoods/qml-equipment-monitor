#include "infrastructure/MqttMessages.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

namespace equipment {

/** @brief Exercises the MQTT v1 payload contract without a network or MQTT client. */
class TestMqttParser final : public QObject {
    Q_OBJECT

    const QUuid id{QUuid::createUuid()}; ///< Expected sender.

    /** @brief A deterministic v1 frame with a timezone offset and an unknown metric. */
    QJsonObject frame(qint64 sequence = 1245) const
    {
        return {{"device_id", id.toString(QUuid::WithoutBraces)},
                {"timestamp", "2026-12-20T15:30:00.123+01:00"},
                {"sequence", sequence},
                {"metrics", QJsonObject{{"temperature", 76.4}, {"humidity", 34.2},
                                        {"voltage", 12.1}, {"unused", 7}}}};
    }

    /** @brief Serializes a payload exactly as received on the wire. */
    static QByteArray encode(const QJsonObject &object)
    {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

private slots:
    /// Verifies the units and mapping of current, speed, pressure and vibration.
    void decodesIndustrialMetrics()
    {
        MqttMessages decoder(id);
        auto data = frame();
        data["metrics"] = QJsonObject{{"pressure", 6.25}, {"current", 2.5},
                                      {"rpm", 1500}, {"vibration", 1.4}};
        const auto samples = decoder.telemetry(encode(data));
        QCOMPARE(samples.size(), 4);
        QCOMPARE(samples[0].unit, "A");
        QCOMPARE(samples[1].unit, "rpm");
        QCOMPARE(samples[2].unit, "bar");
        QCOMPARE(samples[3].unit, "mm/s");
        QCOMPARE(samples[2].value, 6.25);
    }

    /** @brief Verifies field mapping, units and UTC normalization of each measurement. */
    void decodesMeasurements()
    {
        MqttMessages decoder(id);
        const auto samples = decoder.telemetry(encode(frame()));
        QCOMPARE(samples.size(), 3);
        for (const auto &sample : samples) {
            QCOMPARE(sample.deviceId, id);
            QCOMPARE(sample.timestamp.toString(Qt::ISODateWithMs), QStringLiteral("2026-12-20T14:30:00.123Z"));
        }
        QCOMPARE(samples[0].metricKey, QStringLiteral("temperature"));
        QCOMPARE(samples[0].value, 76.4);
        QCOMPARE(samples[0].unit, QStringLiteral("\u00b0C"));
        QCOMPARE(samples[1].metricKey, QStringLiteral("humidity"));
        QCOMPARE(samples[1].value, 34.2);
        QCOMPARE(samples[1].unit, QStringLiteral("%"));
        QCOMPARE(samples[2].metricKey, QStringLiteral("voltage"));
        QCOMPARE(samples[2].value, 12.1);
        QCOMPARE(samples[2].unit, QStringLiteral("V"));
    }

    /** @brief Supplies malformed envelopes and invalid known metrics. */
    void rejectsFrame_data()
    {
        QTest::addColumn<QByteArray>("invalid");
        QTest::newRow("invalid JSON") << QByteArray("{");
        QTest::newRow("array") << QByteArray("[]");
        for (const auto *key : {"device_id", "timestamp", "sequence", "metrics"}) {
            auto object = frame();
            object.remove(key);
            QTest::newRow(key) << encode(object);
        }
        const auto invalid = [this](const char *name, const char *key, QJsonValue value) {
            auto object = frame();
            object.insert(key, value);
            QTest::newRow(name) << encode(object);
        };
        invalid("foreign device", "device_id", QUuid::createUuid().toString());
        invalid("invalid UUID", "device_id", "not-a-uuid");
        invalid("missing timezone", "timestamp", "2026-12-20T14:30:00");
        invalid("bad date", "timestamp", "2026-02-30T14:30:00Z");
        invalid("fractional sequence", "sequence", 1.5);
        invalid("negative sequence", "sequence", -1);
        invalid("string sequence", "sequence", "1245");
        invalid("no recognized measurements", "metrics", QJsonObject{{"unknown", 1}});
        invalid("wrong metrics type", "metrics", false);
        invalid("temperature type", "metrics", QJsonObject{{"temperature", "76"}});
        invalid("absolute zero", "metrics", QJsonObject{{"temperature", -273.16}});
        invalid("negative humidity", "metrics", QJsonObject{{"humidity", -1}});
        invalid("excess humidity", "metrics", QJsonObject{{"humidity", 101}});
        invalid("partially invalid", "metrics", QJsonObject{{"temperature", 76}, {"voltage", QJsonValue::Null}});
    }

    /** @brief A bad frame emits nothing and cannot consume the next valid sequence. */
    void rejectsFrame()
    {
        QFETCH(QByteArray, invalid);
        MqttMessages decoder(id);
        QVERIFY(decoder.telemetry(invalid).isEmpty());
        QCOMPARE(decoder.telemetry(encode(frame())).size(), 3);
    }

    /** @brief Handles duplicate, out-of-order and large counters without losing precision. */
    void filtersReplays()
    {
        MqttMessages decoder(id);
        QCOMPARE(decoder.telemetry(encode(frame(0))).size(), 3);
        constexpr qint64 sequence = 1'797'872'717'674'930;
        QCOMPARE(decoder.telemetry(encode(frame(sequence))).size(), 3);
        QVERIFY(decoder.telemetry(encode(frame(sequence))).isEmpty());
        QVERIFY(decoder.telemetry(encode(frame(sequence - 1))).isEmpty());
        auto next = frame(sequence + 1);
        next["metrics"] = QJsonObject{{"humidity", 100}};
        next["timestamp"] = "2026-12-20T14:30:00Z";
        QCOMPARE(decoder.telemetry(encode(next)).size(), 1);
    }

    /** @brief Availability reports require a matching device and a known state. */
    void validatesStatus()
    {
        MqttMessages decoder(id);
        QJsonObject report{{"device_id", id.toString(QUuid::WithoutBraces)}, {"status", "online"}};
        QVERIFY(decoder.status(encode(report)) == DeviceStatus::Online);
        report["status"] = "offline";
        QVERIFY(decoder.status(encode(report)) == DeviceStatus::Disconnected);
        report["status"] = "unexpected";
        QVERIFY(!decoder.status(encode(report)));
        report["status"] = "online";
        report["device_id"] = QUuid::createUuid().toString();
        QVERIFY(!decoder.status(encode(report)));
        QVERIFY(!decoder.status("{\"status\":\"online\"}"));
    }
};

} // namespace equipment

QTEST_GUILESS_MAIN(equipment::TestMqttParser)
#include "test_mqtt_parser.moc"
