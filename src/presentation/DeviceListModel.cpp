/**
 * @file DeviceListModel.cpp
 * @brief Implements the dashboard device selector.
 */

#include "presentation/DeviceListModel.h"

#include "presentation/TelemetryViewModel.h"

#include <algorithm>
#include <utility>

namespace equipment {

DeviceListModel::DeviceListModel(QList<TelemetryViewModel *> devices, QObject *parent)
    : QAbstractListModel(parent)
{
    // Qt has shifted existing persistent indexes by the time rowsInserted fires.
    // Bind new rows before external observers can start their devices.
    connect(this, &QAbstractItemModel::rowsInserted, this,
            [this](const QModelIndex &, int first, int last) {
                for (int row = first; row <= last; ++row) {
                    observeDevice(row);
                }
                updateOnlineCount();
            });
    connect(this, &QAbstractItemModel::rowsRemoved, this, &DeviceListModel::updateOnlineCount);
    m_rows.reserve(devices.size());
    for (auto *device : std::as_const(devices)) {
        insertDevice(rowCount(), device);
    }
}

int DeviceListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant DeviceListModel::data(const QModelIndex &index, int role) const
{
    if (index.model() != this || !hasIndex(index.row(), index.column())) {
        return {};
    }

    const auto *device = m_rows.at(index.row()).device.data();
    if (!device) {
        return {};
    }
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
    case DeviceNameRole:
        return device->deviceName();
    case IdRole:
    case DeviceIdRole:
        return device->deviceId();
    case TypeRole:
    case DeviceTypeRole:
        return device->deviceType();
    case StatusRole:
    case StatusTextRole:
        return device->statusText();
    case TemperatureRole:
        return device->currentTemperature();
    case AlarmStateRole:
        if (device->alarmAcknowledged()) {
            return QStringLiteral("Acknowledged");
        }
        return device->alarmActive() ? QStringLiteral("Active") : QStringLiteral("Normal");
    case LastSeenRole:
        return device->lastSeen();
    case EnabledRole:
    case DeviceEnabledRole:
        return device->deviceEnabled();
    case OnlineRole:
        return device->online();
    case AlarmActiveRole:
        return device->alarmActive();
    case DescriptionRole:
        return device->description();
    case TransportTypeRole:
        return device->transportType();
    default:
        return {};
    }
}

QHash<int, QByteArray> DeviceListModel::roleNames() const
{
    return {
        {IdRole, "id"},
        {NameRole, "name"},
        {TypeRole, "type"},
        {StatusRole, "status"},
        {TemperatureRole, "temperature"},
        {AlarmStateRole, "alarmState"},
        {LastSeenRole, "lastSeen"},
        {EnabledRole, "enabled"},
        {DeviceNameRole, "deviceName"},
        {OnlineRole, "online"},
        {AlarmActiveRole, "alarmActive"},
        {DeviceIdRole, "deviceId"},
        {DeviceTypeRole, "deviceType"},
        {DescriptionRole, "description"},
        {TransportTypeRole, "transportType"},
        {DeviceEnabledRole, "deviceEnabled"},
        {StatusTextRole, "statusText"},
    };
}

bool DeviceListModel::insertDevice(int row, TelemetryViewModel *device)
{
    if (row < 0 || row > rowCount() || !device || device->thread() != thread()
        || device->deviceId().isNull()) {
        return false;
    }
    for (const auto &entry : std::as_const(m_rows)) {
        if (entry.device && entry.device->deviceId() == device->deviceId()) {
            return false;
        }
    }

    const int previous = m_currentIndex;
    beginInsertRows({}, row, row);
    m_rows.insert(row, Row{device, {}});
    if (previous == -1 || row <= previous) {
        ++m_currentIndex;
    }
    endInsertRows();
    if (previous != m_currentIndex) {
        emit currentIndexChanged();
    }
    if (previous == -1) {
        emit currentDeviceChanged();
    }
    return true;
}

bool DeviceListModel::removeRows(int row, int count, const QModelIndex &parent)
{
    if (parent.isValid() || row < 0 || count <= 0 || row > rowCount() - count) {
        return false;
    }

    const int previous = m_currentIndex;
    const bool removedSelection = previous >= row && previous < row + count;
    beginRemoveRows({}, row, row + count - 1);
    for (int i = row; i < row + count; ++i) {
        for (const auto &connection : m_rows.at(i).connections) {
            disconnect(connection);
        }
    }
    m_rows.remove(row, count);
    if (removedSelection) {
        m_currentIndex = std::min(row, rowCount() - 1);
    } else if (previous >= row + count) {
        m_currentIndex -= count;
    }
    endRemoveRows();
    if (previous != m_currentIndex) {
        emit currentIndexChanged();
    }
    if (removedSelection) {
        emit currentDeviceChanged();
    }
    return true;
}

void DeviceListModel::observeDevice(int row)
{
    auto &entry = m_rows[row];
    auto *device = entry.device.data();
    // Qt moves this index with its device when other rows are inserted or removed.
    const QPersistentModelIndex item(index(row));
    entry.connections.append(connect(device, &QObject::destroyed, this, [this, item] {
        if (item.isValid()) {
            removeRow(item.row());
        }
    }));

    // A view-model signal can cover several roles, only some of which changed.
    const auto watch = [&](auto signal, QList<int> roles) {
        QHash<int, QVariant> values;
        for (int role : roles) {
            values.insert(role, item.data(role));
        }
        entry.connections.append(connect(device, signal, this, [this, item, values, roles]() mutable {
            if (!item.isValid()) {
                return;
            }
            QList<int> changed;
            for (int role : std::as_const(roles)) {
                const auto value = item.data(role);
                if (values.value(role) != value) {
                    values.insert(role, value);
                    changed.append(role);
                }
            }
            if (changed.contains(OnlineRole)) {
                updateOnlineCount();
            }
            if (!changed.isEmpty()) {
                emit dataChanged(item, item, changed);
            }
        }));
    };
    watch(&TelemetryViewModel::configurationChanged,
          {Qt::DisplayRole, NameRole, DeviceNameRole, TypeRole, DeviceTypeRole,
           DescriptionRole, TransportTypeRole, EnabledRole, DeviceEnabledRole});
    watch(&TelemetryViewModel::statusChanged, {StatusRole, StatusTextRole, OnlineRole});
    watch(&TelemetryViewModel::telemetryChanged, {TemperatureRole});
    watch(&TelemetryViewModel::lastSeenChanged, {LastSeenRole});
    watch(&TelemetryViewModel::alarmChanged, {AlarmStateRole, AlarmActiveRole});
}

void DeviceListModel::updateOnlineCount()
{
    const auto count = std::count_if(m_rows.cbegin(), m_rows.cend(), [](const Row &row) {
        return row.device && row.device->online();
    });
    if (count != m_onlineCount) {
        m_onlineCount = static_cast<int>(count);
        emit onlineCountChanged();
    }
}

int DeviceListModel::onlineCount() const noexcept
{
    return m_onlineCount;
}

int DeviceListModel::currentIndex() const noexcept
{
    return m_currentIndex;
}

QObject *DeviceListModel::currentDevice() const noexcept
{
    return m_currentIndex < 0 ? nullptr : m_rows.at(m_currentIndex).device.data();
}

void DeviceListModel::setCurrentIndex(int row)
{
    if (row < 0 || row >= rowCount() || row == m_currentIndex) {
        return;
    }

    m_currentIndex = row;
    emit currentIndexChanged();
    emit currentDeviceChanged();
}

} // namespace equipment
