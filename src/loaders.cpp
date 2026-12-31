#include "loaders.h"
#include "util.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>

QVariant LoaderList::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_rows.size()) return {};
    return role == Qt::UserRole ? QVariant(m_rows.at(i.row()).version) : role == Qt::UserRole + 1 ? QVariant(m_rows.at(i.row()).stable) : QVariant();
}

QString LoaderList::title(const QString &kind)
{
    static const QHash<QString, QString> names{ { "fabric", "Fabric" }, { "neoforge", "NeoForge" }, { "forge", "Forge" }, { "quilt", "Quilt" } };
    return names.value(kind);
}

QString LoaderList::best() const { return bestOf(m_rows); }
QString LoaderList::bestOf(const QVector<Entry> &rows)
{
    for (const Entry &e : rows)
        if (e.stable) return e.version;
    return rows.isEmpty() ? QString() : rows.first().version;
}

QString LoaderList::newer(const QString &kind, const QString &game, const QString &have)
{
    if (title(kind).isEmpty() || game.isEmpty() || have.isEmpty()) return {};
    const QString key = kind + u' ' + game;
    if (!m_newest.contains(key)) {
        m_newest.insert(key, {});
        fetch(kind, game, [this, key, kind, game](int, const QByteArray &d, const QString &error, const QByteArray &promos) {
            if (error.isEmpty()) m_newest.insert(key, bestOf(parse(kind, game, d, promos)));
            emit newestChanged();
        });
    }
    const QString best = m_newest.value(key);
    return !best.isEmpty() && Util::compareVersions(best, have) > 0 ? best : QString();
}

QString LoaderList::neoForgeGame(const QString &version)
{
    const QStringList n = version.section(u'-', 0, 0).split(u'.');
    if (n.size() < 3) return {};
    if (n.at(0).toInt() < 26) {
        if (n.at(0).toInt() < 20) return {};
        return QStringLiteral("1.") + n.at(0) + (n.at(1) == QLatin1String("0") ? QString() : u'.' + n.at(1));
    }
    QString game = n.at(0) + u'.' + n.at(1);
    if (n.at(2) != QLatin1String("0")) game += u'.' + n.at(2);
    // 26.1.0.0-alpha.2+snapshot-1 is for 26.1-snapshot-1
    if (version.contains(u'+')) game += u'-' + version.section(u'+', 1);
    return game;
}

QVector<LoaderList::Entry> LoaderList::parse(const QString &kind, const QString &game, const QByteArray &list, const QByteArray &promotions)
{
    QVector<Entry> out;
    const QJsonDocument d = QJsonDocument::fromJson(list);
    if (kind == QLatin1String("fabric") || kind == QLatin1String("quilt")) {
        for (const QJsonValue &v : d.array()) {
            const QJsonObject l = v.toObject().value(QLatin1String("loader")).toObject();
            const QString ver = l.value(QLatin1String("version")).toString();
            if (!ver.isEmpty()) out << Entry{ ver, l.value(QLatin1String("stable")).toBool(!ver.contains(u'-')) };
        }
    } else if (kind == QLatin1String("neoforge")) {
        for (const QJsonValue &v : d.object().value(QLatin1String("versions")).toArray())
            if (neoForgeGame(v.toString()) == game) out << Entry{ v.toString(), !v.toString().contains(u'-') };
    } else if (kind == QLatin1String("forge")) {
        // Before 1.7.2 the installers depend on files that aren't online any more.
        if (Util::compareVersions(game, QStringLiteral("1.7.2")) < 0) return {};
        const QString good = QJsonDocument::fromJson(promotions).object().value(QLatin1String("promos")).toObject()
                                 .value(game + QStringLiteral("-recommended")).toString();
        for (const QJsonValue &v : d.object().value(game).toArray()) {
            // Named <game>-<forge>, sometimes with the game once more at the end. Kept as it is: addresses need all of it.
            const QString full = v.toString().mid(game.size() + 1);
            out << Entry{ full, !good.isEmpty() && full.section(u'-', 0, 0) == good };
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return Util::compareVersions(a.version, b.version) > 0; });
    return out;
}

QUrl LoaderList::profileUrl(const QString &kind, const QString &game, const QString &version)
{
    return QUrl((kind == QLatin1String("quilt") ? QStringLiteral("https://meta.quiltmc.org/v3") : QStringLiteral("https://meta.fabricmc.net/v2"))
                + QStringLiteral("/versions/loader/%1/%2/profile/json").arg(game, version));
}

QUrl LoaderList::installerUrl(const QString &kind, const QString &game, const QString &version)
{
    if (kind == QLatin1String("neoforge"))
        return QUrl(QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/neoforge-%1-installer.jar").arg(version));
    return QUrl(QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/%1-%2/forge-%1-%2-installer.jar").arg(game, version));
}

void LoaderList::get(const QUrl &url, const std::function<void(int, const QByteArray &, const QString &)> &then)
{
    if (m_cache.contains(url)) { then(200, m_cache.value(url), {}); return; }
    QNetworkReply *r = m_net->get(Util::request(url));
    connect(r, &QNetworkReply::finished, this, [this, r, url, then] {
        r->deleteLater();
        const QByteArray d = r->readAll();
        if (r->error() == QNetworkReply::NoError) m_cache.insert(url, d);
        then(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), d,
             r->error() == QNetworkReply::NoError ? QString() : r->errorString());
    });
}

void LoaderList::resolve(const QString &kind, const QString &game, const QString &version, QObject *context, const std::function<void(const QString &)> &then)
{
    if (kind != QLatin1String("forge")) { then(version); return; }
    QPointer<QObject> c(context);
    get(QUrl(QStringLiteral("https://files.minecraftforge.net/net/minecraftforge/forge/maven-metadata.json")), [=](int, const QByteArray &d, const QString &) {
        if (!c) return;
        for (const Entry &e : parse(kind, game, d))
            if (e.version == version || e.version.section(u'-', 0, 0) == version) { then(e.version); return; }
        then(version);
    });
}

void LoaderList::show(const QVector<Entry> &rows, const QString &error)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
    m_error = error;
    m_busy = false;
    emit changed();
}

void LoaderList::look(const QString &kind, const QString &game)
{
    if (kind == m_kind && game == m_game && m_error.isEmpty() && (m_busy || !m_rows.isEmpty())) return;
    const int gen = ++m_gen;
    m_kind = kind;
    m_game = game;
    show({});
    if (title(kind).isEmpty() || game.isEmpty()) return;
    m_busy = true;
    emit changed();

    auto finish = [this, gen, kind, game](int status, const QByteArray &d, const QString &error, const QByteArray &promos) {
        if (gen != m_gen) return;
        // Fabric and Quilt answer an unknown Minecraft version with an error of their own.
        const bool unknown = status >= 400 && status < 500;
        const QVector<Entry> rows = error.isEmpty() ? parse(kind, game, d, promos) : QVector<Entry>();
        if (!error.isEmpty() && !unknown) show({}, tr("Couldn't load the versions of %1: %2").arg(title(kind), error));
        else show(rows, rows.isEmpty() ? tr("There's no %1 for Minecraft %2.").arg(title(kind), game) : QString());
    };
    fetch(kind, game, finish);
}

void LoaderList::fetch(const QString &kind, const QString &game, const Loaded &finish)
{
    if (kind == QLatin1String("forge")) {
        const QString base = QStringLiteral("https://files.minecraftforge.net/net/minecraftforge/forge/");
        get(QUrl(base + QStringLiteral("maven-metadata.json")), [this, base, finish](int s, const QByteArray &d, const QString &e) {
            get(QUrl(base + QStringLiteral("promotions_slim.json")), [=](int, const QByteArray &p, const QString &) { finish(s, d, e, p); });
        });
        return;
    }
    const QString url = kind == QLatin1String("neoforge") ? QStringLiteral("https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge")
        : (kind == QLatin1String("quilt") ? QStringLiteral("https://meta.quiltmc.org/v3/versions/loader/") : QStringLiteral("https://meta.fabricmc.net/v2/versions/loader/")) + game;
    get(QUrl(url), [finish](int s, const QByteArray &d, const QString &e) { finish(s, d, e, {}); });
}
