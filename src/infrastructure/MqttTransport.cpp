#include "infrastructure/MqttTransport.h"

#include <MQTTAsync.h>
#include <algorithm>
#include <utility>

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
        static_cast<Connection *>(context)->post([](auto &t) { t.retry(); });
    }

    /** @brief Copies bounded data before releasing the Paho buffers. */
    static int arrived(void *context, char *topic, int length, MQTTAsync_message *message)
    {
        if (message->payloadlen > 0 && message->payloadlen <= 65536 && length >= 0) {
            const QByteArray name(topic, length ? length : -1);
            const QByteArray data(static_cast<const char *>(message->payload), message->payloadlen);
            const bool retained = message->retained;
            static_cast<Connection *>(context)->post([name, data, retained](auto &t) {
                if (!retained || name == t.m_messages.statusTopic) {
                    t.receive(name, data);
                }
            });
        }
        MQTTAsync_freeMessage(&message);
        MQTTAsync_free(topic);
        return 1;
    }
};

MqttTransport::MqttTransport(QUuid deviceId, MqttSettings settings, QByteArray password)
    : m_settings(std::move(settings))
    , m_password(std::move(password))
    , m_messages(deviceId)
{
    for (auto *timer : {&m_setup, &m_watchdog, &m_retry}) {
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
    }
    const int timeout = qEnvironmentVariableIntValue("EQUIPMENT_TELEMETRY_TIMEOUT_MS");
    m_watchdog.setInterval(timeout > 0 ? timeout : 10000);
    connect(&m_setup, &QTimer::timeout, this, &MqttTransport::retry);
    connect(&m_watchdog, &QTimer::timeout, this, [this] { setStatus(DeviceStatus::Stale); });
    connect(&m_retry, &QTimer::timeout, this, [this] {
        setStatus(DeviceStatus::Reconnecting);
        connectBroker();
    });
}

MqttTransport::~MqttTransport()
{
    stop();
}

void MqttTransport::start()
{
    if (m_running) {
        return;
    }
    m_running = true;
    m_delayMs = 1000;
    setStatus(DeviceStatus::Connecting);
    connectBroker();
}

void MqttTransport::connectBroker()
{
    if (!m_running || m_client) {
        return;
    }
    const auto host = m_settings.host.isEmpty()
        ? qEnvironmentVariable("EQUIPMENT_MQTT_HOST", QStringLiteral("127.0.0.1")) : m_settings.host;
    const auto port = m_settings.host.isEmpty()
        ? qEnvironmentVariable("EQUIPMENT_MQTT_PORT", QStringLiteral("1883")).toUShort() : m_settings.port;
    if (host.trimmed().isEmpty() || !port) {
        setStatus(DeviceStatus::Error);
        return;
    }
    const auto endpoint = host.contains(':') && !host.startsWith('[') ? "[" + host + "]" : host;
    const auto uri = QStringLiteral("tcp://%1:%2").arg(endpoint).arg(port).toUtf8();
    const auto id = QUuid::createUuid().toByteArray(QUuid::Id128).left(23);
    m_client = std::make_unique<Connection>(this, ++m_generation);
    auto &client = *m_client;
    auto lost = [](void *ctx, char *) { Connection::failed(ctx, nullptr); };
    if (MQTTAsync_create(&client.handle, uri.constData(), id.constData(),
                         MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTASYNC_SUCCESS
        || MQTTAsync_setCallbacks(client.handle, &client, lost, Connection::arrived, nullptr)
               != MQTTASYNC_SUCCESS) {
        retry();
        return;
    }

    MQTTAsync_connectOptions options = MQTTAsync_connectOptions_initializer;
    const auto username = m_settings.username.toUtf8();
    options.username = username.isEmpty() ? nullptr : username.constData();
    options.password = m_password.isEmpty() ? nullptr : m_password.constData();
    options.MQTTVersion = MQTTVERSION_3_1_1;
    options.connectTimeout = 10;
    options.keepAliveInterval = 10;
    options.context = &client;
    options.onFailure = Connection::failed;
    options.onSuccess = [](void *ctx, MQTTAsync_successData *) {
        static_cast<Connection *>(ctx)->post([](auto &t) { t.subscribe(); });
    };
    if (MQTTAsync_connect(client.handle, &options) != MQTTASYNC_SUCCESS) {
        retry();
        return;
    }
    m_pending = 2;
    m_setup.start(10000);
}

void MqttTransport::subscribe()
{
    setBrokerStatus(BrokerStatus::Connected);
    if (!m_client) {
        return;
    }
    MQTTAsync_responseOptions options = MQTTAsync_responseOptions_initializer;
    options.context = m_client.get();
    options.onFailure = Connection::failed;
    options.onSuccess = [](void *ctx, MQTTAsync_successData *) {
        static_cast<Connection *>(ctx)->post([](auto &t) { t.subscribed(); });
    };
    for (const auto *topic : {&m_messages.telemetryTopic, &m_messages.statusTopic}) {
        if (MQTTAsync_subscribe(m_client->handle, topic->constData(), 1, &options)
            != MQTTASYNC_SUCCESS) {
            retry();
            return;
        }
    }
}

void MqttTransport::subscribed()
{
    if (--m_pending != 0) {
        return;
    }
    m_setup.stop();
    m_delayMs = 1000;
    if (!m_offline) {
        m_watchdog.start();
    }
    setStatus(DeviceStatus::Disconnected);
    if (m_running) {
        setBrokerStatus(BrokerStatus::Subscribed);
    }
}

void MqttTransport::receive(const QByteArray &topic, const QByteArray &payload)
{
    if (topic == m_messages.statusTopic) {
        const auto status = m_messages.status(payload);
        if (status == DeviceStatus::Disconnected) {
            m_offline = true;
            m_watchdog.stop();
            if (!m_pending) {
                setStatus(DeviceStatus::Disconnected);
            }
        } else if (status == DeviceStatus::Online && m_offline) {
            m_offline = false;
            if (!m_pending) {
                m_watchdog.start();
            }
        }
        return;
    }
    if (topic != m_messages.telemetryTopic || m_broker != BrokerStatus::Subscribed) {
        return;
    }
    const auto samples = m_messages.telemetry(payload);
    if (samples.isEmpty()) {
        return;
    }
    const auto generation = m_generation;
    m_offline = false;
    m_watchdog.start();
    setStatus(DeviceStatus::Online);
    for (const auto &sample : samples) {
        if (!m_running || generation != m_generation) {
            break;
        }
        emit telemetryReceived(sample);
    }
}

void MqttTransport::setBrokerStatus(BrokerStatus status)
{
    if (m_broker != status) {
        m_broker = status;
        emit brokerStatusChanged(status);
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
    m_running = false;
    m_retry.stop();
    closeBroker();
    setStatus(DeviceStatus::Disconnected);
}

void MqttTransport::closeBroker()
{
    m_setup.stop();
    m_watchdog.stop();
    m_offline = false;
    ++m_generation;
    m_client.reset();
    setBrokerStatus(BrokerStatus::Disconnected);
}

void MqttTransport::retry()
{
    const bool lostSession = m_broker == BrokerStatus::Subscribed;
    closeBroker();
    if (!m_running) {
        return;
    }
    m_retry.start(m_delayMs);
    m_delayMs = std::min(30000, 2 * m_delayMs);
    setStatus(lostSession ? DeviceStatus::Reconnecting : DeviceStatus::Error);
}

} // namespace equipment
