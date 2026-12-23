#pragma once

#include "infrastructure/CsvExporter.h"

#include <QObject>
#include <QThreadPool>
#include <QUrl>

namespace equipment {

class HistoryViewModel;
class AlarmHistoryViewModel;

class ExportController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    ExportController(QString databasePath, int retentionDays, const HistoryViewModel &history,
                     const AlarmHistoryViewModel &alarms, QObject *parent = nullptr);
    ~ExportController() override;
    bool busy() const { return m_busy; }

    // Freeze the selection before opening the platform save dialog.
    Q_INVOKABLE bool prepareTelemetry(bool allMetrics);
    Q_INVOKABLE bool prepareAlarms();
    Q_INVOKABLE void save(const QUrl &destination);
    Q_INVOKABLE void cancel();

signals:
    void busyChanged();
    void finished(qint64 count, const QString &path, const QString &error);

private:
    QString m_path;
    int m_retentionDays;
    const HistoryViewModel &m_history;
    const AlarmHistoryViewModel &m_alarms;
    std::optional<CsvExporter::Filter> m_selection;
    QThreadPool m_pool;
    std::atomic_bool m_cancelled{false};
    bool m_busy{false};
};

} // namespace equipment
