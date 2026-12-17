/******************************************************************************
 * @file    ITelemetryWriter.h
 * @brief   Declares the asynchronous telemetry ingestion port.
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

#include "application/AlarmWrite.h"
#include "domain/TelemetrySample.h"

#include <QObject>
#include <QString>

namespace equipment {

/**
 * @brief Accepts live telemetry and alarm transitions for asynchronous persistence.
 *
 * Implementations must return from enqueue() without waiting for storage I/O.
 * Flush operations may block and are intended for controlled shutdown and
 * deterministic tests.
 */
class ITelemetryWriter : public QObject {
    Q_OBJECT

public:
    /**
     * @brief Creates an asynchronous writer port.
     *
     * @param[in] parent Parent object that owns this instance; may be nullptr.
     */
    explicit ITelemetryWriter(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

    /** @brief Destroys the telemetry writer interface. */
    ~ITelemetryWriter() override = default;

    /**
     * @brief Queues one sample without waiting for database I/O.
     *
     * @param[in] sample Normalized sample to enqueue.
     *
     * @return true when the queue accepted the sample; otherwise false.
     */
    virtual bool enqueue(const TelemetrySample &sample) = 0;

    /**
     * @brief Queues an alarm transition without waiting for SQLite.
     * @param[in] request Transition evaluated in arrival order by the worker.
     * @return true on acceptance. Rejections also emit persistenceError().
     */
    virtual bool enqueueAlarm(const AlarmWrite &request) = 0;

    /**
     * @brief Drains pending writes and reports alarm failures since the last flush.
     *
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the queue is empty and all writes succeeded;
     * otherwise false.
     */
    virtual bool flush(QString *errorMessage = nullptr) = 0;

    /**
     * @brief Returns the number of samples waiting for persistence.
     *
     * @return Current queue size.
     */
    [[nodiscard]] virtual qsizetype pendingSampleCount() const = 0;

signals:
    /** @brief Publishes the committed state of an alarm after a successful write. */
    void alarmPersisted(const equipment::Alarm &alarm);

    /**
     * @brief Reports an asynchronous queue or storage failure.
     *
     * @param[in] message Human-readable persistence diagnostic.
     */
    void persistenceError(const QString &message);
};

} // namespace equipment
