#include "presentation/HistoryViewModel.h"

namespace equipment {

HistoryViewModel::HistoryViewModel(HistoryService &service, QObject *parent)
    : QObject(parent), m_service(service)
{
    connect(&service, &HistoryService::pageReady, this, &HistoryViewModel::accept);
}

void HistoryViewModel::load(const QUuid &deviceId, const QString &metricKey,
                            const QDateTime &from, const QDateTime &until, int limit)
{
    start({deviceId, metricKey, from, until, limit, std::nullopt});
}

void HistoryViewModel::loadChart(const QUuid &deviceId, const QString &metricKey,
                                 const QString &unit, const QDateTime &from, const QDateTime &until)
{
    TelemetryFilter filter;
    filter.deviceId = deviceId;
    filter.metricKey = metricKey;
    filter.from = from;
    filter.until = until;
    filter.chart = true;
    filter.unit = unit;
    start(filter);
}

void HistoryViewModel::start(TelemetryFilter filter)
{
    m_filter = filter;
    m_current.reset();
    m_next.reset();
    m_previous.clear();
    m_samples.clear();
    m_statistics.clear();
    request(Direction::First, std::nullopt);
}

void HistoryViewModel::nextPage()
{
    if (!m_loading && hasNext())
        request(Direction::Next, m_next);
}

void HistoryViewModel::previousPage()
{
    if (!m_loading && hasPrevious())
        request(Direction::Previous, m_previous.last());
}

void HistoryViewModel::request(Direction direction, std::optional<TelemetryCursor> cursor)
{
    m_direction = direction;
    m_filter.cursor = cursor;
    m_loading = true;
    m_error.clear();
    m_service.request(m_filter);
    emit changed();
}

void HistoryViewModel::accept(const TelemetryPage &page)
{
    m_loading = false;
    m_error = page.error;
    if (!m_error.isEmpty()) {
        emit changed();
        return;
    }

    if (m_direction == Direction::Next)
        m_previous.append(m_current);
    else if (m_direction == Direction::Previous)
        m_previous.removeLast();
    m_current = m_filter.cursor;
    m_next = page.next;
    m_samples.clear();
    for (const auto &sample : page.samples) {
        m_samples.append(QVariantMap{
            {QStringLiteral("deviceId"), sample.deviceId.toString(QUuid::WithoutBraces)},
            {QStringLiteral("metricKey"), sample.metricKey},
            {QStringLiteral("unit"), sample.unit},
            {QStringLiteral("timestamp"), sample.timestamp},
            {QStringLiteral("value"), sample.value}});
    }
    if (!m_current) {
        if (m_next)
            m_current = TelemetryCursor{{}, 0, m_next->snapshotId};
        m_statistics.clear();
        for (const auto &stat : page.statistics) {
            m_statistics.append(QVariantMap{
                {QStringLiteral("deviceId"), stat.deviceId.toString(QUuid::WithoutBraces)},
                {QStringLiteral("metricKey"), stat.metricKey},
                {QStringLiteral("unit"), stat.unit},
                {QStringLiteral("count"), stat.count},
                {QStringLiteral("minimum"), stat.minimum},
                {QStringLiteral("maximum"), stat.maximum},
                {QStringLiteral("average"), stat.average}});
        }
    }
    emit changed();
}

} // namespace equipment
