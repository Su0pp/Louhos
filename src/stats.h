#pragma once
#include "instances.h"
#include <QDate>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <qqmlregistration.h>

class Accounts;

// How much was played and when, kept in playtime.json also after an instance is gone, and what Minecraft
// itself counts in each world.
class Stats : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.stats")
    Q_PROPERTY(QString range READ range WRITE setRange NOTIFY changed) // week, month, year, all
    // { total, days, longest, longestDay, streak, undated, bars: [{ label, tip, seconds }],
    //   instances: [{ id, name, seconds }], versions: [{ name, seconds }] }
    Q_PROPERTY(QVariantMap played READ played NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed) // the logs from before Louhos kept count by day
    // { worlds, time, distance, deaths, mobs, mined, crafted, jumps, lists: { mined, crafted, used, killed, killed_by, moved: [{ name, count }] } }
    Q_PROPERTY(QVariantMap counted READ counted NOTIFY countedChanged)
    Q_PROPERTY(bool counting READ counting NOTIFY countedChanged)
    Q_PROPERTY(QString instance READ instance NOTIFY countedChanged) // empty: all of them
    Q_PROPERTY(QString world READ world NOTIFY countedChanged)       // its folder; empty: all of them
public:
    Stats(InstanceStore *store, Accounts *accounts, QObject *parent = nullptr);
    QString range() const { return m_range; }
    void setRange(const QString &r) { if (r == m_range) return; m_range = r; emit changed(); }
    QVariantMap played() const { return sum(m_data, m_range, QDate::currentDate()); }
    bool reading() const { return m_reading; }
    QVariantMap counted() const { return m_counted; }
    bool counting() const { return m_counting; }
    QString instance() const { return m_instance; }
    QString world() const { return m_world; }

    // The logs of the instance one was copied from, by the ids asked for. The copy leaves them out.
    std::function<QHash<QString, QString>(const QStringList &)> elsewhere;
    void record(const Instance &i, const QDateTime &from, qint64 seconds);
    Q_INVOKABLE void look(); // the page is shown
    Q_INVOKABLE void count(const QString &instance = {}, const QString &world = {});
    Q_INVOKABLE QVariantList worldsOf(const QString &instance) const; // { value, text }, those with something counted

    QVariantMap sum(const QJsonObject &data, const QString &range, const QDate &today) const;
    // Seconds by day and version, from the first and last time in each log
    static QMap<QString, QMap<QString, qint64>> fromLogs(const QString &dir, const QString &version);
    using Numbers = QMap<QString, QMap<QString, qint64>>; // mined, crafted, ... custom, by name
    static void read(const QJsonObject &file, Numbers &into); // of any version since 1.7
    static QStringList files(const QString &world, const QStringList &players);
    static QVariantMap digest(const Numbers &n);
    static QString title(const QString &name);

signals:
    void changed();
    void countedChanged();

private:
    static QString key(const Instance &i);
    void add(const QString &key, const Instance &i, const QString &day, const QString &version, qint64 seconds);
    void save();
    InstanceStore *m_store;
    Accounts *m_accounts;
    QJsonObject m_data;
    QString m_range = QStringLiteral("month"), m_instance, m_world;
    QVariantMap m_counted;
    bool m_reading = false, m_counting = false;
    int m_gen = 0;
};
