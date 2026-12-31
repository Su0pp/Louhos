#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QUrl>
#include <QVector>
#include <qqmlregistration.h>

class InstanceStore;

// The files in an instance's schematics folder, which Litematica and Create read.
class Schematics : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.schematics")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY loaded)
    Q_PROPERTY(int count READ count NOTIFY loaded)
    Q_PROPERTY(bool busy READ busy NOTIFY loaded)
    Q_PROPERTY(bool usable READ usable NOTIFY loaded) // one of its mods reads them
public:
    struct Item {
        QString file;               // inside the folder, like "farms/iron.litematic"
        QString author, picture;    // picture: a data: address
        int x = 0, y = 0, z = 0;
        qint64 blocks = 0, size = 0;
        QDateTime date;
    };
    explicit Schematics(InstanceStore *store, QObject *parent = nullptr);
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_list.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_list.size()); }
    bool busy() const { return m_busy; }
    bool usable() const { return m_usable; }
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void add(const QList<QUrl> &files);
    Q_INVOKABLE void pickFile();
    Q_INVOKABLE void rename(const QString &file, const QString &name); // the ending and folder stay
    Q_INVOKABLE void trash(const QString &file);
    Q_INVOKABLE void copyTo(const QString &file, const QStringList &instances);
    Q_INVOKABLE void openFolder();

    static Item read(const QString &path); // any thread
    static const QStringList &globs();

signals:
    void loaded();
    void message(const QString &text, bool error);

private:
    QString dir(const QString &id) const;
    static QString put(const QString &from, const QString &folder, QString *error); // the name it has there
    InstanceStore *m_store;
    QString m_instance;
    QVector<Item> m_list;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
    bool m_busy = false, m_usable = true;
    int m_gen = 0;
};
