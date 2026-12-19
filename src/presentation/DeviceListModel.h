/**
 * @file DeviceListModel.h
 * @brief Exposes monitored devices and the dashboard selection to QML.
 */

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPointer>

namespace equipment {

class TelemetryViewModel;

/** @brief Tracks dashboard selection and publishes per-device role changes to QML. */
class DeviceListModel final : public QAbstractListModel {
    Q_OBJECT

    /** @brief Selected row, or -1 when the list is empty. */
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    /** @brief View model supplying the selected dashboard's data and commands. */
    Q_PROPERTY(QObject *currentDevice READ currentDevice NOTIFY currentDeviceChanged)
    /** @brief Number of connected devices, including those with alarms. */
    Q_PROPERTY(int onlineCount READ onlineCount NOTIFY onlineCountChanged)

public:
    /** @brief Device metadata and live values exposed to list delegates. */
    enum Roles {
        IdRole = Qt::UserRole + 1, ///< Stable device UUID.
        NameRole, ///< Operator-facing name.
        TypeRole, ///< Equipment category.
        StatusRole, ///< Human-readable connection status.
        TemperatureRole, ///< Latest temperature in degrees Celsius.
        AlarmStateRole, ///< Normal, active or acknowledged alarm state.
        LastSeenRole, ///< UTC receipt time of the last live measurement.
        EnabledRole, ///< Whether configuration permits monitoring.

        // Existing dashboard bindings and additional metadata.
        DeviceNameRole, ///< Dashboard alias for NameRole.
        OnlineRole, ///< Whether the transport is online.
        AlarmActiveRole, ///< Whether an unresolved alarm exists.
        DeviceIdRole, ///< Dashboard alias for IdRole.
        DeviceTypeRole, ///< Dashboard alias for TypeRole.
        DescriptionRole, ///< Configured equipment description.
        TransportTypeRole, ///< Name of the configured transport.
        DeviceEnabledRole, ///< Dashboard alias for EnabledRole.
        StatusTextRole, ///< Dashboard alias for StatusRole.
    };
    Q_ENUM(Roles)
    /** @brief Compatibility alias for callers using the original role type. */
    using Role = Roles;

    /** @brief Observes the supplied view models and selects the first available device. */
    explicit DeviceListModel(QList<TelemetryViewModel *> devices = {}, QObject *parent = nullptr);

    /** @return The device count at the root and zero for any child index. */
    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    /** @return The requested device value, or an invalid variant for unknown roles or rows. */
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    /** @return The mapping from role identifiers to QML property names. */
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /** Inserts a non-owning reference to a same-thread view model with a unique device ID. */
    bool insertDevice(int row, TelemetryViewModel *device);
    /** Removing a row detaches its view model without stopping the monitoring service. */
    bool removeRows(int row, int count, const QModelIndex &parent = {}) override;

    /** @return The selected row or -1 for an empty list. */
    [[nodiscard]] int currentIndex() const noexcept;
    /** @return The selected view model or nullptr when no device is available. */
    [[nodiscard]] QObject *currentDevice() const noexcept;
    /** @return The number of listed devices with an online transport. */
    [[nodiscard]] int onlineCount() const noexcept;
    /** @brief Selects a valid row and ignores out-of-range requests. */
    void setCurrentIndex(int row);

signals:
    /** @brief Reports a change in row number, including shifts caused by list edits. */
    void currentIndexChanged();
    /** @brief Reports a change in selected device even if its row number stays the same. */
    void currentDeviceChanged();
    /** @brief Notifies the dashboard when the online total changes. */
    void onlineCountChanged();

private:
    /** @brief Groups a device reference with the subscriptions detached on removal. */
    struct Row {
        QPointer<TelemetryViewModel> device; ///< Guarded reference to the fleet-owned view model.
        QList<QMetaObject::Connection> connections; ///< Signal subscriptions for this row.
    };

    /** @brief Tracks role changes and device destruction through a persistent model index. */
    void observeDevice(int row);
    /** @brief Recounts online devices and emits a notification if the total changed. */
    void updateOnlineCount();

    QList<Row> m_rows; ///< Observed devices in display order.
    int m_currentIndex{-1}; ///< Selected row or -1 when empty.
    int m_onlineCount{0}; ///< Cached total for the dashboard header.
};

} // namespace equipment
