#pragma once

#include "domain/TelemetryStatistics.h"

#include <QObject>
#include <QThreadPool>
#include <functional>

namespace equipment {

/// Runs history queries off the GUI thread and delivers only the latest result.
class HistoryService final : public QObject {
    Q_OBJECT

public:
    /// Worker callback that owns its database handles for the duration of a read.
    using Reader = std::function<TelemetryPage(const TelemetryFilter &)>;
    /// Creates a query stream with a dedicated single-worker pool.
    explicit HistoryService(Reader reader, QObject *parent = nullptr);
    /// Waits for the worker to finish before releasing its resources.
    ~HistoryService() override;

    /// Supersedes any pending query with a new selection.
    void request(TelemetryFilter filter);

signals:
    /// Delivers the newest result on the service thread.
    void pageReady(const equipment::TelemetryPage &page);

private:
    Reader m_reader; ///< Injected history reader.
    QThreadPool m_pool; ///< Executes one database read at a time.
    quint64 m_generation{0}; ///< Request number used to discard obsolete replies.
};

} // namespace equipment
