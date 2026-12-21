#include "infrastructure/MqttTransport.h"

#include <MQTTAsync.h>

namespace equipment {

/** @brief Keeps Paho callbacks alive until destroy returns. Only Qt's thread mutates the transport. */
struct MqttTransport::Connection {
    MqttTransport *owner; ///< Owner outlives the handle.
    quint64 generation; ///< Immutable connection attempt number.
    MQTTAsync handle{}; ///< Paho asynchronous client.

    ~Connection()
    {
        if (handle) {
            MQTTAsync_destroy(&handle);
        }
    }

    /** @brief Ignore work queued by a previous connection after stop or restart. */
    template<typename Action>
    void post(Action action) const
    {
        QMetaObject::invokeMethod(owner, [target = owner, id = generation, action] {
            if (target->m_client && target->m_generation == id) {
                action(*target);
            }
        }, Qt::QueuedConnection);
    }

    /** @brief Common failure path for connection and subscription errors. */
    static void failed(void *context, MQTTAsync_failureData *)
    {
        static_cast<Connection *>(context)->post([](auto &t) { t.finish(DeviceStatus::Error); });
    }

    /** @brief Copies bounded data before releasing the Paho buffers. */
    static int arrived(void *context, char *topic, int length, MQTTAsync_message *message)
    {
        if (message->payloadlen > 0 && message->payloadlen <= 65536 && length >= 0) {
            const QByteArray name(topic, length ? length : -1);
            const QByteArray data(static_cast<const char *>(message->payload), message->payloadlen);
            static_cast<Connection *>(context)->post([name, data](auto &t) { t.receive(name, data); });
        }
        MQTTAsync_freeMessage(&message);
        MQTTAsync_free(topic);
        return 1;
    }
};

MqttTransport::MqttTransport(QUuid deviceId)
    : m_messages(deviceId)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { finish(DeviceStatus::Error); });
}

MqttTransport::~MqttTransport() = default;

void MqttTransport::start()
{
    if (m_client) {
        return;
    }
    const auto host = qEnvironmentVariable("EQUIPMENT_MQTT_HOST", QStringLiteral("127.0.0.1"));
    const auto port = qEnvironmentVariable("EQUIPMENT_MQTT_PORT", QStringLiteral("1883")).toUShort();
    if (host.trimmed().isEmpty() || !port) {
        finish(DeviceStatus::Error);
        return;
    }
    const auto uri = QStringLiteral("tcp://%1:%2").arg(host).arg(port).toUtf8();
    const auto id = QUuid::createUuid().toByteArray(QUuid::Id128).left(23);
    m_client = std::make_unique<Connection>(this, ++m_generation);
    auto &client = *m_client;
    auto lost = [](void *ctx, char *) { Connection::failed(ctx, nullptr); };
    if (MQTTAsync_create(&client.handle, uri.constData(), id.constData(),
                         MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTASYNC_SUCCESS
        || MQTTAsync_setCallbacks(client.handle, &client, lost, Connection::arrived, nullptr)
               != MQTTASYNC_SUCCESS) {
        finish(DeviceStatus::Error);
        return;
    }

    MQTTAsync_connectOptions options = MQTTAsync_connectOptions_initializer;
    options.MQTTVersion = MQTTVERSION_3_1_1;
    options.connectTimeout = 10;
    options.context = &client;
    options.onFailure = Connection::failed;
    options.onSuccess = [](void *ctx, MQTTAsync_successData *) {
        static_cast<Connection *>(ctx)->post([](auto &t) { t.subscribe(); });
    };
    if (MQTTAsync_connect(client.handle, &options) != MQTTASYNC_SUCCESS) {
        finish(DeviceStatus::Error);
        return;
    }
    m_pending = 2;
    m_timeout.start(10000);
    setStatus(DeviceStatus::Connecting);
}

void MqttTransport::subscribe()
{
    MQTTAsync_responseOptions options = MQTTAsync_responseOptions_initializer;
    options.context = m_client.get();
    options.onFailure = Connection::failed;
    options.onSuccess = [](void *ctx, MQTTAsync_successData *) {
        static_cast<Connection *>(ctx)->post([](auto &t) {
            if (--t.m_pending == 0) {
                t.m_timeout.stop();
                t.setStatus(t.m_availability);
            }
        });
    };
    for (const auto *topic : {&m_messages.telemetryTopic, &m_messages.statusTopic}) {
        if (MQTTAsync_subscribe(m_client->handle, topic->constData(), 1, &options)
            != MQTTASYNC_SUCCESS) {
            finish(DeviceStatus::Error);
            return;
        }
    }
}

void MqttTransport::receive(const QByteArray &topic, const QByteArray &payload)
{
    if (topic == m_messages.statusTopic) {
        if (const auto status = m_messages.status(payload)) {
            m_availability = *status;
            if (!m_pending) {
                setStatus(*status);
            }
        }
    } else if (topic == m_messages.telemetryTopic) {
        const auto samples = m_messages.telemetry(payload);
        for (const auto &sample : samples) {
            emit telemetryReceived(sample);
        }
    }
}

void MqttTransport::setStatus(DeviceStatus status)
{
    if (m_status != status) {
        m_status = status;
        emit statusChanged(status);
    }
}

void MqttTransport::stop()
{
    finish(DeviceStatus::Offline);
}

void MqttTransport::finish(DeviceStatus status)
{
    m_timeout.stop();
    m_availability = DeviceStatus::Online;
    m_client.reset();
    setStatus(status);
}

} // namespace equipment
