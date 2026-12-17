/******************************************************************************
 * @file    AsyncTelemetryWriter.h
 * @brief   Declares bounded asynchronous SQLite telemetry persistence.
 *
 * @author  Zheludchenko Yehor
 * @date    2026-08-30
 * @version 0.1.0
 *
 * @copyright Copyright (c) 2026 Equipment Monitor.
 *
 * Target: Qt 6.8 or newer (C++20)
 ******************************************************************************/

#pragma once

#include "application/ITelemetryWriter.h"

#include <QThread>

#include <atomic>
#include <memory>

namespace equipment {

class TelemetryBatchQueue;
class TelemetryPersistenceWorker;

/**
 * @brief Configures asynchronous batching, queue capacity, and retention.
 */
struct AsyncTelemetryWriterOptions {
    qsizetype batchSize{128}; ///< Maximum samples written per transaction.
    qsizetype maximumQueueSize{10'000}; ///< Capacity of each independent sample and alarm queue.
    int flushIntervalMs{250}; ///< Maximum delay before a partial batch is written.
    int retentionDays{30}; ///< Rolling UTC history window in days.
    int cleanupIntervalMs{3'600'000}; ///< Delay between completed cleanup sweeps.
};

/**
 * @brief Persists telemetry batches and alarm transitions on a dedicated worker thread.
 *
 * A bounded thread-safe queue keeps enqueue() independent from SQLite latency.
 * The worker owns a separate database connection because Qt SQL connections
 * must only be used from the thread in which they were created.
 */
class AsyncTelemetryWriter final : public ITelemetryWriter {
    Q_OBJECT

public:
    /**
     * @brief Creates a stopped asynchronous SQLite writer.
     *
     * @param[in] databasePath SQLite file shared with read-side repositories.
     * @param[in] options Queue, batching, and retention settings. Invalid
     * retention periods and cleanup intervals cause start() to fail.
     * @param[in] parent Parent object that owns this instance; may be nullptr.
     */
    explicit AsyncTelemetryWriter(
        QString databasePath,
        AsyncTelemetryWriterOptions options = {},
        QObject *parent = nullptr);

    /** @brief Drains queued writes and stops the worker thread. */
    ~AsyncTelemetryWriter() override;

    /** @brief Asynchronous writers cannot be copied. */
    AsyncTelemetryWriter(const AsyncTelemetryWriter &) = delete;

    /** @brief Asynchronous writers cannot be copy-assigned. */
    AsyncTelemetryWriter &operator=(const AsyncTelemetryWriter &) = delete;

    /**
     * @brief Opens the worker-owned SQLite connection and starts its timer.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the worker is ready to accept telemetry; otherwise
     * false.
     */
    bool start(QString *errorMessage = nullptr);

    /**
     * @brief Queues one sample without waiting for database I/O.
     *
     * @param[in] sample Normalized sample to enqueue.
     *
     * @return true when the queue accepted the sample; otherwise false.
     */
    bool enqueue(const TelemetrySample &sample) override;

    /** @brief Queues an alarm independently of telemetry batching and retries. */
    bool enqueueAlarm(const AlarmWrite &request) override;

    /**
     * @brief Drains pending writes and reports alarm failures since the last flush.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the queue is empty and all writes succeeded;
     * otherwise false.
     */
    bool flush(QString *errorMessage = nullptr) override;

    /**
     * @brief Returns the number of samples waiting for persistence.
     *
     * @return Current queue size.
     */
    [[nodiscard]] qsizetype pendingSampleCount() const override;

    /**
     * @brief Returns the cumulative number of queue-capacity rejections.
     *
     * @return Total samples rejected because the bounded queue was full.
     */
    [[nodiscard]] qint64 rejectedSampleCount() const noexcept;

signals:
    /**
     * @brief Reports a successfully committed telemetry batch.
     *
     * @param[in] sampleCount Number of samples committed by the batch.
     */
    void batchPersisted(qsizetype sampleCount);

    /** @brief Requests immediate processing after a complete batch arrives. */
    void processingRequested();

private:
    AsyncTelemetryWriterOptions m_options; ///< Normalized writer configuration.
    std::unique_ptr<TelemetryBatchQueue> m_queue; ///< Shared bounded queue.
    QThread m_workerThread; ///< Dedicated SQLite writer thread.
    TelemetryPersistenceWorker *m_worker; ///< Worker owned by its thread.
    std::atomic_bool m_started{false}; ///< Indicates successful worker initialization.
    std::atomic<qsizetype> m_pendingAlarms{0}; ///< Queued and in-progress alarm requests.
    std::atomic<qint64> m_rejectedSamples{0}; ///< Cumulative queue rejections.
};

} // namespace equipment
