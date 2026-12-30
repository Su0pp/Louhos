#pragma once
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <qqmlregistration.h>

class InstanceStore;

// Sets of an instance's mods: which are on and which are off, to switch between. The set in use follows
// what's switched in the list. Kept in instances/<id>/sets.json.
class ModSets : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.modSets")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY changed)
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(QString current READ current NOTIFY changed)
public:
    explicit ModSets(InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_store(store) {}
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    QStringList names() const;
    QString current() const { return m_data.value(QLatin1String("current")).toString(); }

    // Starts as a copy of what's on now, and is used from then on. The first one also makes a set of what was
    // there, called other, to come back to.
    Q_INVOKABLE void create(const QString &name, const QString &other);
    Q_INVOKABLE void use(const QString &name);
    Q_INVOKABLE void rename(const QString &name, const QString &to);
    Q_INVOKABLE void remove(const QString &name); // the one in use only when it's the last

signals:
    void changed();
    void switched(const QString &instance);
    void message(const QString &text, bool error);

private:
    struct File { QString key, path; bool on; };
    QList<File> files() const;
    QJsonObject now() const;
    void put(const QString &name, const QJsonValue &set, const QString &current);
    InstanceStore *m_store;
    QString m_instance;
    QJsonObject m_data;
};
