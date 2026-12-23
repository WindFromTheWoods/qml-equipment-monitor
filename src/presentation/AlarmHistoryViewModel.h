#pragma once

#include "domain/AlarmHistory.h"
#include <QObject>
#include <QThreadPool>
#include <QVariantList>
#include <functional>

namespace equipment {

/// Exposes asynchronous journal searches and page navigation to QML.
class AlarmHistoryViewModel final : public QObject {
    Q_OBJECT
    /// Display rows for the current alarm page.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    /// True while a query is pending.
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    /// Most recent search or storage error.
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    /// One-based journal page index.
    Q_PROPERTY(int pageNumber READ pageNumber NOTIFY changed)
    /// Whether older matching events remain.
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)

public:
    /// Worker callback that reads one alarm page.
    using Reader = std::function<AlarmPage(const AlarmFilter &)>;
    /// Creates a journal model backed by the supplied reader.
    explicit AlarmHistoryViewModel(Reader reader, QObject *parent = nullptr);
    /// Waits for the worker to finish before releasing its resources.
    ~AlarmHistoryViewModel() override;

    /// Returns the current page as QML role maps.
    QVariantList entries() const { return m_entries; }
    /// Returns the applied selection for export.
    AlarmFilter filter() const { return m_filter; }
    /// Reports whether a search is pending.
    bool loading() const { return m_loading; }
    /// Returns the last diagnostic or an empty string.
    QString errorMessage() const { return m_error; }
    /// Returns the current one-based position.
    int pageNumber() const { return int(m_previous.size()) + 1; }
    /// Reports whether the reader supplied a continuation cursor.
    bool hasNext() const { return m_next.has_value(); }

    /// Searches by UUID and local dates, with -1 for unrestricted severity or state.
    Q_INVOKABLE void search(const QString &deviceId, int severity, int state,
                            const QString &from, const QString &until);
    /// Loads the next older page.
    Q_INVOKABLE void nextPage();
    /// Returns to the preceding page using the stored cursor.
    Q_INVOKABLE void previousPage();
    /// Refreshes the first page when no search or error is pending.
    Q_INVOKABLE void refresh();

signals:
    /// Notifies bindings of loading, result or navigation changes.
    void changed();

private:
    /// Queues a read and applies the navigation direction on success.
    void request(AlarmFilter filter, int direction);
    Reader m_reader; ///< Injected journal reader.
    QThreadPool m_pool; ///< Single worker dedicated to journal queries.
    quint64 m_revision{0}; ///< Monotonic token for rejecting stale results.
    bool m_loading{false}; ///< Whether the latest request is in flight.
    AlarmFilter m_filter; ///< Selection and cursor for the current page.
    QList<std::optional<AlarmCursor>> m_previous; ///< Stack of earlier page positions.
    std::optional<AlarmCursor> m_next; ///< Start position for the next older page.
    QVariantList m_entries; ///< Presentation rows for the current selection.
    QString m_error; ///< Latest input validation or database error.
};

} // namespace equipment
