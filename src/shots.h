#pragma once
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QVector>
#include <qqmlregistration.h>

// Screenshots of the instance being looked at, newest first.
class Shots : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.shots")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY loaded)
    Q_PROPERTY(int count READ count NOTIFY loaded)
public:
    explicit Shots(QObject *parent = nullptr);
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_files.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { Qt::UserRole, "path" }, { Qt::UserRole + 1, "date" } }; }
    int count() const { return int(m_files.size()); }
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString path(int row) const { return row >= 0 && row < m_files.size() ? m_files.at(row).path : QString(); }
    Q_INVOKABLE QString date(int row) const { return row >= 0 && row < m_files.size() ? m_files.at(row).date : QString(); }
    Q_INVOKABLE void copy(int row);
    Q_INVOKABLE void open(int row);
    Q_INVOKABLE void trash(int row);
    Q_INVOKABLE void openFolder();
signals:
    void loaded();
    void message(const QString &text, bool error);
private:
    struct Shot { QString path, date; bool operator==(const Shot &o) const { return path == o.path && date == o.date; } };
    QString dir() const;
    QString m_instance;
    QVector<Shot> m_files;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
};
