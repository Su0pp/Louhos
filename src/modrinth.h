#pragma once
#include "downloader.h"
#include <QAbstractListModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <memory>
#include <qqmlregistration.h>

class Content;
class InstanceStore;

// Searching Modrinth for things that fit an instance, and installing them with what they need.
class Modrinth : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.modrinth")
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY stateChanged)
    Q_PROPERTY(bool more READ more NOTIFY stateChanged)
    Q_PROPERTY(int total READ total NOTIFY stateChanged)
    // What's looked for besides the words: sort, loader, version, side and categories. Kept for each kind until Louhos closes.
    Q_PROPERTY(QVariantMap filters READ filters NOTIFY filtersChanged)
    Q_PROPERTY(int filtering READ filtering NOTIFY filtersChanged) // how many are set; the order doesn't count
    // What can be picked for this kind: [{ key, title, several, options: [{ value, text }] }]
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
public:
    Modrinth(QNetworkAccessManager *net, InstanceStore *store, Content *content, QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_hits.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_hits.size()); }
    QString query() const { return m_query; }
    void setQuery(const QString &q);
    // After changing an instance's Minecraft version: its mods to those for the new one, and the others off.
    void follow(const QString &instance, const QHash<QString, QString> &versions, const QStringList &off);
    bool busy() const { return m_reply; }
    QString error() const { return m_error; }
    bool more() const { return m_hits.size() < m_total; }

    // Starts looking for things of this kind (mod, resourcepack, shader) that fit the instance.
    Q_INVOKABLE void open(const QString &instance, const QString &kind);
    int total() const { return m_total; }
    QVariantMap filters() const { return m_filters.value(m_kind); }
    int filtering() const;
    QVariantList groups() const;
    Q_INVOKABLE void setFilter(const QString &key, const QString &value); // empty: any
    Q_INVOKABLE void toggleCategory(const QString &name);
    Q_INVOKABLE void clearFilters(); // all but the order
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void retry() { search(true); }
    Q_INVOKABLE void install(const QString &project);
    Q_INVOKABLE void update(const QString &project); // to the version Content found
    Q_INVOKABLE void updateAll();
    Q_INVOKABLE void updateSome(const QStringList &projects);
    // This version and no other, whether the project is there already or not. lock: updates leave it alone from then on.
    Q_INVOKABLE void use(const QString &instance, const QString &kind, const QString &project, const QString &version, bool lock);
    // Well-known mods that only make the game run better. Those without a version for it are left out.
    Q_INVOKABLE void addPerformance(const QString &instance);
    Q_PROPERTY(bool updating READ updating NOTIFY stateChanged)
    bool updating() const { return m_updating > 0; }
    Q_INVOKABLE void openPage(const QString &project) const;

    struct Tag { QString name, kind, header; };
    static QJsonArray facets(const QString &kind, const QString &version, const QStringList &loaders, const QVariantMap &filters, const QVector<Tag> &tags);
    static const QVector<Tag> &usualTags(); // for when Modrinth hasn't said
    static QString tagTitle(const QString &name);
    static QStringList loadersFor(const QString &kind, const QString &loader);
    static QJsonObject newest(const QJsonArray &versions); // newest release, else the newest there is
    static QJsonObject mainFile(const QJsonObject &version);

signals:
    void queryChanged();
    void filtersChanged();
    void groupsChanged();
    void stateChanged();
    void message(const QString &text, bool error);

private:
    struct Hit { QString id, slug, title, text, author, icon; qint64 downloads = 0; };
    struct Want { QString project, version; };
    struct Job {
        QString instance, kind, project, game, world;
        QStringList loaders, off;
        bool following = false, picked = false, lock = false;
        QHash<QString, QString> set; // project -> name: several at once, each only if there's one that fits
        QStringList left;            // names of those without
        int there = 0;               // how many of them are installed already
        QVector<Want> queue;
        QSet<QString> have;
        QSet<QString> replacing; // projects being updated
        QString staging;         // everything lands here first, then moves in together
        QVector<QJsonObject> versions;
        std::unique_ptr<Downloader> dl;
    };
    using JobPtr = std::shared_ptr<Job>;
    using Reply = std::function<void(const QJsonDocument &, int status, const QString &error)>;

    void loadTags();
    void filtered(const QVariantMap &f);
    void search(bool fresh);
    void get(const QString &path, const QList<QPair<QString, QString>> &query, const Reply &then);
    void updateTo(const QHash<QString, QString> &versions);
    JobPtr updateJob(const QString &instance, const QString &kind, const QHash<QString, QString> &versions);
    void place(const JobPtr &j, QJsonObject entries, const QString &title);
    void step(const JobPtr &j);
    void take(const JobPtr &j, const QJsonObject &version);
    void fetch(const JobPtr &j);
    void end(const JobPtr &j, const QString &error, const QString &done = {});
    void touch();

    QNetworkAccessManager *m_net;
    InstanceStore *m_store;
    Content *m_content;
    QString m_world; // whose data packs
    QString m_instance, m_kind = QStringLiteral("mod"), m_query, m_error;
    QVector<Hit> m_hits;
    QHash<QString, QVariantMap> m_filters; // by kind
    QVector<Tag> m_tags;
    bool m_asked = false; // for the tags
    int m_total = 0;
    QNetworkReply *m_reply = nullptr;
    QTimer m_typing;
    QHash<QString, JobPtr> m_jobs; // instance/project
    QSet<QString> m_installed;
    int m_updating = 0;
};
