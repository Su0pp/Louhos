#pragma once
#include <QObject>
#include <QVariantList>
#include <qqmlregistration.h>

class InstanceStore;

// What an instance's mods, resource packs and shaders were before each change, to go back to. The files are
// hard links into instances/<id>/.history/<time>/, so they take no room of their own while still in use.
class History : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.history")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed) // { id, why, when, version, loader, mods }, newest first
public:
    explicit History(InstanceStore *store, QObject *parent = nullptr);
    QString instance() const { return m_instance; }
    void setInstance(const QString &id) { m_instance = id; emit changed(); }
    QVariantList entries() const;
    Q_INVOKABLE void refresh() { emit changed(); }
    Q_INVOKABLE void restore(const QString &entry);

    // Any thread. what: Minecraft version and loader come from instance.json as it's saved.
    static void take(const QString &instance, const QString &why);
    static constexpr int Keep = 15;

signals:
    void changed();
    void restored(const QString &instance);
    void message(const QString &text, bool error);

private:
    InstanceStore *m_store;
    QString m_instance;
};
