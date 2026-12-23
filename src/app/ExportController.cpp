#include "app/ExportController.h"

#include "presentation/AlarmHistoryViewModel.h"
#include "presentation/HistoryViewModel.h"

#include <utility>

namespace equipment {

ExportController::ExportController(QString databasePath, int retentionDays,
                                   const HistoryViewModel &history,
                                   const AlarmHistoryViewModel &alarms, QObject *parent)
    : QObject(parent), m_path(std::move(databasePath)), m_retentionDays(retentionDays),
      m_history(history), m_alarms(alarms)
{
    m_pool.setMaxThreadCount(1);
}

ExportController::~ExportController()
{
    cancel();
    m_pool.waitForDone();
}

bool ExportController::prepareTelemetry(bool allMetrics)
{
    if (m_busy || m_history.loading() || !m_history.errorMessage().isEmpty())
        return false;
    auto filter = m_history.filter();
    if (filter.deviceId.isNull() || !filter.from.isValid() || !filter.until.isValid())
        return false;
    if (allMetrics) {
        filter.metricKey.clear();
        filter.unit.clear();
    }
    // A window wholly outside retention is a valid, empty selection.
    filter.from = qMin(filter.until, qMax(filter.from, QDateTime::currentDateTimeUtc().addDays(-m_retentionDays)));
    m_selection = filter;
    return true;
}

bool ExportController::prepareAlarms()
{
    if (m_busy || !m_alarms.errorMessage().isEmpty())
        return false;
    m_selection = m_alarms.filter();
    return true;
}

void ExportController::cancel()
{
    m_selection.reset();
    m_cancelled.store(true);
}

void ExportController::save(const QUrl &destination)
{
    if (m_busy || !m_selection)
        return;
    const auto selection = *m_selection;
    m_selection.reset();
    const auto path = destination.toLocalFile();
    if (path.isEmpty()) {
        emit finished(0, {}, QStringLiteral("Choose a local CSV file."));
        return;
    }
    m_cancelled.store(false);
    m_busy = true;
    emit busyChanged();
    m_pool.start([this, selection, path] {
        const auto result = CsvExporter::save(m_path, path, selection, m_cancelled);
        QMetaObject::invokeMethod(this, [this, path, result] {
            m_busy = false;
            emit busyChanged();
            emit finished(result.count, path, result.error);
        }, Qt::QueuedConnection);
    });
}

} // namespace equipment
