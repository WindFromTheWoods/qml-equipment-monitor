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

class DeviceListModel final : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QObject *currentDevice READ currentDevice NOTIFY currentDeviceChanged)
    Q_PROPERTY(int onlineCount READ onlineCount NOTIFY onlineCountChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        TypeRole,
        StatusRole,
        TemperatureRole,
        AlarmStateRole,
        LastSeenRole,
        EnabledRole,

        // Existing dashboard bindings and additional metadata.
        DeviceNameRole,
        OnlineRole,
        AlarmActiveRole,
        DeviceIdRole,
        DeviceTypeRole,
        DescriptionRole,
        TransportTypeRole,
        DeviceEnabledRole,
        StatusTextRole,
    };
    Q_ENUM(Roles)
    using Role = Roles;

    explicit DeviceListModel(QList<TelemetryViewModel *> devices = {}, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /** Inserts a non-owning reference to a same-thread view model with a unique device ID. */
    bool insertDevice(int row, TelemetryViewModel *device);
    /** Removing a row detaches its view model without stopping the monitoring service. */
    bool removeRows(int row, int count, const QModelIndex &parent = {}) override;

    [[nodiscard]] int currentIndex() const noexcept;
    [[nodiscard]] QObject *currentDevice() const noexcept;
    [[nodiscard]] int onlineCount() const noexcept;
    void setCurrentIndex(int row);

signals:
    void currentIndexChanged();
    void currentDeviceChanged();
    void onlineCountChanged();

private:
    struct Row {
        QPointer<TelemetryViewModel> device;
        QList<QMetaObject::Connection> connections;
    };

    void observeDevice(int row);
    void updateOnlineCount();

    QList<Row> m_rows;
    int m_currentIndex{-1};
    int m_onlineCount{0};
};

} // namespace equipment
