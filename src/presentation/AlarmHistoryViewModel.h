#pragma once

#include "domain/AlarmHistory.h"
#include <QObject>
#include <QThreadPool>
#include <QVariantList>
#include <functional>

namespace equipment {

class AlarmHistoryViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(int pageNumber READ pageNumber NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)

public:
    using Reader = std::function<AlarmPage(const AlarmFilter &)>;
    explicit AlarmHistoryViewModel(Reader reader, QObject *parent = nullptr);
    ~AlarmHistoryViewModel() override;

    QVariantList entries() const { return m_entries; }
    AlarmFilter filter() const { return m_filter; }
    bool loading() const { return m_loading; }
    QString errorMessage() const { return m_error; }
    int pageNumber() const { return int(m_previous.size()) + 1; }
    bool hasNext() const { return m_next.has_value(); }

    Q_INVOKABLE void search(const QString &deviceId, int severity, int state,
                            const QString &from, const QString &until);
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void previousPage();
    Q_INVOKABLE void refresh();

signals:
    void changed();

private:
    void request(AlarmFilter filter, int direction);
    Reader m_reader;
    QThreadPool m_pool;
    quint64 m_revision{0};
    bool m_loading{false};
    AlarmFilter m_filter;
    QList<std::optional<AlarmCursor>> m_previous;
    std::optional<AlarmCursor> m_next;
    QVariantList m_entries;
    QString m_error;
};

} // namespace equipment
