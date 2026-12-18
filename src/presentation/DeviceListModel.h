/**
 * @file DeviceListModel.h
 * @brief Exposes monitored devices and the dashboard selection to QML.
 */

#pragma once

#include <QAbstractListModel>
#include <QList>

namespace equipment {

class TelemetryViewModel;

class DeviceListModel final : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(QObject *currentDevice READ currentDevice NOTIFY currentIndexChanged)

public:
    enum Role {
        DeviceNameRole = Qt::UserRole + 1,
        OnlineRole,
        AlarmActiveRole,
        DeviceIdRole,
        DeviceTypeRole,
        DescriptionRole,
        TransportTypeRole,
        DeviceEnabledRole,
        LastSeenRole,
        StatusTextRole,
    };

    /** @brief The non-empty list references view models that must outlive this model. */
    explicit DeviceListModel(QList<TelemetryViewModel *> devices, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int currentIndex() const noexcept;
    [[nodiscard]] QObject *currentDevice() const noexcept;
    void setCurrentIndex(int row);

signals:
    void currentIndexChanged();

private:
    const QList<TelemetryViewModel *> m_devices;
    int m_currentIndex{0};
};

} // namespace equipment
