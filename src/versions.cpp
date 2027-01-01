#include "versions.h"
#include "util.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>

static QString cacheFile() { return Util::path(QStringLiteral("versions/list.json")); }

VersionList::VersionList(QNetworkAccessManager *net, QObject *parent) : QAbstractListModel(parent), m_net(net)
{
    QFile f(cacheFile());
    if (f.open(QIODevice::ReadOnly)) parse(f.readAll());
}

QHash<int, QByteArray> VersionList::roleNames() const
{
    return { { Qt::UserRole, "versionId" }, { Qt::UserRole + 1, "type" }, { Qt::UserRole + 2, "date" } };
}

QVariant VersionList::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_rows.size()) return {};
    const Entry &e = m_all.at(m_rows.at(i.row()));
    if (role == Qt::UserRole) return e.id;
    if (role == Qt::UserRole + 1) return e.type;
    if (role == Qt::UserRole + 2) return QLocale(QLocale::English).toString(e.released.date(), QStringLiteral("d MMM yyyy"));
    return {};
}

VersionList::Entry VersionList::find(const QString &id) const
{
    for (const Entry &e : m_all)
        if (e.id == id) return e;
    return {};
}

QString VersionList::latest(bool snapshot) const { return snapshot && !m_all.isEmpty() ? m_all.first().id : m_latest; } // newest first

void VersionList::setSearch(const QString &s) { if (s != m_search) { m_search = s; filter(); } }
void VersionList::setKind(const QString &k) { if (k != m_kind) { m_kind = k; filter(); } }

bool VersionList::parse(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    QVector<Entry> all;
    for (const QJsonValue &v : o.value(QLatin1String("versions")).toArray()) {
        const QJsonObject e = v.toObject();
        all << Entry{ e.value(QLatin1String("id")).toString(), e.value(QLatin1String("type")).toString(),
                      e.value(QLatin1String("sha1")).toString().toLower(), QUrl(e.value(QLatin1String("url")).toString()),
                      QDateTime::fromString(e.value(QLatin1String("releaseTime")).toString(), Qt::ISODate) };
    }
    if (all.isEmpty()) return false;
    m_all = all;
    m_latest = o.value(QLatin1String("latest")).toObject().value(QLatin1String("release")).toString();
    filter();
    return true;
}

void VersionList::filter()
{
    beginResetModel();
    m_rows.clear();
    for (int i = 0; i < m_all.size(); ++i) {
        const Entry &e = m_all.at(i);
        const QString kind = e.type.startsWith(QLatin1String("old_")) ? QStringLiteral("old") : e.type;
        if (kind == m_kind && e.id.contains(m_search.trimmed(), Qt::CaseInsensitive)) m_rows << i;
    }
    endResetModel();
    emit filterChanged();
}

void VersionList::refresh()
{
    if (m_busy) return;
    m_busy = true;
    m_error.clear();
    emit loaded();
    QNetworkReply *r = m_net->get(Util::request(QUrl(QStringLiteral("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"))));
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        m_busy = false;
        const QByteArray d = r->readAll();
        if (r->error() == QNetworkReply::NoError && parse(d)) Util::writeFile(cacheFile(), d);
        else m_error = r->error() == QNetworkReply::NoError ? tr("The version list couldn't be read.")
                                                            : tr("The version list couldn't be loaded: %1").arg(r->errorString());
        emit loaded();
    });
}

QStringList VersionList::releases() const
{
    QStringList out;
    for (const Entry &e : m_all) if (e.type == QLatin1String("release")) out << e.id;
    return out;
}
