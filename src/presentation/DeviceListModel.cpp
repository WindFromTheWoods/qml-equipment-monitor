/**
 * @file DeviceListModel.cpp
 * @brief Implements the dashboard device selector.
 */

#include "presentation/DeviceListModel.h"

#include "presentation/TelemetryViewModel.h"

#include <utility>

namespace equipment {

DeviceListModel::DeviceListModel(QList<TelemetryViewModel *> devices, QObject *parent)
    : QAbstractListModel(parent)
    , m_devices(std::move(devices))
{
    Q_ASSERT(!m_devices.isEmpty());
    for (int row = 0; row < rowCount(); ++row) {
        auto *device = m_devices.at(row);
        Q_ASSERT(device != nullptr);
        connect(device, &TelemetryViewModel::statusChanged, this, [this, row] {
            const auto item = index(row);
            emit dataChanged(item, item, {OnlineRole, StatusTextRole});
        });
        connect(device, &TelemetryViewModel::lastSeenChanged, this, [this, row] {
            const auto item = index(row);
            emit dataChanged(item, item, {LastSeenRole});
        });
        connect(device, &TelemetryViewModel::alarmChanged, this, [this, row] {
            const auto item = index(row);
            emit dataChanged(item, item, {AlarmActiveRole});
        });
    }
}

int DeviceListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_devices.size());
}

QVariant DeviceListModel::data(const QModelIndex &index, int role) const
{
    if (index.model() != this || !hasIndex(index.row(), index.column())) {
        return {};
    }

    const auto *device = m_devices.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case DeviceNameRole:
        return device->deviceName();
    case OnlineRole:
        return device->online();
    case AlarmActiveRole:
        return device->alarmActive();
    case DeviceIdRole:
        return device->deviceId();
    case DeviceTypeRole:
        return device->deviceType();
    case DescriptionRole:
        return device->description();
    case TransportTypeRole:
        return device->transportType();
    case DeviceEnabledRole:
        return device->deviceEnabled();
    case LastSeenRole:
        return device->lastSeen();
    case StatusTextRole:
        return device->statusText();
    default:
        return {};
    }
}

QHash<int, QByteArray> DeviceListModel::roleNames() const
{
    return {
        {DeviceNameRole, "deviceName"},
        {OnlineRole, "online"},
        {AlarmActiveRole, "alarmActive"},
        {DeviceIdRole, "deviceId"},
        {DeviceTypeRole, "deviceType"},
        {DescriptionRole, "description"},
        {TransportTypeRole, "transportType"},
        {DeviceEnabledRole, "deviceEnabled"},
        {LastSeenRole, "lastSeen"},
        {StatusTextRole, "statusText"},
    };
}

int DeviceListModel::currentIndex() const noexcept
{
    return m_currentIndex;
}

QObject *DeviceListModel::currentDevice() const noexcept
{
    return m_devices.value(m_currentIndex);
}

void DeviceListModel::setCurrentIndex(int row)
{
    if (row < 0 || row >= rowCount() || row == m_currentIndex) {
        return;
    }

    m_currentIndex = row;
    emit currentIndexChanged();
}

} // namespace equipment
