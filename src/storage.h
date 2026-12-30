#pragma once
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <qqmlregistration.h>

class InstanceStore;

// What takes up space, and what of it nothing needs any more.
class Storage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.storage")
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool cleaning READ cleaning NOTIFY changed)
    Q_PROPERTY(double total READ total NOTIFY changed)
    Q_PROPERTY(double free READ free NOTIFY changed)
    Q_PROPERTY(QVariantList instances READ instances NOTIFY changed) // { id, name, size, mods, worlds, backups, shots, other }, biggest first
    Q_PROPERTY(QVariantMap common READ common NOTIFY changed)        // versions, libraries, assets, java: bytes
    Q_PROPERTY(QVariantMap spare READ spare NOTIFY changed)          // downloads, logs, undo: bytes that can go
public:
    struct Use { QString version, loader, loaderVersion; };
    explicit Storage(InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_store(store) {}
    bool busy() const { return m_busy; }
    bool cleaning() const { return m_cleaning; }
    double total() const { return m_total; }
    double free() const { return m_free; }
    QVariantList instances() const { return m_instances; }
    QVariantMap common() const { return m_common; }
    QVariantMap spare() const { return m_spare; }

    Q_INVOKABLE void scan();
    // Which of downloads, logs and undo.
    Q_INVOKABLE void clean(const QStringList &what);

    // Downloaded files no instance uses. All of them can be fetched again. Any thread.
    static QStringList unusedDownloads(const QList<Use> &uses);
    static QStringList oldLogs(const QString &instance);

signals:
    void changed();
    void message(const QString &text, bool error);

private:
    QList<Use> uses() const;
    InstanceStore *m_store;
    bool m_busy = false, m_cleaning = false;
    double m_total = 0, m_free = 0;
    QVariantList m_instances;
    QVariantMap m_common, m_spare;
    int m_gen = 0;
};
