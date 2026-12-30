#pragma once
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <qqmlregistration.h>

class InstanceStore;

// An instance as a Modrinth modpack (.mrpack): links to what's on Modrinth, and the rest inside.
class PackExport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.packExport")
    Q_PROPERTY(bool busy READ busy NOTIFY changed)       // looking
    Q_PROPERTY(bool writing READ writing NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int linked READ linked NOTIFY changed)    // files on Modrinth
    Q_PROPERTY(QStringList loose READ loose NOTIFY changed) // those that aren't
    Q_PROPERTY(QVariantList extras READ extras NOTIFY changed) // the rest of the game's folder: { path, folder, size, on }
public:
    PackExport(QNetworkAccessManager *net, InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_net(net), m_store(store) {}
    bool busy() const { return m_busy; }
    bool writing() const { return m_writing; }
    QString error() const { return m_error; }
    int linked() const { return int(m_links.size()); }
    QStringList loose() const { return m_loose; }
    QVariantList extras() const { return m_extras; }

    Q_INVOKABLE void look(const QString &instance);
    // Asks where to, then writes it. loose: also put the files in that aren't on Modrinth.
    Q_INVOKABLE void save(const QString &name, const QString &version, const QString &summary, const QStringList &extras, bool loose);
    void write(const QString &to, const QString &name, const QString &version, const QString &summary, const QStringList &extras, bool loose);

signals:
    void changed();
    void done(const QString &path);
    void message(const QString &text, bool error);

private:
    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    QString m_instance, m_error;
    bool m_busy = false, m_writing = false;
    QHash<QString, QJsonObject> m_links; // path -> its entry in the list
    QStringList m_loose;                 // paths
    QVariantList m_extras;
    int m_gen = 0;
};
