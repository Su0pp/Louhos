#include "modcheck.h"
#include "content.h"
#include "instances.h"
#include "modrinth.h"
#include "util.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>

ModCheck::ModCheck(QNetworkAccessManager *net, InstanceStore *store, QObject *parent) : QObject(parent), m_net(net), m_store(store) {}

void ModCheck::look(const QString &instance, const QString &version, const QString &loader)
{
    const QString key = instance + u'|' + version + u'|' + loader;
    if (key == m_key && m_error.isEmpty() && !version.isEmpty()) return;
    m_key = key;
    const int gen = ++m_gen;
    m_error.clear();
    m_missing.clear();
    m_unknown.clear();
    m_missingFiles.clear();
    m_targets.clear();
    m_left.clear();
    m_total = m_ready = m_waiting = 0;
    const Instance *i = m_store->find(instance);
    if (!i || version.isEmpty() || loader.isEmpty()) { emit changed(); return; }
    m_game = version;
    m_loaders = Modrinth::loadersFor(QStringLiteral("mod"), loader);

    const QJsonObject idx = Content::readIndex(instance);
    const QString dir = i->gameDir() + QStringLiteral("/mods/");
    // Those that are switched off don't hold anything back.
    for (const QString &f : QDir(dir).entryList({ QStringLiteral("*.jar") }, QDir::Files)) {
        const QJsonObject o = idx.value(QStringLiteral("mods/") + f).toObject();
        auto s = [&o](const char *k) { return o.value(QLatin1String(k)).toString(); };
        Mod m{ f, s("title"), s("project"), s("version"), s("sha1") };
        ++m_total;
        if (m.name.isEmpty()) m.name = Content::known(dir + f, QStringLiteral("mod")).name;
        if (m.project.isEmpty()) m_unknown << m.name;
        else m_left.insert(m.project, m);
    }
    m_unknown.sort(Qt::CaseInsensitive);
    QStringList hashes;
    for (const Mod &m : std::as_const(m_left)) hashes << m.sha1;
    m_waiting = !hashes.isEmpty();
    if (m_waiting) askModrinth(hashes, true, gen);
    emit changed();
}

// Releases first. For what has none, a beta will do: new Minecraft versions often start with those.
void ModCheck::askModrinth(const QStringList &hashes, bool releases, int gen)
{
    QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.modrinth.com/v2/version_files/update")));
    q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QJsonObject body{ { "algorithm", "sha1" }, { "hashes", QJsonArray::fromStringList(hashes) }, { "loaders", QJsonArray::fromStringList(m_loaders) }, { "game_versions", QJsonArray{ m_game } } };
    if (releases) body.insert(QLatin1String("version_types"), QJsonArray{ "release" });
    QNetworkReply *r = m_net->post(q, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(r, &QNetworkReply::finished, this, [this, r, hashes, releases, gen] {
        r->deleteLater();
        if (gen != m_gen) return;
        if (r->error() != QNetworkReply::NoError) { m_error = tr("Couldn't reach Modrinth: %1").arg(r->errorString()); step(gen); return; }
        const QJsonObject got = QJsonDocument::fromJson(r->readAll()).object();
        QStringList rest;
        for (const QString &h : hashes) {
            if (!got.contains(h)) { rest << h; continue; }
            const QList<Mod> left = m_left.values();
            for (const Mod &m : left)
                if (m.sha1 == h) found(m, got.value(h).toObject().value(QLatin1String("id")).toString());
        }
        if (releases && !rest.isEmpty()) askModrinth(rest, false, gen);
        else step(gen);
    });
}

void ModCheck::found(const Mod &m, const QString &version)
{
    ++m_ready;
    m_left.remove(m.project);
    if (version != m.versionId) m_targets.insert(m.project, version);
}

void ModCheck::step(int gen)
{
    if (gen != m_gen || --m_waiting > 0) return;
    for (const Mod &m : std::as_const(m_left)) { m_missing << m.name; m_missingFiles << m.file; }
    m_missing.sort(Qt::CaseInsensitive);
    emit changed();
}
