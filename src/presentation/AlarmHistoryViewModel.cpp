#include "presentation/AlarmHistoryViewModel.h"

#include "domain/MetricCatalog.h"
#include <utility>

namespace equipment {
namespace {

QDateTime localTime(QString text)
{
    text = text.trimmed();
    if (text.isEmpty())
        return {};
    if (text.size() == 10)
        text += " 00:00";
    return QDateTime::fromString(text, QStringLiteral("yyyy-MM-dd HH:mm")).toUTC();
}

QVariantList rows(const AlarmPage &page)
{
    QVariantList result;
    for (const auto &entry : page.entries) {
        const auto &alarm = entry.alarm;
        QString label = alarm.metricKey;
        QString unit;
        for (const auto &metric : metricCatalog()) {
            if (metric.key == alarm.metricKey) {
                label = metric.label;
                unit = metric.unit;
                break;
            }
        }
        result.append(QVariantMap{
            {"device", entry.deviceName}, {"metric", label}, {"unit", unit},
            {"value", alarm.measuredValue}, {"threshold", alarm.threshold},
            {"severity", int(alarm.severity)}, {"state", int(alarm.state)},
            {"raised", alarm.raisedAt.toMSecsSinceEpoch()},
            {"acknowledged", alarm.acknowledgedAt.isValid() ? QVariant(alarm.acknowledgedAt.toMSecsSinceEpoch()) : QVariant{}},
            {"resolved", alarm.resolvedAt.isValid() ? QVariant(alarm.resolvedAt.toMSecsSinceEpoch()) : QVariant{}},
            {"durationMs", alarm.durationMs()}});
    }
    return result;
}

} // namespace

AlarmHistoryViewModel::AlarmHistoryViewModel(Reader reader, QObject *parent)
    : QObject(parent), m_reader(std::move(reader))
{
    m_pool.setMaxThreadCount(1);
}

AlarmHistoryViewModel::~AlarmHistoryViewModel()
{
    m_pool.clear();
    m_pool.waitForDone();
}

void AlarmHistoryViewModel::search(const QString &deviceId, int severity, int state,
                                    const QString &from, const QString &until)
{
    AlarmFilter filter;
    filter.deviceId = QUuid(deviceId);
    filter.from = localTime(from);
    filter.until = localTime(until);
    m_previous.clear();
    m_entries.clear();
    m_next.reset();
    if ((!deviceId.isEmpty() && filter.deviceId.isNull())
        || severity < -1 || severity > 2 || state < -1 || state > 2
        || (!from.trimmed().isEmpty() && !filter.from.isValid())
        || (!until.trimmed().isEmpty() && !filter.until.isValid())
        || (filter.from.isValid() && filter.until.isValid() && filter.from >= filter.until)) {
        ++m_revision;
        m_pool.clear();
        m_loading = false;
        m_error = QStringLiteral("Check the filters. Use yyyy-MM-dd HH:mm and an end after the start.");
        emit changed();
        return;
    }
    if (severity >= 0)
        filter.severity = static_cast<AlarmSeverity>(severity);
    if (state >= 0)
        filter.state = static_cast<AlarmState>(state);
    m_filter = filter;
    request(filter, 0);
}

void AlarmHistoryViewModel::nextPage()
{
    if (!m_loading && m_next) {
        auto filter = m_filter;
        filter.before = m_next;
        request(filter, 1);
    }
}

void AlarmHistoryViewModel::previousPage()
{
    if (!m_loading && !m_previous.isEmpty()) {
        auto filter = m_filter;
        filter.before = m_previous.last();
        request(filter, -1);
    }
}

void AlarmHistoryViewModel::refresh()
{
    if (!m_loading && m_error.isEmpty() && m_previous.isEmpty())
        request(m_filter, 0);
}

void AlarmHistoryViewModel::request(AlarmFilter filter, int direction)
{
    const auto revision = ++m_revision;
    m_pool.clear();
    m_loading = true;
    m_error.clear();
    m_pool.start([this, filter, revision, direction] {
        const auto page = m_reader(filter);
        QMetaObject::invokeMethod(this, [this, filter, revision, direction, page] {
            if (revision != m_revision)
                return;
            m_loading = false;
            m_error = page.error;
            if (m_error.isEmpty()) {
                if (direction > 0)
                    m_previous.append(m_filter.before);
                else if (direction < 0)
                    m_previous.removeLast();
                m_entries = rows(page);
                m_next = page.next;
                m_filter = filter;
            }
            emit changed();
        }, Qt::QueuedConnection);
    });
    emit changed();
}

} // namespace equipment
