#include "modrinth.h"
#include "content.h"
#include "history.h"
#include "instances.h"
#include "loaders.h"
#include "packorder.h"
#include "util.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>

static constexpr int Page = 30;
static QString list(const QStringList &l) { return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(l)).toJson(QJsonDocument::Compact)); }

Modrinth::Modrinth(QNetworkAccessManager *net, InstanceStore *store, Content *content, QObject *parent)
    : QAbstractListModel(parent), m_net(net), m_store(store), m_content(content), m_tags(usualTags())
{
    m_typing.setSingleShot(true);
    m_typing.setInterval(300);
    connect(&m_typing, &QTimer::timeout, this, [this] { search(true); });
    connect(content, &Content::loaded, this, &Modrinth::touch);
}

QHash<int, QByteArray> Modrinth::roleNames() const
{
    return { { Qt::UserRole, "project" }, { Qt::UserRole + 1, "title" }, { Qt::UserRole + 2, "text" }, { Qt::UserRole + 3, "author" },
             { Qt::UserRole + 4, "icon" }, { Qt::UserRole + 5, "downloads" }, { Qt::UserRole + 6, "progress" } };
}

QVariant Modrinth::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_hits.size()) return {};
    const Hit &h = m_hits.at(i.row());
    switch (role - Qt::UserRole) {
    case 0: return h.id;
    case 1: return h.title;
    case 2: return h.text;
    case 3: return h.author;
    case 4: return h.icon;
    case 5: return h.downloads;
    case 6: return m_jobs.contains(m_instance + u'/' + h.id) ? QStringLiteral("installing")
                 : m_installed.contains(h.id) ? QStringLiteral("installed") : QString();
    }
    return {};
}

void Modrinth::touch()
{
    m_installed = Content::installedProjects(m_instance, m_world);
    if (!m_hits.isEmpty()) emit dataChanged(index(0), index(int(m_hits.size()) - 1), { Qt::UserRole + 6 });
}

void Modrinth::get(const QString &path, const QList<QPair<QString, QString>> &query, const Reply &then)
{
    QByteArray q;
    for (const auto &i : query) q += (q.isEmpty() ? "" : "&") + QUrl::toPercentEncoding(i.first) + '=' + QUrl::toPercentEncoding(i.second);
    QUrl u(QStringLiteral("https://api.modrinth.com/v2/") + path);
    if (!q.isEmpty()) u.setQuery(QString::fromLatin1(q));
    QNetworkReply *r = m_net->get(Util::request(u));
    if (path == QLatin1String("search")) m_reply = r;
    connect(r, &QNetworkReply::finished, this, [this, r, then] {
        r->deleteLater();
        if (m_reply == r) m_reply = nullptr;
        if (r->error() == QNetworkReply::OperationCanceledError && r->property("dropped").toBool()) return;
        then(QJsonDocument::fromJson(r->readAll()), r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
             r->error() == QNetworkReply::NoError ? QString() : tr("Couldn't reach Modrinth: %1").arg(r->errorString()));
    });
}

QStringList Modrinth::loadersFor(const QString &kind, const QString &loader)
{
    if (kind == QLatin1String("resourcepack")) return { QStringLiteral("minecraft") };
    if (kind == QLatin1String("datapack")) return { QStringLiteral("datapack") };
    if (kind == QLatin1String("shader")) return { QStringLiteral("iris"), QStringLiteral("optifine") };
    if (loader == QLatin1String("quilt")) return { QStringLiteral("quilt"), QStringLiteral("fabric") }; // Quilt runs Fabric's mods
    return { loader };
}

void Modrinth::open(const QString &instance, const QString &kind)
{
    if (kind != QLatin1String("modpack") && !m_store->find(instance)) return;
    m_instance = instance;
    m_kind = kind;
    m_world = kind == QLatin1String("datapack") ? m_content->world() : QString();
    m_query.clear();
    emit queryChanged();
    emit filtersChanged();
    emit groupsChanged();
    loadTags();
    search(true);
}

void Modrinth::setQuery(const QString &q)
{
    if (q == m_query) return;
    m_query = q;
    emit queryChanged();
    m_typing.start();
}

// ---- Filters

const QVector<Modrinth::Tag> &Modrinth::usualTags()
{
    static const QVector<Tag> all = [] {
        QVector<Tag> t;
        const auto add = [&t](const char *kind, const char *header, const char *names) {
            for (const QString &n : QString::fromLatin1(names).split(u' ')) t << Tag{ n, QLatin1String(kind), QLatin1String(header) };
        };
        add("mod", "categories", "adventure cursed decoration economy equipment food game-mechanics library magic management minigame mobs optimization social storage technology transportation utility worldgen");
        add("modpack", "categories", "adventure challenging combat kitchen-sink lightweight magic multiplayer optimization quests technology");
        add("resourcepack", "categories", "combat cursed decoration modded realistic simplistic themed tweaks utility vanilla-like");
        add("resourcepack", "features", "audio blocks core-shaders entities environment equipment fonts gui items locale models");
        add("resourcepack", "resolutions", "8x- 16x 32x 48x 64x 128x 256x 512x+");
        add("shader", "categories", "cartoon cursed fantasy realistic semi-realistic vanilla-like");
        add("shader", "features", "atmosphere bloom colored-lighting foliage path-tracing pbr reflections shadows");
        add("shader", "performance impact", "potato low medium high screenshot");
        return t;
    }();
    return all;
}

QString Modrinth::tagTitle(const QString &name)
{
    static const QHash<QString, QString> special{ { "gui", "GUI" }, { "pbr", "PBR" }, { "worldgen", tr("World generation") }, { "locale", tr("Language") }, { "8x-", tr("8x or less") }, { "512x+", tr("512x or more") }, { "screenshot", tr("For screenshots") }, { "potato", tr("Very low") } };
    if (special.contains(name)) return special.value(name);
    QString s = name;
    if (!s.endsWith(QLatin1String("-like")) && !s.startsWith(QLatin1String("semi-"))) s.replace(u'-', u' ');
    if (!s.isEmpty()) s[0] = s.at(0).toUpper();
    return s;
}

void Modrinth::loadTags()
{
    if (m_asked) return;
    m_asked = true;
    get(QStringLiteral("tag/category"), {}, [this](const QJsonDocument &d, int, const QString &error) {
        QVector<Tag> all;
        for (const QJsonValue &v : d.array()) {
            const QJsonObject o = v.toObject();
            const Tag t{ o.value(QLatin1String("name")).toString(), o.value(QLatin1String("project_type")).toString(), o.value(QLatin1String("header")).toString() };
            if (!t.name.isEmpty() && !t.header.isEmpty()) all << t;
        }
        if (!error.isEmpty() || all.isEmpty()) { m_asked = false; return; } // next time
        m_tags = all;
        emit groupsChanged();
    });
}

// Data packs are sorted like mods there.
static QString tagKind(const QString &kind) { return kind == QLatin1String("datapack") ? QStringLiteral("mod") : kind; }
// A pack has all its features, but of these any will do.
static bool either(const QString &header) { return header == QLatin1String("resolutions") || header == QLatin1String("performance impact"); }

QJsonArray Modrinth::facets(const QString &kind, const QString &version, const QStringList &loaders, const QVariantMap &f, const QVector<Tag> &tags)
{
    // Each list is joined by "or", and the lists by "and".
    QJsonArray out{ QJsonArray{ QStringLiteral("project_type:") + kind } };
    const QString v = version.isEmpty() ? f.value(QStringLiteral("version")).toString() : version, loader = f.value(QStringLiteral("loader")).toString(), side = f.value(QStringLiteral("side")).toString();
    if (!v.isEmpty()) out << QJsonArray{ QStringLiteral("versions:") + v };
    if (!loaders.isEmpty()) {
        QJsonArray any;
        for (const QString &l : loaders) any << QStringLiteral("categories:") + l;
        out << any;
    } else if (!loader.isEmpty()) out << QJsonArray{ QStringLiteral("categories:") + loader };
    if (!side.isEmpty()) {
        const QStringList alone{ QStringLiteral("client_or_server"), QStringLiteral("client_or_server_prefers_both") };
        const QStringList kinds = side == QLatin1String("client") ? QStringList{ QStringLiteral("client_only"), QStringLiteral("client_only_server_optional") } + alone
                                : side == QLatin1String("server") ? QStringList{ QStringLiteral("server_only"), QStringLiteral("server_only_client_optional"), QStringLiteral("dedicated_server_only") } + alone
                                                                  : QStringList{ QStringLiteral("client_and_server") };
        QJsonArray any;
        for (const QString &k : kinds) any << QStringLiteral("environment:") + k;
        out << any;
    }
    QMap<QString, QJsonArray> together;
    for (const QString &c : f.value(QStringLiteral("categories")).toStringList()) {
        const auto t = std::find_if(tags.cbegin(), tags.cend(), [&](const Tag &x) { return x.name == c && x.kind == tagKind(kind); });
        if (t != tags.cend() && either(t->header)) together[t->header] << QStringLiteral("categories:") + c;
        else out << QJsonArray{ QStringLiteral("categories:") + c };
    }
    for (const QJsonArray &a : std::as_const(together)) out << a;
    return out;
}

int Modrinth::filtering() const
{
    const QVariantMap f = filters();
    int n = int(f.value(QStringLiteral("categories")).toStringList().size());
    for (const char *k : { "loader", "version", "side" }) n += !f.value(QLatin1String(k)).toString().isEmpty();
    return n;
}

QVariantList Modrinth::groups() const
{
    QVariantList out;
    const auto option = [](const QString &value, const QString &text) { return QVariant(QVariantMap{ { "value", value }, { "text", text } }); };
    const auto group = [&out](const QString &key, const QString &title, const QVariantList &options) { out << QVariantMap{ { "key", key }, { "title", title }, { "options", options } }; };
    // In an instance, its own version and loader decide what fits.
    if (m_kind == QLatin1String("modpack")) {
        QVariantList l;
        for (const char *k : { "fabric", "neoforge", "forge", "quilt" }) l << option(QLatin1String(k), LoaderList::title(QLatin1String(k)));
        group(QStringLiteral("loader"), tr("Mod loader"), l);
    } else if (m_kind == QLatin1String("shader"))
        group(QStringLiteral("loader"), tr("Made for"), { option(QStringLiteral("iris"), QStringLiteral("Iris")), option(QStringLiteral("optifine"), QStringLiteral("OptiFine")), option(QStringLiteral("canvas"), QStringLiteral("Canvas")), option(QStringLiteral("vanilla"), tr("No mod")) });
    else if (m_kind == QLatin1String("mod"))
        group(QStringLiteral("side"), tr("Works on"), { option(QStringLiteral("client"), tr("Client alone")), option(QStringLiteral("server"), tr("Server alone")), option(QStringLiteral("both"), tr("Needs both")) });
    static const QHash<QString, QString> titles{ { "categories", tr("Categories") }, { "features", tr("Features") }, { "resolutions", tr("Resolution") }, { "performance impact", tr("Performance impact") } };
    QStringList headers;
    for (const Tag &t : m_tags) if (t.kind == tagKind(m_kind) && !headers.contains(t.header)) headers << t.header;
    std::stable_sort(headers.begin(), headers.end(), [](const QString &a, const QString &) { return a == QLatin1String("categories"); });
    for (const QString &h : std::as_const(headers)) {
        QVector<Tag> in;
        for (const Tag &t : m_tags) if (t.kind == tagKind(m_kind) && t.header == h) in << t;
        static const QStringList impact{ QStringLiteral("potato"), QStringLiteral("low"), QStringLiteral("medium"), QStringLiteral("high"), QStringLiteral("screenshot") };
        static const QRegularExpression size(QStringLiteral("^\\d+"));
        std::stable_sort(in.begin(), in.end(), [&h](const Tag &a, const Tag &b) {
            if (h == QLatin1String("resolutions")) return size.match(a.name).captured().toInt() < size.match(b.name).captured().toInt();
            if (h == QLatin1String("performance impact")) return impact.indexOf(a.name) < impact.indexOf(b.name);
            return tagTitle(a.name) < tagTitle(b.name);
        });
        QVariantList o;
        for (const Tag &t : std::as_const(in)) o << option(t.name, tagTitle(t.name));
        group(QStringLiteral("categories"), titles.value(h, tagTitle(h)), o);
    }
    return out;
}

void Modrinth::filtered(const QVariantMap &f)
{
    if (f == filters()) return;
    m_filters.insert(m_kind, f);
    emit filtersChanged();
    search(true);
}

void Modrinth::setFilter(const QString &key, const QString &value)
{
    QVariantMap f = filters();
    if (value.isEmpty()) f.remove(key);
    else f.insert(key, value);
    filtered(f);
}

void Modrinth::toggleCategory(const QString &name)
{
    QVariantMap f = filters();
    QStringList c = f.value(QStringLiteral("categories")).toStringList();
    if (!c.removeAll(name)) c << name;
    if (c.isEmpty()) f.remove(QStringLiteral("categories"));
    else f.insert(QStringLiteral("categories"), c);
    filtered(f);
}

void Modrinth::clearFilters()
{
    const QVariant sort = filters().value(QStringLiteral("sort"));
    filtered(sort.isValid() ? QVariantMap{ { "sort", sort } } : QVariantMap());
}

void Modrinth::loadMore() { if (more() && !m_reply && m_error.isEmpty()) search(false); }

void Modrinth::search(bool fresh)
{
    m_typing.stop();
    if (m_reply) {
        m_reply->setProperty("dropped", true);
        m_reply->abort();
        m_reply = nullptr;
    }
    const bool packs = m_kind == QLatin1String("modpack");
    const Instance *i = m_store->find(m_instance);
    if (!i && !packs) return;
    if (fresh) {
        beginResetModel();
        m_hits.clear();
        m_total = 0;
        endResetModel();
        touch();
    }
    m_error.clear();
    const QVariantMap f = filters();
    const QJsonArray facets = Modrinth::facets(m_kind, packs ? QString() : i->version, m_kind == QLatin1String("mod") ? loadersFor(m_kind, i->loader) : QStringList(), f, m_tags);
    const QString sort = f.value(QStringLiteral("sort")).toString();
    get(QStringLiteral("search"), { { "query", m_query.trimmed() }, { "facets", QString::fromUtf8(QJsonDocument(facets).toJson(QJsonDocument::Compact)) },
                                   { "index", !sort.isEmpty() ? sort : m_query.trimmed().isEmpty() ? "downloads" : "relevance" },
                                   { "offset", QString::number(m_hits.size()) }, { "limit", QString::number(Page) } },
        [this](const QJsonDocument &d, int, const QString &error) {
        m_error = error;
        const QJsonArray hits = d.object().value(QLatin1String("hits")).toArray();
        if (error.isEmpty()) m_total = hits.isEmpty() ? int(m_hits.size()) : d.object().value(QLatin1String("total_hits")).toInt();
        if (!hits.isEmpty()) {
            beginInsertRows({}, int(m_hits.size()), int(m_hits.size() + hits.size()) - 1);
            for (const QJsonValue &v : hits) {
                const QJsonObject o = v.toObject();
                auto s = [&o](const char *k) { return o.value(QLatin1String(k)).toString(); };
                m_hits << Hit{ s("project_id"), s("slug"), s("title"), s("description"), s("author"), s("icon_url"), o.value(QLatin1String("downloads")).toInteger() };
            }
            endInsertRows();
        }
        emit stateChanged();
    });
    emit stateChanged();
}

void Modrinth::openPage(const QString &project) const { QDesktopServices::openUrl(QUrl(QStringLiteral("https://modrinth.com/project/") + project)); }

// ---- Installing

QJsonObject Modrinth::newest(const QJsonArray &versions)
{
    QJsonObject best;
    auto better = [](const QJsonObject &a, const QJsonObject &b) {
        const bool ar = a.value(QLatin1String("version_type")).toString() == QLatin1String("release"),
                   br = b.value(QLatin1String("version_type")).toString() == QLatin1String("release");
        if (ar != br) return ar;
        return a.value(QLatin1String("date_published")).toString() > b.value(QLatin1String("date_published")).toString();
    };
    for (const QJsonValue &v : versions)
        if (best.isEmpty() || better(v.toObject(), best)) best = v.toObject();
    return best;
}

QJsonObject Modrinth::mainFile(const QJsonObject &version)
{
    const QJsonArray files = version.value(QLatin1String("files")).toArray();
    for (const QJsonValue &f : files)
        if (f.toObject().value(QLatin1String("primary")).toBool()) return f.toObject();
    return files.first().toObject();
}

void Modrinth::install(const QString &project)
{
    const Instance *i = m_store->find(m_instance);
    const QString key = m_instance + u'/' + project;
    if (!i || m_jobs.contains(key)) return;
    auto j = std::make_shared<Job>();
    j->instance = m_instance;
    j->kind = m_kind;
    j->project = project;
    j->game = i->version;
    j->loaders = loadersFor(m_kind, i->loader);
    j->world = m_world;
    j->have = Content::installedProjects(m_instance, j->world);
    j->have.remove(project);
    j->queue << Want{ project, {} };
    m_jobs.insert(key, j);
    touch();
    step(j);
}

void Modrinth::update(const QString &project)
{
    const auto l = m_content->updateList();
    if (l.contains(project)) updateTo({ { project, l.value(project).version } });
}

void Modrinth::updateAll()
{
    QHash<QString, QString> all;
    const auto l = m_content->updateList();
    for (auto it = l.begin(); it != l.end(); ++it) all.insert(it.key(), it.value().version);
    if (!all.isEmpty()) updateTo(all);
}

void Modrinth::updateSome(const QStringList &projects)
{
    QHash<QString, QString> some;
    const auto l = m_content->updateList();
    for (const QString &p : projects) if (l.contains(p)) some.insert(p, l.value(p).version);
    if (!some.isEmpty()) updateTo(some);
}

void Modrinth::use(const QString &instance, const QString &kind, const QString &project, const QString &version, bool lock)
{
    const JobPtr j = updateJob(instance, kind, { { project, version } });
    if (!j) { emit message(tr("Others are being updated. Try again when that's done."), true); return; }
    j->picked = true;
    j->lock = lock;
    step(j);
}

void Modrinth::addPerformance(const QString &instance)
{
    const Instance *i = m_store->find(instance);
    const QString project = QStringLiteral("performance"), key = instance + u'/' + project;
    if (!i || i->loader.isEmpty() || m_jobs.contains(key)) return;
    auto j = std::make_shared<Job>();
    j->instance = instance;
    j->kind = QStringLiteral("mod");
    j->project = project;
    j->game = i->version;
    j->loaders = loadersFor(j->kind, i->loader);
    j->have = Content::installedProjects(instance);
    // Sodium was never made for Forge; Embeddium is the same idea for it.
    const std::pair<const char *, const char *> all[] = { i->loader == QLatin1String("forge") ? std::pair("sk9rgfiA", "Embeddium") : std::pair("AANobbMI", "Sodium"), { "gvQqBUqZ", "Lithium" },
        { "uXXizFIs", "FerriteCore" }, { "NNAgCjsB", "Entity Culling" }, { "5ZwdcRci", "ImmediatelyFast" }, { "nmDcB62a", "ModernFix" } };
    const QStringList ids = m_content->modIds(instance);
    for (const auto &[id, name] : all) {
        const QString p = QLatin1String(id);
        if (i->loader == QLatin1String("forge") && p == QLatin1String("gvQqBUqZ")) continue;
        // Files from elsewhere are only known by the ID in them.
        if (j->have.contains(p) || ids.contains(QString::fromLatin1(name).remove(u' ').toLower())) { j->have.insert(p); ++j->there; continue; }
        j->set.insert(p, QLatin1String(name));
        j->queue << Want{ p, {} };
    }
    if (j->queue.isEmpty()) { emit message(tr("All of the performance mods are installed already."), false); return; }
    m_jobs.insert(key, j);
    touch();
    emit message(tr("Getting the performance mods"), false);
    step(j);
}

Modrinth::JobPtr Modrinth::updateJob(const QString &instance, const QString &kind, const QHash<QString, QString> &versions)
{
    const Instance *i = m_store->find(instance);
    if (!i || m_updating > 0) return {}; // one at a time: they may need the same things
    auto j = std::make_shared<Job>();
    j->instance = i->id;
    j->kind = kind;
    j->project = QStringLiteral("update");
    j->game = i->version;
    j->loaders = loadersFor(j->kind, i->loader);
    j->world = kind == QLatin1String("datapack") ? m_content->world() : QString();
    j->have = Content::installedProjects(i->id, j->world);
    for (auto it = versions.begin(); it != versions.end(); ++it) {
        j->replacing.insert(it.key());
        j->have.remove(it.key());
        j->queue << Want{ it.key(), it.value() };
    }
    ++m_updating;
    m_jobs.insert(j->instance + u'/' + j->project, j);
    emit stateChanged();
    return j;
}

void Modrinth::updateTo(const QHash<QString, QString> &versions)
{
    if (const JobPtr j = updateJob(m_content->instance(), m_content->kind(), versions)) step(j);
}

void Modrinth::follow(const QString &instance, const QHash<QString, QString> &versions, const QStringList &off)
{
    const JobPtr j = updateJob(instance, QStringLiteral("mod"), versions);
    if (!j) { emit message(tr("The mods weren't changed, since others were being updated."), true); return; }
    j->following = true;
    j->off = off;
    if (versions.isEmpty()) place(j, {}, {});
    else step(j);
}

void Modrinth::step(const JobPtr &j)
{
    if (j->queue.isEmpty()) {
        if (j->versions.isEmpty() && !j->set.isEmpty()) {
            j->left.sort();
            if (j->there) end(j, {}, tr("Every performance mod that's out for Minecraft %1 is installed already. No version yet: %2.").arg(j->game, j->left.join(QStringLiteral(", "))));
            else end(j, tr("None of the performance mods has a version for Minecraft %1.").arg(j->game));
        }
        else fetch(j);
        return;
    }
    const Want w = j->queue.takeFirst();
    if (!w.project.isEmpty() && j->have.contains(w.project)) { step(j); return; }
    if (!w.version.isEmpty()) {
        get(QStringLiteral("version/") + w.version, {}, [this, j](const QJsonDocument &d, int, const QString &e) {
            if (!e.isEmpty()) end(j, e);
            else take(j, d.object());
        });
        return;
    }
    get(QStringLiteral("project/%1/version").arg(w.project), { { "loaders", list(j->loaders) }, { "game_versions", list({ j->game }) }, { "include_changelog", "false" } },
        [this, j, w](const QJsonDocument &d, int, const QString &e) {
        if (!e.isEmpty()) { end(j, e); return; }
        const QJsonObject v = newest(d.array());
        if (!v.isEmpty()) { take(j, v); return; }
        if (j->set.contains(w.project)) { j->left << j->set.value(w.project); step(j); return; }
        if (w.project == j->project) { end(j, tr("There's no version of it for Minecraft %1.").arg(j->game)); return; }
        // Say what's missing by name.
        get(QStringLiteral("project/") + w.project, {}, [this, j, w](const QJsonDocument &d, int, const QString &) {
            end(j, tr("It needs %1, which has no version for Minecraft %2.").arg(d.object().value(QLatin1String("title")).toString(w.project), j->game));
        });
    });
}

void Modrinth::take(const JobPtr &j, const QJsonObject &v)
{
    const QString project = v.value(QLatin1String("project_id")).toString();
    if (project.isEmpty()) { end(j, tr("Modrinth sent something unreadable.")); return; }
    if (!j->have.contains(project)) {
        j->have.insert(project);
        j->versions << v;
        for (const QJsonValue &x : v.value(QLatin1String("dependencies")).toArray()) {
            const QJsonObject d = x.toObject();
            const Want w{ d.value(QLatin1String("project_id")).toString(), d.value(QLatin1String("version_id")).toString() };
            if (d.value(QLatin1String("dependency_type")).toString() == QLatin1String("required") && !(w.project.isEmpty() && w.version.isEmpty()))
                j->queue << w;
        }
    }
    step(j);
}

// Puts the new files in place. Older ones of the same project go to the Trash, and one that was
// switched off stays off. Returns the name of a file that didn't work.
//
// The same mod can be there without that project, dropped in by hand. What was asked for replaces it; what
// only came along because something needs it doesn't, and is taken out of entries.
static QString moveIn(const QString &game, const QString &staging, QJsonObject &entries, const QSet<QString> &asked)
{
    static const QString off = QStringLiteral(".disabled");
    const QString instance = QFileInfo(QFileInfo(game).path()).fileName();
    QJsonObject idx = Content::readIndex(instance);
    QString wrong;
    QMultiHash<QString, QString> there; // mod id -> file in mods/
    for (const QString &f : QDir(game + QStringLiteral("/mods")).entryList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled") }, QDir::Files))
        if (const QString mod = Content::known(game + QStringLiteral("/mods/") + f, QStringLiteral("mod")).modId; !mod.isEmpty()) there.insert(mod, f);
    for (const QString &rel : entries.keys()) {
        const QString project = entries.value(rel).toObject().value(QLatin1String("project")).toString();
        bool disabled = false;
        if (rel.startsWith(QLatin1String("mods/"))) {
            bool enough = false;
            for (const QString &f : there.values(Content::read(staging + u'/' + rel, QStringLiteral("mod")).modId)) {
                const QString key = QStringLiteral("mods/") + (f.endsWith(off) ? f.chopped(off.size()) : f);
                if (idx.value(key).toObject().value(QLatin1String("project")).toString() == project) continue; // below
                if (!asked.contains(project)) { enough = enough || !f.endsWith(off); continue; }
                disabled = f.endsWith(off);
                Util::trash(game + QStringLiteral("/mods/") + f);
                idx.remove(key);
            }
            if (enough) { entries.remove(rel); continue; }
        }
        for (const QString &key : idx.keys()) {
            if (idx.value(key).toObject().value(QLatin1String("project")).toString() != project || QFileInfo(key).path() != QFileInfo(rel).path()) continue;
            for (const QString &file : { game + u'/' + key, game + u'/' + key + off })
                if (QFileInfo::exists(file)) {
                    disabled = file.endsWith(off);
                    if (key.startsWith(QLatin1String("resourcepacks/"))) PackOrder::rename(game, QFileInfo(key).fileName(), QFileInfo(rel).fileName());
                    Util::trash(file);
                }
            idx.remove(key);
        }
        const QString to = game + u'/' + rel + (disabled ? off : QString());
        QDir().mkpath(QFileInfo(to).path());
        if (QFileInfo::exists(to)) Util::trash(to);
        if (!QFile::rename(staging + u'/' + rel, to) && wrong.isEmpty()) wrong = rel;
    }
    Util::writeJson(Content::indexFile(instance), idx);
    return wrong;
}

// Some publish a data pack and the same thing as a mod in one version.
static QJsonObject zipFile(const QJsonObject &version)
{
    for (const QJsonValue &f : version.value(QLatin1String("files")).toArray())
        if (f.toObject().value(QLatin1String("filename")).toString().endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) return f.toObject();
    return Modrinth::mainFile(version);
}

void Modrinth::fetch(const JobPtr &j)
{
    QStringList ids;
    for (const QJsonObject &v : std::as_const(j->versions)) ids << v.value(QLatin1String("project_id")).toString();
    j->staging = Util::path(QStringLiteral("instances/%1/.staging-%2").arg(j->instance, j->project));
    get(QStringLiteral("projects"), { { "ids", list(ids) } }, [this, j](const QJsonDocument &d, int, const QString &e) {
        if (!e.isEmpty()) { end(j, e); return; }
        QHash<QString, QJsonObject> projects;
        for (const QJsonValue &v : d.array()) projects.insert(v.toObject().value(QLatin1String("id")).toString(), v.toObject());
        QVector<FileTask> tasks;
        QJsonObject entries;
        QString title;
        for (const QJsonObject &v : std::as_const(j->versions)) {
            const QString pid = v.value(QLatin1String("project_id")).toString();
            const QJsonObject p = projects.value(pid), f = j->world.isEmpty() ? mainFile(v) : zipFile(v);
            const QString type = !j->world.isEmpty() || pid == j->project || j->replacing.contains(pid) ? j->kind : p.value(QLatin1String("project_type")).toString(QStringLiteral("mod"));
            const QString name = f.value(QLatin1String("filename")).toString(), rel = Content::folder(type, j->world) + u'/' + name;
            FileTask t;
            t.url = QUrl(f.value(QLatin1String("url")).toString());
            t.path = name.contains(u'/') ? QString() : Util::safeJoin(j->staging + u'/' + Content::folder(type, j->world), name);
            t.sha1 = f.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().toLower();
            t.size = f.value(QLatin1String("size")).toInteger(-1);
            if (t.path.isEmpty() || t.url.scheme() != QLatin1String("https") || !Util::isSha1(t.sha1)) { end(j, tr("Modrinth sent something unreadable.")); return; }
            if (pid == j->project) title = p.value(QLatin1String("title")).toString(name);
            tasks << t;
            entries.insert(rel, Content::indexEntry(v, p, t.sha1));
        }
        j->dl = std::make_unique<Downloader>(m_net);
        connect(j->dl.get(), &Downloader::failed, this, [this, j](const QString &m) { end(j, m); });
        connect(j->dl.get(), &Downloader::finished, this, [this, j, entries, title] { place(j, entries, title); });
        j->dl->start(tasks);
    });
}

void Modrinth::place(const JobPtr &j, QJsonObject entries, const QString &title)
{
    if (!m_store->find(j->instance)) { end(j, {}); return; } // deleted meanwhile
    const QString game = Util::path(QStringLiteral("instances/%1/minecraft").arg(j->instance));
    QSet<QString> asked = j->replacing;
    asked.insert(j->project);
    QString one;
    for (const QJsonValue &e : std::as_const(entries))
        if (j->replacing.contains(e.toObject().value(QLatin1String("project")).toString())) one = e.toObject().value(QLatin1String("title")).toString();
    if (!j->following && j->world.isEmpty()) // that one was kept before the version changed
        History::take(j->instance, !j->set.isEmpty() ? tr("Before adding performance mods") : j->picked ? tr("Before changing the version of %1").arg(one) : j->replacing.isEmpty() ? tr("Before adding %1").arg(title)
                                 : j->replacing.size() == 1 ? tr("Before updating %1").arg(one) : tr("Before updating %1 at once").arg(j->replacing.size()));
    // Being locked goes on from the old file to the new one.
    QSet<QString> locked;
    for (const QJsonValue &e : Content::readIndex(j->instance))
        if (e.toObject().value(QLatin1String("locked")).toBool()) locked.insert(e.toObject().value(QLatin1String("project")).toString());
    for (const QString &rel : entries.keys()) {
        QJsonObject o = entries.value(rel).toObject();
        const QString p = o.value(QLatin1String("project")).toString();
        if (j->picked && j->replacing.contains(p) ? j->lock : locked.contains(p)) { o.insert(QLatin1String("locked"), true); entries.insert(rel, o); }
    }
    const QString wrong = entries.isEmpty() ? QString() : moveIn(game, j->staging, entries, asked);
    Content::addToIndex(j->instance, entries);
    for (const QString &f : std::as_const(j->off)) {
        const QString at = Util::safeJoin(game + QStringLiteral("/mods"), f);
        if (QFileInfo::exists(at)) QFile::rename(at, at + QStringLiteral(".disabled"));
    }
    if (!wrong.isEmpty()) { end(j, tr("Couldn't write %1.").arg(wrong)); return; }
    if (j->following) {
        QString text = j->replacing.isEmpty() ? tr("The version is changed.") : j->replacing.size() == 1 ? tr("The version is changed, and one mod with it.") : tr("The version is changed, and %1 mods with it.").arg(j->replacing.size());
        if (j->off.size() == 1) text += tr(" One without a version for it is switched off.");
        else if (j->off.size() > 1) text += tr(" %1 without a version for it are switched off.").arg(j->off.size());
        end(j, {}, text);
        return;
    }
    if (!j->set.isEmpty()) {
        int n = 0;
        for (const QJsonValue &e : std::as_const(entries)) n += j->set.contains(e.toObject().value(QLatin1String("project")).toString());
        QString text = n == 1 ? tr("One performance mod is installed.") : tr("%1 performance mods are installed.").arg(n);
        j->left.sort();
        if (!j->left.isEmpty()) text += tr(" No version yet for %1: %2.").arg(j->game, j->left.join(QStringLiteral(", ")));
        end(j, {}, text);
        return;
    }
    if (!j->replacing.isEmpty()) {
        const int n = int(j->replacing.size()), more = int(entries.size()) - n;
        QString text = n == 1 ? tr("%1 is up to date.").arg(one) : tr("%1 updated.").arg(n);
        if (j->picked)
            for (const QJsonValue &e : std::as_const(entries))
                if (j->replacing.contains(e.toObject().value(QLatin1String("project")).toString())) text = tr("%1 %2 is installed.").arg(one, e.toObject().value(QLatin1String("number")).toString());
        if (more > 0) text += tr(" New ones they need: %1.").arg(more);
        end(j, {}, text);
        return;
    }
    const int extra = int(entries.size()) - 1;
    QString text = tr("%1 is installed.").arg(title);
    if (extra == 1) text = tr("%1 is installed, with one other it needs.").arg(title);
    else if (extra > 1) text = tr("%1 is installed, with %2 others it needs.").arg(title).arg(extra);
    const QStringList ids = m_content->modIds(j->instance);
    if (j->kind == QLatin1String("shader") && !ids.contains(QLatin1String("iris")) && !ids.contains(QLatin1String("oculus")))
        text += tr(" Shaders also need the mod Iris to show up.");
    end(j, {}, text);
}

void Modrinth::end(const JobPtr &j, const QString &error, const QString &done)
{
    if (!j->staging.isEmpty()) QDir(j->staging).removeRecursively();
    if (j->project == QLatin1String("update")) { --m_updating; emit stateChanged(); }
    if (j->dl) j->dl.release()->deleteLater();
    m_jobs.remove(j->instance + u'/' + j->project);
    touch();
    if (!error.isEmpty() && j->following) emit message(tr("The version is changed, but the mods aren't. %1").arg(error), true);
    else if (!error.isEmpty()) emit message((j->replacing.isEmpty() ? tr("Nothing was installed. %1") : tr("Nothing was updated. %1")).arg(error), true);
    else if (!done.isEmpty()) emit message(done, false);
    if (m_content->instance() == j->instance) m_content->refresh();
}
