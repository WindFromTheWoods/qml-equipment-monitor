#pragma once

#include "application/HistoryService.h"

#include <QVariantList>

namespace equipment {

// Retains one page of measurements and the cursors for backward navigation.
class HistoryViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList samples READ samples NOTIFY changed)
    Q_PROPERTY(QVariantList statistics READ statistics NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    Q_PROPERTY(int pageNumber READ pageNumber NOTIFY changed)

public:
    explicit HistoryViewModel(HistoryService &service, QObject *parent = nullptr);

    QVariantList samples() const { return m_samples; }
    QVariantList statistics() const { return m_statistics; }
    TelemetryFilter filter() const { return m_filter; }
    bool loading() const { return m_loading; }
    QString errorMessage() const { return m_error; }
    bool hasNext() const { return m_next.has_value(); }
    bool hasPrevious() const { return !m_previous.isEmpty(); }
    int pageNumber() const { return int(m_previous.size()) + 1; }

    Q_INVOKABLE void load(const QUuid &deviceId, const QString &metricKey,
                          const QDateTime &from, const QDateTime &until, int limit = 200);
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void loadChart(const QUuid &deviceId, const QString &metricKey,
                               const QString &unit, const QDateTime &from, const QDateTime &until);
    Q_INVOKABLE void previousPage();

signals:
    void changed();

private:
    enum class Direction { First, Next, Previous };
    void start(TelemetryFilter filter);
    void request(Direction direction, std::optional<TelemetryCursor> cursor);
    void accept(const TelemetryPage &page);

    HistoryService &m_service;
    TelemetryFilter m_filter;
    Direction m_direction{Direction::First};
    std::optional<TelemetryCursor> m_current;
    std::optional<TelemetryCursor> m_next;
    QList<std::optional<TelemetryCursor>> m_previous;
    QVariantList m_samples;
    QVariantList m_statistics;
    QString m_error;
    bool m_loading{false};
};

} // namespace equipment
