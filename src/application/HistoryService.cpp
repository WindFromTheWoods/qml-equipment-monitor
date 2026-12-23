#include "application/HistoryService.h"

#include <utility>

namespace equipment {

HistoryService::HistoryService(Reader reader, QObject *parent)
    : QObject(parent), m_reader(std::move(reader))
{
    Q_ASSERT(m_reader);
    m_pool.setMaxThreadCount(1);
}

HistoryService::~HistoryService()
{
    m_pool.clear();
    m_pool.waitForDone();
}

void HistoryService::request(TelemetryFilter filter)
{
    const auto generation = ++m_generation;
    m_pool.clear();
    m_pool.start([this, generation, filter = std::move(filter)] {
        auto page = m_reader(filter);
        QMetaObject::invokeMethod(this, [this, generation, page = std::move(page)] {
            if (generation == m_generation)
                emit pageReady(page);
        }, Qt::QueuedConnection);
    });
}

} // namespace equipment
