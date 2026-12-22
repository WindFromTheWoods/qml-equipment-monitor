/**
 * @file SqliteTelemetryRepository.h
 * @brief Declares the SQLite telemetry repository adapter.
 */

#pragma once

#include "application/ITelemetryRepository.h"

namespace equipment {

class SqliteDatabase;

/**
 * @brief Persists normalized telemetry samples in SQLite.
 */
class SqliteTelemetryRepository final : public ITelemetryRepository {
public:
    /**
     * @brief Creates a repository using an open database wrapper.
     * @param database Non-owning SQLite database pointer.
     * @param historyStart Earliest timestamp to restore, or invalid for all history.
     */
    explicit SqliteTelemetryRepository(SqliteDatabase *database, const QDateTime &historyStart = {});

    [[nodiscard]] TelemetryPage history(const TelemetryFilter &filter) const override;

    /** Own a read-only connection for one page on the calling thread. */
    static TelemetryPage readPage(const QString &path, const TelemetryFilter &filter,
                                  const QDateTime &historyStart = {});

    /**
     * @brief Deletes the oldest expired samples across all devices and metrics.
     * @param[in] cutoff Exclusive time boundary, converted to UTC.
     * @param[in] limit Maximum rows to remove in this batch, must be positive.
     * @param[out] errorMessage Optional destination for a failure diagnostic.
     * @return Number of deleted samples, or -1 on failure.
     */
    qint64 deleteExpiredBatch(
        const QDateTime &cutoff,
        int limit,
        QString *errorMessage = nullptr);

    /** @copydoc ITelemetryRepository::save */
    bool save(
        const TelemetrySample &sample,
        QString *errorMessage = nullptr) override;

    /**
     * @brief Persists multiple samples in one atomic storage transaction.
     *
     * @param[in] samples Samples to store in their supplied order.
     * @param[out] errorMessage Optional destination for a diagnostic on failure;
     * may be nullptr.
     *
     * @return true when the complete batch was committed successfully;
     * otherwise false.
     */
    bool saveBatch(
        const QList<TelemetrySample> &samples,
        QString *errorMessage = nullptr);

    /** @copydoc ITelemetryRepository::recentSamples */
    [[nodiscard]] QList<TelemetrySample> recentSamples(
        const QUuid &deviceId,
        const QString &metricKey,
        qsizetype limit,
        QString *errorMessage = nullptr) const override;

    /** @copydoc ITelemetryRepository::sampleCount */
    [[nodiscard]] qint64 sampleCount(
        const QUuid &deviceId,
        const QString &metricKey,
        QString *errorMessage = nullptr) const override;

private:
    SqliteDatabase *m_database; ///< Non-owning database wrapper pointer.
    QString m_historyStart; ///< Inclusive UTC lower bound for history reads, empty for all rows.
};

} // namespace equipment
