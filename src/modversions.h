#pragma once
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <qqmlregistration.h>

class InstanceStore;

// The versions there are of one mod (or pack, or shader), and what their makers say changed.
class ModVersions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.modVersions")
    Q_PROPERTY(QString project READ project NOTIFY changed)
    Q_PROPERTY(QVariantList list READ list NOTIFY changed) // newest first: { id, number, name, date, time, type, stable, games, fits }
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY notesChanged) // Markdown without pictures and HTML
    Q_PROPERTY(bool reading READ reading NOTIFY notesChanged)
public:
    ModVersions(QNetworkAccessManager *net, InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_net(net), m_store(store) {}
    QString project() const { return m_project; }
    QVariantList list() const { return m_list; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString notes() const { return m_notes; }
    bool reading() const { return m_reading; }

    Q_INVOKABLE void look(const QString &instance, const QString &kind, const QString &project);
    Q_INVOKABLE void read(const QStringList &versions); // newest first; ids at Modrinth
    static QString tidy(const QString &markdown);

signals:
    void changed();
    void notesChanged();

private:
    struct Note { QString number, date, text; };
    void show();
    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    QString m_key, m_project, m_error, m_notes;
    QVariantList m_list;
    QStringList m_wanted;
    QHash<QString, Note> m_known;
    bool m_busy = false, m_reading = false;
};
