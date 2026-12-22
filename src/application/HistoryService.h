#pragma once

#include "domain/TelemetryStatistics.h"

#include <QObject>
#include <QThreadPool>
#include <functional>

namespace equipment {

// One query stream per view. Reader runs on the pool thread and must create
// and destroy any database handles there. Only the newest request is delivered.
class HistoryService final : public QObject {
    Q_OBJECT

public:
    using Reader = std::function<TelemetryPage(const TelemetryFilter &)>;
    explicit HistoryService(Reader reader, QObject *parent = nullptr);
    ~HistoryService() override;

    void request(TelemetryFilter filter);

signals:
    void pageReady(const equipment::TelemetryPage &page);

private:
    Reader m_reader;
    QThreadPool m_pool;
    quint64 m_generation{0};
};

} // namespace equipment
