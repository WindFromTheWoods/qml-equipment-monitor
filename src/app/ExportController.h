#pragma once

#include "infrastructure/CsvExporter.h"

#include <QObject>
#include <QThreadPool>
#include <QUrl>

namespace equipment {

class HistoryViewModel;
class AlarmHistoryViewModel;

/// Coordinates asynchronous CSV exports for the two history screens.
class ExportController final : public QObject {
    Q_OBJECT
    /// True while an export is running.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    /// Binds both history models and the database retention policy.
    ExportController(QString databasePath, int retentionDays, const HistoryViewModel &history,
                     const AlarmHistoryViewModel &alarms, QObject *parent = nullptr);
    /// Waits for the worker to finish before releasing its resources.
    ~ExportController() override;
    /// Returns whether a worker is writing a file.
    bool busy() const { return m_busy; }

    /// Freeze the selection before opening the platform save dialog.
    /// Captures the visible time window for one metric or the entire device.
    Q_INVOKABLE bool prepareTelemetry(bool allMetrics);
    /// Captures the applied journal filters across all pages.
    Q_INVOKABLE bool prepareAlarms();
    /// Starts an atomic export to the selected local URL.
    Q_INVOKABLE void save(const QUrl &destination);
    /// Discards a pending selection or requests cancellation of a running export.
    Q_INVOKABLE void cancel();

signals:
    /// Signals a change in worker activity.
    void busyChanged();
    /// Reports the exported row count, destination and any failure.
    void finished(qint64 count, const QString &path, const QString &error);

private:
    QString m_path; ///< Source SQLite database path.
    int m_retentionDays; ///< Maximum age of exportable telemetry in days.
    const HistoryViewModel &m_history; ///< Source of the visible telemetry range.
    const AlarmHistoryViewModel &m_alarms; ///< Source of the applied alarm filters.
    std::optional<CsvExporter::Filter> m_selection; ///< Filters frozen before the file dialog opens.
    QThreadPool m_pool; ///< Serializes export jobs outside the GUI thread.
    std::atomic_bool m_cancelled{false}; ///< Cooperative stop flag observed between rows.
    bool m_busy{false}; ///< Tracks the active job until its result reaches the GUI.
};

} // namespace equipment
