#pragma once

#include "application/HistoryService.h"

#include <QVariantList>

namespace equipment {

/// Retains one page of measurements and the cursors for backward navigation.
/// Presents one page of telemetry or a downsampled chart to QML.
class HistoryViewModel final : public QObject {
    Q_OBJECT
    /// Readings for the current page or chart.
    Q_PROPERTY(QVariantList samples READ samples NOTIFY changed)
    /// Full-range summaries grouped by device, metric and unit.
    Q_PROPERTY(QVariantList statistics READ statistics NOTIFY changed)
    /// True while the service is reading data.
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    /// Diagnostic for the most recent request.
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    /// Whether another older page exists.
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    /// Whether a preceding page can be revisited.
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    /// One-based position in the current selection.
    Q_PROPERTY(int pageNumber READ pageNumber NOTIFY changed)

public:
    /// Connects a history query stream to the dashboard.
    explicit HistoryViewModel(HistoryService &service, QObject *parent = nullptr);

    /// Returns the current readings as QML role maps.
    QVariantList samples() const { return m_samples; }
    /// Returns group statistics calculated over all matching readings.
    QVariantList statistics() const { return m_statistics; }
    /// Returns the current filter for raw CSV export.
    TelemetryFilter filter() const { return m_filter; }
    /// Reports whether a result is pending.
    bool loading() const { return m_loading; }
    /// Returns the last error or an empty string.
    QString errorMessage() const { return m_error; }
    /// Reports whether an older page is available.
    bool hasNext() const { return m_next.has_value(); }
    /// Reports whether the cursor stack contains a prior page.
    bool hasPrevious() const { return !m_previous.isEmpty(); }
    /// Returns the current one-based index.
    int pageNumber() const { return int(m_previous.size()) + 1; }

    /// Starts a paged query for a device, metric and time interval.
    Q_INVOKABLE void load(const QUuid &deviceId, const QString &metricKey,
                          const QDateTime &from, const QDateTime &until, int limit = 200);
    /// Requests the next older page when available.
    Q_INVOKABLE void nextPage();
    /// Loads a bounded series with extrema preserved during downsampling.
    Q_INVOKABLE void loadChart(const QUuid &deviceId, const QString &metricKey,
                               const QString &unit, const QDateTime &from, const QDateTime &until);
    /// Revisits the preceding page within the same snapshot.
    Q_INVOKABLE void previousPage();

signals:
    /// Notifies bindings of result, progress and cursor changes.
    void changed();

private:
    /// Navigation intent applied when a page loads successfully.
    enum class Direction { First, Next, Previous };
    /// Clears existing results and starts a fresh selection.
    void start(TelemetryFilter filter);
    /// Submits a cursor and records the intended navigation.
    void request(Direction direction, std::optional<TelemetryCursor> cursor);
    /// Updates rows and navigation state from the latest service reply.
    void accept(const TelemetryPage &page);

    HistoryService &m_service; ///< Non-owning query stream dedicated to this model.
    TelemetryFilter m_filter; ///< Current time, metric and device selection.
    Direction m_direction{Direction::First}; ///< Navigation requested for the pending reply.
    std::optional<TelemetryCursor> m_current; ///< Cursor used to reconstruct the visible page.
    std::optional<TelemetryCursor> m_next; ///< Cursor for the next older page.
    QList<std::optional<TelemetryCursor>> m_previous; ///< Saved page positions for backward navigation.
    QVariantList m_samples; ///< Visible readings converted to QML maps.
    QVariantList m_statistics; ///< Full-range summaries retained across page changes.
    QString m_error; ///< Most recent query failure.
    bool m_loading{false}; ///< Whether a service reply is outstanding.
};

} // namespace equipment
