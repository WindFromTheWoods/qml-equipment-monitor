/******************************************************************************
 * @file    AsyncTelemetryWriter.cpp
 * @brief   Implements bounded asynchronous SQLite telemetry persistence.
 *
 * @author  Zheludchenko Yehor
 * @date    2026-08-30
 * @version 0.1.0
 *
 * @copyright Copyright (c) 2026 Equipment Monitor.
 *
 * Target: Qt 6.8 or newer (C++20)
 ******************************************************************************/

#include "infrastructure/AsyncTelemetryWriter.h"

#include "infrastructure/SqliteAlarmRepository.h"
#include "infrastructure/SqliteDatabase.h"
#include "infrastructure/SqliteTelemetryRepository.h"

#include <QDateTime>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QTimer>
#include <QtGlobal>

#include <utility>

namespace equipment {

/**
 * @brief Owns the bounded sample queue shared by producer and worker threads.
 */
class TelemetryBatchQueue final {
public:
    /**
     * @brief Creates an empty queue with a fixed capacity.
     *
     * @param[in] maximumSize Maximum number of queued samples; must be positive.
     */
    explicit TelemetryBatchQueue(qsizetype maximumSize)
        : m_maximumSize(maximumSize)
    {
    }

    /**
     * @brief Adds a sample when capacity is available.
     *
     * @param[in] sample Sample to append.
     * @param[out] resultingSize Optional destination for the queue size after a
     * successful append; may be nullptr.
     *
     * @return true when the sample was accepted; otherwise false.
     */
    bool enqueue(const TelemetrySample &sample, qsizetype *resultingSize)
    {
        QMutexLocker locker(&m_mutex);
        if (m_samples.size() >= m_maximumSize) {
            return false;
        }

        m_samples.enqueue(sample);
        if (resultingSize != nullptr) {
            *resultingSize = m_samples.size();
        }
        return true;
    }

    /**
     * @brief Removes up to the requested number of oldest queued samples.
     *
     * @param[in] maximumCount Maximum samples returned to the worker.
     *
     * @return Removed samples in original arrival order.
     */
    [[nodiscard]] QList<TelemetrySample> take(qsizetype maximumCount)
    {
        QMutexLocker locker(&m_mutex);
        const qsizetype count = qMin(maximumCount, m_samples.size());
        QList<TelemetrySample> samples;
        samples.reserve(count);
        for (qsizetype index = 0; index < count; ++index) {
            samples.append(m_samples.dequeue());
        }
        return samples;
    }

    /**
     * @brief Restores a failed batch to the front of the queue.
     *
     * @param[in] samples Failed samples in original arrival order.
     *
     * @return Number of newest queued samples discarded to preserve capacity.
     */
    qsizetype requeueFront(const QList<TelemetrySample> &samples)
    {
        QMutexLocker locker(&m_mutex);
        for (auto iterator = samples.crbegin(); iterator != samples.crend(); ++iterator) {
            m_samples.prepend(*iterator);
        }

        qsizetype discardedSamples = 0;
        while (m_samples.size() > m_maximumSize) {
            m_samples.removeLast();
            ++discardedSamples;
        }
        return discardedSamples;
    }

    /**
     * @brief Returns the number of samples currently in the queue.
     *
     * @return Current queue size.
     */
    [[nodiscard]] qsizetype size() const
    {
        QMutexLocker locker(&m_mutex);
        return m_samples.size();
    }

private:
    mutable QMutex m_mutex; ///< Protects all queue access.
    QQueue<TelemetrySample> m_samples; ///< Samples ordered by arrival time.
    qsizetype m_maximumSize; ///< Fixed queue capacity.
};

/**
 * @brief Owns the SQLite writer connection inside the worker thread.
 */
class TelemetryPersistenceWorker final : public QObject {
    Q_OBJECT

public:
    /**
     * @brief Creates an uninitialized persistence worker.
     *
     * @param[in] databasePath SQLite database file path.
     * @param[in] options Normalized writer configuration.
     * @param[in] queue Non-owning pointer to the shared telemetry queue; must
     * not be nullptr and must remain valid for the worker's lifetime.
     */
    TelemetryPersistenceWorker(
        QString databasePath,
        AsyncTelemetryWriterOptions options,
        TelemetryBatchQueue *queue)
        : m_databasePath(std::move(databasePath))
        , m_options(options)
        , m_queue(queue)
    {
        Q_ASSERT(m_queue != nullptr);
    }

    /**
     * @brief Opens the worker-local connection and starts periodic flushing.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the worker is ready; otherwise false.
     */
    bool initialize(QString *errorMessage)
    {
        if (m_repository != nullptr) {
            return true;
        }

        m_database = std::make_unique<SqliteDatabase>(m_databasePath);
        if (!m_database->open(errorMessage)) {
            m_database.reset();
            return false;
        }

        m_repository = std::make_unique<SqliteTelemetryRepository>(m_database.get());
        m_flushTimer = new QTimer(this);
        m_flushTimer->setInterval(m_options.flushIntervalMs);
        m_flushTimer->setTimerType(Qt::CoarseTimer);
        connect(
            m_flushTimer,
            &QTimer::timeout,
            this,
            &TelemetryPersistenceWorker::processAvailable);
        m_flushTimer->start();
        m_cleanupTimer = new QTimer(this);
        m_cleanupTimer->setSingleShot(true);
        connect(m_cleanupTimer, &QTimer::timeout, this, &TelemetryPersistenceWorker::cleanHistory);
        m_cleanupTimer->start(0);
        return true;
    }

    /** @brief Applies a queued transition on the worker's own SQLite connection. */
    void persistAlarm(const AlarmWrite &request)
    {
        SqliteAlarmRepository repository(m_database.get());
        QString error;
        const auto alarm = request.apply(repository, &error);
        if (!error.isEmpty()) {
            m_alarmError = error;
            emit persistenceError(error);
        } else if (alarm) {
            emit alarmPersisted(*alarm);
        }
    }

    /**
     * @brief Drains telemetry after previously queued alarm calls have completed.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when all queued samples were persisted; otherwise false.
     */
    bool flushAll(QString *errorMessage)
    {
        if (errorMessage != nullptr) {
            errorMessage->clear();
        }
        if (m_repository == nullptr) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("Telemetry persistence worker is not initialized.");
            }
            return false;
        }

        while (m_queue->size() > 0) {
            if (!persistNextBatch(errorMessage)) {
                return false;
            }
        }
        if (!m_alarmError.isEmpty()) {
            if (errorMessage != nullptr) {
                *errorMessage = m_alarmError;
            }
            m_alarmError.clear();
            return false;
        }
        return true;
    }

    /** @brief Stops the timer and destroys SQL objects in the worker thread. */
    void shutdown()
    {
        if (m_flushTimer != nullptr) {
            m_flushTimer->stop();
        }
        if (m_cleanupTimer != nullptr) {
            m_cleanupTimer->stop();
        }
        m_repository.reset();
        m_database.reset();
    }

public slots:
    /** @brief Persists the samples that were queued when processing began. */
    void processAvailable()
    {
        if (m_repository == nullptr) {
            return;
        }

        const qsizetype initialSampleCount = m_queue->size();
        const qsizetype batchCount = (initialSampleCount + m_options.batchSize - 1)
            / m_options.batchSize;
        for (qsizetype index = 0; index < batchCount; ++index) {
            QString errorMessage;
            if (!persistNextBatch(&errorMessage)) {
                emit persistenceError(errorMessage);
                return;
            }
        }
    }

signals:
    /** @brief Returns a committed alarm to the writer's owning thread. */
    void alarmPersisted(const equipment::Alarm &alarm);

    /**
     * @brief Reports a worker-side persistence failure.
     *
     * @param[in] message Human-readable failure diagnostic.
     */
    void persistenceError(const QString &message);

    /**
     * @brief Reports a committed batch.
     *
     * @param[in] sampleCount Number of committed samples.
     */
    void batchPersisted(qsizetype sampleCount);

private:
    /** @brief Deletes one page per event loop turn using a fixed cutoff for the sweep. */
    void cleanHistory()
    {
        constexpr int pageSize = 2'000;
        if (!m_cleanupCutoff.isValid()) {
            m_cleanupCutoff = QDateTime::currentDateTimeUtc().addDays(-m_options.retentionDays);
        }

        QString error;
        const auto removed = m_repository->deleteExpiredBatch(m_cleanupCutoff, pageSize, &error);
        if (removed == pageSize) {
            // Yield to queued writes before continuing a large backlog.
            m_cleanupTimer->start(1);
            return;
        }
        if (removed < 0) {
            emit persistenceError(error);
        }
        m_cleanupCutoff = {};
        m_cleanupTimer->start(m_options.cleanupIntervalMs);
    }

    /**
     * @brief Persists one batch.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the transaction succeeded; otherwise
     * false.
     */
    bool persistNextBatch(QString *errorMessage)
    {
        const QList<TelemetrySample> samples = m_queue->take(m_options.batchSize);
        if (samples.isEmpty()) {
            return true;
        }

        if (!m_repository->saveBatch(samples, errorMessage)) {
            const qsizetype discardedSamples = m_queue->requeueFront(samples);
            if (discardedSamples > 0 && errorMessage != nullptr) {
                errorMessage->append(
                    QStringLiteral(" %1 newer queued samples were discarded while restoring the failed batch.")
                        .arg(discardedSamples));
            }
            return false;
        }

        emit batchPersisted(samples.size());
        return true;
    }

    QString m_databasePath; ///< SQLite database file path.
    QString m_alarmError; ///< Most recent alarm failure awaiting a flush report.
    AsyncTelemetryWriterOptions m_options; ///< Normalized writer configuration.
    TelemetryBatchQueue *m_queue; ///< Non-owning shared queue pointer.
    std::unique_ptr<SqliteDatabase> m_database; ///< Worker-thread DB owner.
    std::unique_ptr<SqliteTelemetryRepository> m_repository; ///< Worker-thread repository.
    QTimer *m_flushTimer{nullptr}; ///< Periodic partial-batch timer.
    QTimer *m_cleanupTimer{nullptr}; ///< Worker-local history cleanup timer.
    QDateTime m_cleanupCutoff; ///< UTC boundary shared by all pages in a sweep.
};

/**
 * @brief Normalizes invalid or unsafe asynchronous writer settings.
 *
 * @param[in] options User-supplied settings.
 *
 * @return Settings with positive queue, batch, and timer values.
 */
[[nodiscard]] AsyncTelemetryWriterOptions normalizedOptions(
    AsyncTelemetryWriterOptions options)
{
    options.batchSize = qMax<qsizetype>(1, options.batchSize);
    options.maximumQueueSize = qMax<qsizetype>(1, options.maximumQueueSize);
    options.flushIntervalMs = qMax(1, options.flushIntervalMs);
    return options;
}

AsyncTelemetryWriter::AsyncTelemetryWriter(
    QString databasePath,
    AsyncTelemetryWriterOptions options,
    QObject *parent)
    : ITelemetryWriter(parent)
    , m_options(normalizedOptions(options))
    , m_queue(std::make_unique<TelemetryBatchQueue>(m_options.maximumQueueSize))
    , m_worker(new TelemetryPersistenceWorker(
          std::move(databasePath),
          m_options,
          m_queue.get()))
{
    qRegisterMetaType<equipment::Alarm>();
    m_workerThread.setObjectName(QStringLiteral("telemetry-persistence"));
    m_worker->moveToThread(&m_workerThread);
    connect(
        m_worker,
        &TelemetryPersistenceWorker::alarmPersisted,
        this,
        &ITelemetryWriter::alarmPersisted,
        Qt::QueuedConnection);
    connect(
        this,
        &AsyncTelemetryWriter::processingRequested,
        m_worker,
        &TelemetryPersistenceWorker::processAvailable,
        Qt::QueuedConnection);
    connect(
        m_worker,
        &TelemetryPersistenceWorker::persistenceError,
        this,
        &ITelemetryWriter::persistenceError);
    connect(
        m_worker,
        &TelemetryPersistenceWorker::batchPersisted,
        this,
        &AsyncTelemetryWriter::batchPersisted);
    connect(
        &m_workerThread,
        &QThread::finished,
        m_worker,
        &QObject::deleteLater);
    m_workerThread.start();
}

AsyncTelemetryWriter::~AsyncTelemetryWriter()
{
    if (m_workerThread.isRunning()) {
        if (m_started.load()) {
            QString error;
            if (!flush(&error)) {
                qWarning("Persistence error during writer lifetime: %s", qPrintable(error));
            }
        }
        QMetaObject::invokeMethod(
            m_worker,
            [worker = m_worker] { worker->shutdown(); },
            Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait();
    }
    m_worker = nullptr;
}

bool AsyncTelemetryWriter::start(QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    if (m_started.load()) {
        return true;
    }

    if (m_options.retentionDays <= 0 || m_options.retentionDays > 36'500
        || m_options.cleanupIntervalMs <= 0) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Invalid telemetry retention period or cleanup interval.");
        }
        return false;
    }

    bool initialized = false;
    QString workerError;
    const bool invoked = QMetaObject::invokeMethod(
        m_worker,
        [this, &initialized, &workerError] {
            initialized = m_worker->initialize(&workerError);
        },
        Qt::BlockingQueuedConnection);
    if (!invoked || !initialized) {
        if (errorMessage != nullptr) {
            *errorMessage = invoked
                ? workerError
                : QStringLiteral("Cannot initialize telemetry persistence worker.");
        }
        return false;
    }

    m_started.store(true);
    return true;
}

bool AsyncTelemetryWriter::enqueue(const TelemetrySample &sample)
{
    if (!m_started.load()) {
        emit persistenceError(QStringLiteral("Telemetry persistence writer is not started."));
        return false;
    }

    qsizetype queueSize = 0;
    if (!m_queue->enqueue(sample, &queueSize)) {
        const qint64 rejectedSamples = m_rejectedSamples.fetch_add(1) + 1;
        if (rejectedSamples == 1 || rejectedSamples % 100 == 0) {
            emit persistenceError(
                QStringLiteral("Telemetry persistence queue is full; %1 samples have been rejected.")
                    .arg(rejectedSamples));
        }
        return false;
    }

    if (queueSize % m_options.batchSize == 0) {
        emit processingRequested();
    }
    return true;
}

bool AsyncTelemetryWriter::enqueueAlarm(const AlarmWrite &request)
{
    if (!m_started.load()) {
        emit persistenceError(QStringLiteral("Alarm persistence writer is not started."));
        return false;
    }
    if (m_pendingAlarms.fetch_add(1) >= m_options.maximumQueueSize) {
        m_pendingAlarms.fetch_sub(1);
        emit persistenceError(QStringLiteral("Alarm persistence queue is full."));
        return false;
    }

    // The writer joins the worker before destroying the shared counter.
    const bool queued = QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, pending = &m_pendingAlarms, request] {
            worker->persistAlarm(request);
            pending->fetch_sub(1);
        },
        Qt::QueuedConnection);
    if (!queued) {
        m_pendingAlarms.fetch_sub(1);
        emit persistenceError(QStringLiteral("Cannot queue alarm for persistence."));
    }
    return queued;
}

bool AsyncTelemetryWriter::flush(QString *errorMessage)
{
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    if (!m_started.load()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("Telemetry persistence writer is not started.");
        }
        return false;
    }

    bool flushed = false;
    QString workerError;
    const bool invoked = QMetaObject::invokeMethod(
        m_worker,
        [this, &flushed, &workerError] {
            flushed = m_worker->flushAll(&workerError);
        },
        Qt::BlockingQueuedConnection);
    if (!invoked || !flushed) {
        if (errorMessage != nullptr) {
            *errorMessage = invoked
                ? workerError
                : QStringLiteral("Cannot invoke telemetry queue flush.");
        }
        return false;
    }

    return true;
}

qsizetype AsyncTelemetryWriter::pendingSampleCount() const
{
    return m_queue->size();
}

qint64 AsyncTelemetryWriter::rejectedSampleCount() const noexcept
{
    return m_rejectedSamples.load();
}

} // namespace equipment

#include "AsyncTelemetryWriter.moc"
