#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QVariantList>
#include <QVector>
#include <functional>
#include <qqmlregistration.h>

class InstanceStore;

// Finds the mod behind a problem: Minecraft is started with some of the mods, the person says whether the
// problem was there, and half of what's left drops out each time. Kept in instances/<id>/hunt.json, which
// holds the mods that were on and the answers so far; everything else follows from those.
class ModHunt : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.hunt")
    Q_PROPERTY(QString instance READ instance WRITE setInstance NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)   // the mods, before the first start
    Q_PROPERTY(bool played READ played NOTIFY changed)     // started since the last answer
    Q_PROPERTY(bool crashed READ crashed NOTIFY changed)   // and it stopped with an error
    Q_PROPERTY(int step READ step NOTIFY changed)          // 1 for the first start
    Q_PROPERTY(int left READ left NOTIFY changed)          // starts to go, about
    Q_PROPERTY(int on READ on NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int suspects READ suspects NOTIFY changed)
    Q_PROPERTY(QString verdict READ verdict NOTIFY changed) // empty, mods, none (it isn't a mod), gone, unclear
    Q_PROPERTY(QVariantList found READ found NOTIFY changed) // { file, name, project, versionId, icon, along }
public:
    explicit ModHunt(InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_store(store) {}
    QString instance() const { return m_instance; }
    void setInstance(const QString &id);
    bool active() const { return !m_data.isEmpty(); }
    bool reading() const { return m_reading == m_instance && !m_reading.isEmpty(); }
    bool played() const { return m_data.value(QLatin1String("played")).toBool(); }
    bool crashed() const { return m_data.value(QLatin1String("crashed")).toBool(); }
    int step() const { return int(m_data.value(QLatin1String("answers")).toArray().size()) + 1; }
    int left() const { return m_now.left; }
    int on() const { return int(m_now.on.size()); }
    int total() const { return int(m_data.value(QLatin1String("mods")).toArray().size()); }
    int suspects() const { return m_now.suspects; }
    QString verdict() const { return m_now.verdict; }
    QVariantList found() const;

    Q_INVOKABLE void start(const QString &id);
    Q_INVOKABLE void answer(bool there); // was the problem there?
    Q_INVOKABLE void back();             // takes the last answer back
    // Every mod is on again, as before; except the ones to switch off, and those that can't do without them (along).
    Q_INVOKABLE void stop(const QStringList &off = {});
    void ended(const QString &id, bool crashed); // Minecraft was closed

    static QString file(const QString &id);
    static bool running(const QString &id);

    struct Now {
        QSet<int> on;        // to start with
        QString verdict;
        QVector<int> found;
        int left = 0, suspects = 0;
    };
    // needs: for each mod, those that have to be on with it. The order matters: needed ones first.
    static Now work(const QVector<QVector<int>> &needs, const QVector<bool> &answers);
    // The mods of a folder that are on, in that order: { file, name, project, versionId, icon, needs }
    static QJsonArray gather(const QString &id, const QString &mods);

signals:
    void changed();
    void switched(const QString &instance);
    void finished(const QString &instance); // Minecraft was closed: the page can ask
    void message(const QString &text, bool error);

private:
    QSet<int> dependents(int mod) const;
    void think();
    bool save();
    void apply(const std::function<bool(int)> &on);
    InstanceStore *m_store;
    QString m_instance, m_reading;
    QJsonObject m_data;
    Now m_now;
};
