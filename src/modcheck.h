#pragma once
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <qqmlregistration.h>

class InstanceStore;

// Before changing an instance to another Minecraft version or loader: which of its mods have a version for it.
class ModCheck : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.modCheck")
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int ready READ ready NOTIFY changed)
    Q_PROPERTY(QStringList missing READ missing NOTIFY changed) // names of those without one
    Q_PROPERTY(QStringList unknown READ unknown NOTIFY changed) // Modrinth doesn't know them
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    ModCheck(QNetworkAccessManager *net, InstanceStore *store, QObject *parent = nullptr);
    bool busy() const { return m_waiting > 0; }
    int total() const { return m_total; }
    int ready() const { return m_ready; }
    QStringList missing() const { return m_missing; }
    QStringList unknown() const { return m_unknown; }
    QString error() const { return m_error; }

    // An empty version forgets the last one.
    Q_INVOKABLE void look(const QString &instance, const QString &version, const QString &loader);

    bool about(const QString &instance, const QString &version, const QString &loader) const { return !busy() && m_error.isEmpty() && m_key == instance + u'|' + version + u'|' + loader; }
    QHash<QString, QString> targets() const { return m_targets; } // project -> version to change to
    QStringList missingFiles() const { return m_missingFiles; }   // in mods/

signals:
    void changed();

private:
    struct Mod { QString file, name, project, versionId, sha1; };
    void askModrinth(const QStringList &hashes, bool releases, int gen);
    void found(const Mod &m, const QString &version);
    void step(int gen);
    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    QString m_key, m_error, m_game;
    QStringList m_loaders, m_missing, m_unknown, m_missingFiles;
    QHash<QString, Mod> m_left; // project -> not found yet
    QHash<QString, QString> m_targets;
    int m_total = 0, m_ready = 0, m_waiting = 0, m_gen = 0;
};
