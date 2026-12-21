#pragma once

#include "app/DeviceFleet.h"

#include <QVariantMap>

namespace equipment {

class DeviceListModel;

/** @brief Application commands shared by the device editor and connection tester. */
class DeviceManager final : public QObject {
    Q_OBJECT
    /** @brief Whether new MQTT connections can be created. */
    Q_PROPERTY(bool mqttAvailable READ mqttAvailable CONSTANT)

public:
    /** @brief Binds the editor to the live fleet and dashboard selection. */
    DeviceManager(DeviceFleet &fleet, DeviceListModel &model);
    /** @brief Reports MQTT support in the current build. */
    bool mqttAvailable() const;
    /** @brief Returns a password-free draft, generating a UUID for new devices. */
    Q_INVOKABLE QVariantMap draft(const QString &id) const;
    /** @brief Saves a draft or returns a validation or storage error. */
    Q_INVOKABLE QString save(const QString &originalId, const QVariantMap &fields,
                             const QString &password);
    /** @brief Removes one confirmed device, keeping its measurements and alarms. */
    Q_INVOKABLE QString remove(const QString &id);
    /** @brief Runs a transient connection test without registering the device. */
    Q_INVOKABLE void testConnection(const QVariantMap &fields, const QString &password);
    /** @brief Stops an outstanding test and discards its pending result. */
    Q_INVOKABLE void cancelTest();

signals:
    /** @brief Reports subscription readiness separately from device availability. */
    void testFinished(bool success, const QString &message);

private:
    DeviceFleet &m_fleet; ///< Live sessions.
    DeviceListModel &m_model; ///< Dashboard list.
    std::unique_ptr<IDeviceTransport> m_probe; ///< Isolated from history and alarms.
};

} // namespace equipment
