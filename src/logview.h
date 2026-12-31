#pragma once
#include "gamelog.h"
#include <QSortFilterProxyModel>

// The lines of a log that have these words in them and are at least this serious.
class LogView : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(GameLog *log READ log WRITE setLog NOTIFY changed)
    Q_PROPERTY(QString words READ words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QString level READ level WRITE setLevel NOTIFY changed) // all, warn or error
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit LogView(QObject *parent = nullptr) : QSortFilterProxyModel(parent)
    {
        for (auto s : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved }) connect(this, s, this, &LogView::countChanged);
        connect(this, &QAbstractItemModel::modelReset, this, &LogView::countChanged);
        connect(this, &QAbstractItemModel::layoutChanged, this, &LogView::countChanged);
    }
    GameLog *log() const { return qobject_cast<GameLog *>(sourceModel()); }
    void setLog(GameLog *l) { if (l == log()) return; setSourceModel(l); emit changed(); emit countChanged(); }
    QString words() const { return m_words; }
    void setWords(const QString &w) { if (w == m_words) return; change([&] { m_words = w; m_list = w.split(u' ', Qt::SkipEmptyParts); }); emit changed(); emit countChanged(); }
    QString level() const { return m_level; }
    void setLevel(const QString &l) { if (l == m_level) return; change([&] { m_level = l; }); emit changed(); emit countChanged(); }
    int count() const { return rowCount(); }

signals:
    void changed();
    void countChanged();

protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override
    {
        const QModelIndex i = sourceModel()->index(row, 0);
        if (m_level != QLatin1String("all")) {
            const QString l = i.data(Qt::UserRole + 1).toString();
            if (l != QLatin1String("error") && !(l == QLatin1String("warn") && m_level == QLatin1String("warn"))) return false;
        }
        if (m_list.isEmpty()) return true;
        const QString t = i.data(Qt::UserRole).toString();
        return std::all_of(m_list.cbegin(), m_list.cend(), [&t](const QString &w) { return t.contains(w, Qt::CaseInsensitive); });
    }

private:
    template<class F> void change(F f)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        f();
        endFilterChange();
#else
        f();
        invalidateFilter();
#endif
    }
    QString m_words, m_level = QStringLiteral("all");
    QStringList m_list;
};
