#pragma once
#include "content.h"
#include <QSortFilterProxyModel>

// The rows of the content list that have these words in them and are of this sort.
class ContentView : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString words READ words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QString show READ show WRITE setShow NOTIFY changed) // all, or as Content::is() knows them
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit ContentView(QObject *parent = nullptr) : QSortFilterProxyModel(parent)
    {
        for (auto s : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved }) connect(this, s, this, &ContentView::countChanged);
        connect(this, &QAbstractItemModel::modelReset, this, &ContentView::countChanged);
        connect(this, &QAbstractItemModel::layoutChanged, this, &ContentView::countChanged);
    }
    Q_INVOKABLE void of(Content *c) { setSourceModel(c); emit countChanged(); }
    QString words() const { return m_words; }
    QString show() const { return m_show; }
    int count() const { return rowCount(); }
    void setWords(const QString &w) { if (w != m_words) change([&] { m_words = w; m_list = w.split(u' ', Qt::SkipEmptyParts); }); }
    void setShow(const QString &s) { if (s != m_show) change([&] { m_show = s; }); }
signals:
    void changed();
    void countChanged();
protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override
    {
        const auto *c = qobject_cast<Content *>(sourceModel());
        if (!c || (m_show != QLatin1String("all") && !c->is(row, m_show))) return false;
        const QString t = c->data(c->index(row), Qt::UserRole + 2).toString() + u' ' + c->data(c->index(row), Qt::UserRole).toString();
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
        emit changed();
        emit countChanged();
    }
    QString m_words, m_show = QStringLiteral("all");
    QStringList m_list;
};
