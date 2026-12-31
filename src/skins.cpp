#include "skins.h"
#include "filepicker.h"
#include "skinview.h"
#include "util.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>

static QString folder() { return Util::path(QStringLiteral("skins")); }
static QString listFile() { return folder() + QStringLiteral("/skins.json"); }

static QString otherFolder() { return folder() + QStringLiteral("/elsewhere"); }

static QImage readPng(const QByteArray &d)
{
    QBuffer b;
    b.setData(d);
    QImageReader r(&b, "PNG");
    const QSize s = r.size();
    return s.width() > 2048 || s.height() > 2048 ? QImage() : r.read();
}

Skins::Skins(QNetworkAccessManager *net, Accounts *accounts, QObject *parent) : QAbstractListModel(parent), m_net(net), m_accounts(accounts)
{
    const QJsonObject kept = Util::readJson(listFile());
    m_elsewhere = kept.value(QLatin1String("elsewhere")).toBool();
    for (const QJsonValue &v : kept.value(QLatin1String("skins")).toArray()) {
        const QJsonObject o = v.toObject();
        const QString f = Util::safeJoin(folder(), o.value(QLatin1String("file")).toString());
        if (!f.isEmpty() && QFileInfo::exists(f)) m_list << Skin{ f, o.value(QLatin1String("name")).toString(), o.value(QLatin1String("slim")).toBool(), o.value(QLatin1String("texture")).toString() };
    }
    connect(accounts, &Accounts::changed, this, [this] {
        if (!m_othersFor.isEmpty() && m_accounts->current() != m_othersFor) lookElsewhere(true);
        if (m_accounts->current() == m_for) return;
        const bool again = m_known || m_busy;
        ++m_gen;
        m_for.clear();
        m_known = m_busy = false;
        m_worn.clear();
        m_capes.clear();
        m_error.clear();
        tell();
        if (again) look();
    });
}

QVariant Skins::data(const QModelIndex &i, int role) const
{
    if (!i.isValid() || i.row() >= m_list.size()) return {};
    const Skin &s = m_list.at(i.row());
    switch (role - Qt::UserRole) {
    case 0: return s.file;
    case 1: return s.name;
    case 2: return s.slim;
    case 3: return s.file == m_worn;
    }
    return {};
}

QString Skins::cape() const
{
    for (const QVariant &c : m_capes)
        if (c.toMap().value(QStringLiteral("on")).toBool()) return c.toMap().value(QStringLiteral("file")).toString();
    return {};
}

int Skins::find(const QString &file) const
{
    for (int i = 0; i < m_list.size(); ++i)
        if (m_list.at(i).file == file) return i;
    return -1;
}

void Skins::tell()
{
    if (!m_list.isEmpty()) emit dataChanged(index(0), index(int(m_list.size()) - 1));
    emit changed();
}

void Skins::saveList()
{
    QJsonArray a;
    for (const Skin &s : std::as_const(m_list)) a << QJsonObject{ { "file", QFileInfo(s.file).fileName() }, { "name", s.name }, { "slim", s.slim }, { "texture", s.texture } };
    QString error;
    if (!Util::writeJson(listFile(), { { "skins", a }, { "elsewhere", m_elsewhere } }, &error)) emit message(error, true);
}

// Named by what the picture looks like, so the same skin isn't there twice.
QString Skins::keep(const QByteArray &png, const QString &name, int slim)
{
    const QImage img = readPng(png);
    if (!SkinView::usable(img)) return {};
    QImage same = img.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < same.height(); ++y)
        for (int x = 0; x < same.width(); ++x)
            if (!qAlpha(same.pixel(x, y))) same.setPixel(x, y, 0); // whatever colour can't be seen
    const QString file = folder() + u'/' + QString::fromLatin1(QCryptographicHash::hash(QByteArrayView(same.constBits(), same.sizeInBytes()), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
    if (const int i = find(file); i >= 0) {
        if (slim >= 0 && m_list.at(i).slim != bool(slim)) { m_list[i].slim = slim; saveList(); tell(); }
        return file;
    }
    QString error;
    if (!Util::writeFile(file, png, &error)) { emit message(error, true); return {}; }
    beginInsertRows({}, 0, 0);
    m_list.prepend({ file, name, slim < 0 ? SkinView::looksSlim(img) : bool(slim), {} });
    endInsertRows();
    saveList();
    emit changed();
    return file;
}

void Skins::pickFile()
{
    FilePicker::open(tr("Pick a skin"), false, tr("Skins"), { QStringLiteral("*.png") }, [this](const QString &f) { if (!f.isEmpty()) add({ QUrl::fromLocalFile(f) }); },
                     [this] { emit message(tr("There's no file picker on this system. Drop the file on the page instead."), true); });
}

void Skins::add(const QList<QUrl> &files)
{
    for (const QUrl &u : files) {
        const QFileInfo i(u.toLocalFile());
        QFile f(i.absoluteFilePath());
        const QByteArray d = i.isFile() && i.size() < 1024 * 1024 && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        QString name = i.completeBaseName().replace(u'_', u' ').simplified().left(60);
        if (const QString kept = keep(d, name, -1); !kept.isEmpty()) emit added(kept);
        else emit message(tr("%1 isn't a skin. Those are PNG pictures of 64 × 64 pixels.").arg(i.fileName()), true);
    }
}

void Skins::rename(const QString &file, const QString &name)
{
    const int i = find(file);
    if (i < 0 || name.trimmed().isEmpty()) return;
    m_list[i].name = name.trimmed();
    saveList();
    tell();
}

void Skins::setSlim(const QString &file, bool slim)
{
    const int i = find(file);
    if (i < 0 || m_list.at(i).slim == slim) return;
    m_list[i].slim = slim;
    saveList();
    tell();
}

void Skins::remove(const QString &file)
{
    const int i = find(file);
    if (i < 0) return;
    const QString name = m_list.at(i).name;
    if (!Util::trash(file)) { emit message(tr("Couldn't move %1 to the Trash.").arg(name), true); return; }
    beginRemoveRows({}, i, i);
    m_list.removeAt(i);
    endRemoveRows();
    saveList();
    if (m_worn == file) m_worn.clear();
    emit changed();
    emit message(tr("%1 is in the Trash.").arg(name), false);
}

// ---- The account

void Skins::fetch(const QString &url, const std::function<void(const QByteArray &)> &then)
{
    QUrl u(url);
    if (u.host() != QLatin1String("textures.minecraft.net")) { then({}); return; }
    u.setScheme(QStringLiteral("https"));
    QNetworkReply *r = m_net->get(Util::request(u));
    connect(r, &QNetworkReply::finished, this, [r, then] { r->deleteLater(); then(r->error() == QNetworkReply::NoError ? r->read(1024 * 1024) : QByteArray()); });
}

void Skins::ask(const QString &path, const Ask &how, const QString &done)
{
    if (m_busy) return;
    if (m_accounts->current().isEmpty()) { setError(tr("Sign in first.")); return; }
    m_busy = true;
    m_error.clear();
    m_for = m_accounts->current();
    tell();
    const int gen = ++m_gen;
    m_accounts->session(this, [this, gen, path, how, done](const Accounts::Session &s, const QString &error) {
        if (gen != m_gen) return;
        if (!error.isEmpty()) { setError(error); return; }
        if (s.offline || s.token.isEmpty()) { setError(tr("Couldn't reach the sign-in servers. Try again in a while.")); return; }
        QNetworkRequest q = Util::request(QUrl(QStringLiteral("https://api.minecraftservices.com/minecraft/profile") + path));
        q.setRawHeader("Authorization", "Bearer " + s.token.toLatin1());
        q.setRawHeader("Accept", "application/json");
        QNetworkReply *r = how(q);
        connect(r, &QNetworkReply::finished, this, [this, gen, r, done] {
            r->deleteLater();
            if (gen != m_gen) return;
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
            if (status >= 200 && status < 300) {
                m_busy = false;
                if (!done.isEmpty()) emit message(done, false);
                if (o.contains(QLatin1String("skins"))) profile(o);
                else look(true); // it didn't say how things are now
                return;
            }
            const QString said = o.value(QLatin1String("errorMessage")).toString().simplified().left(200);
            setError(status == 0 ? tr("Couldn't reach Minecraft's servers.")
                     : status == 429 ? tr("Minecraft wants a break between changes. Try again in a minute.")
                     : status == 401 ? tr("Minecraft doesn't accept the sign-in any more. Sign out and in again.")
                     : said.isEmpty() ? tr("Minecraft turned it down (%1).").arg(status) : tr("Minecraft turned it down (%1): %2").arg(status).arg(said));
            if (!done.isEmpty()) emit message(m_error, true);
        });
    });
}

void Skins::look(bool again)
{
    if (m_accounts->current().isEmpty() || (m_known && !again)) return;
    ask({}, [this](const QNetworkRequest &q) { return m_net->get(q); }, {});
}

void Skins::profile(const QJsonObject &o)
{
    const int gen = m_gen;
    const auto active = [](const QJsonObject &x) { return x.value(QLatin1String("state")).toString() == QLatin1String("ACTIVE"); };
    m_known = true;
    m_capes.clear();
    for (const QJsonValue &v : o.value(QLatin1String("capes")).toArray()) {
        const QJsonObject c = v.toObject();
        const QString id = c.value(QLatin1String("id")).toString(), url = c.value(QLatin1String("url")).toString();
        // Capes don't change, so each is only fetched once.
        const QString file = folder() + QStringLiteral("/capes/") + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
        const bool have = QFileInfo::exists(file);
        m_capes << QVariantMap{ { "id", id }, { "name", c.value(QLatin1String("alias")).toString() }, { "file", have ? file : QString() }, { "on", active(c) } };
        if (!have)
            fetch(url, [this, gen, id, file](const QByteArray &d) {
                if (gen != m_gen || readPng(d).isNull() || !Util::writeFile(file, d)) return;
                for (QVariant &x : m_capes) {
                    QVariantMap m = x.toMap();
                    if (m.value(QStringLiteral("id")) == id) { m.insert(QStringLiteral("file"), file); x = m; }
                }
                emit changed();
            });
    }
    m_worn.clear();
    for (const QJsonValue &v : o.value(QLatin1String("skins")).toArray()) {
        const QJsonObject s = v.toObject();
        if (!active(s)) continue;
        const bool slim = s.value(QLatin1String("variant")).toString().compare(QLatin1String("slim"), Qt::CaseInsensitive) == 0;
        const QString url = s.value(QLatin1String("url")).toString();
        m_wornSlim = slim;
        int have = find(m_wearing); // sent from here just now
        if (have >= 0 && m_list.at(have).texture != url) {
            for (Skin &x : m_list) if (x.texture == url) x.texture.clear();
            m_list[have].texture = url;
            saveList();
        }
        if (have >= 0) m_accounts->setFace(m_for, QImage(m_list.at(have).file));
        for (int i = 0; have < 0 && i < m_list.size(); ++i)
            if (!url.isEmpty() && m_list.at(i).texture == url) have = i;
        if (have >= 0) { m_worn = m_list.at(have).file; continue; }
        // Kept here too, so putting on another one never loses it. Nothing else happens until it is.
        m_busy = true;
        fetch(url, [this, gen, slim, url](const QByteArray &d) {
            if (gen != m_gen) return;
            m_busy = false;
            const QString f = keep(d, tr("From your account"), slim);
            if (const int i = find(f); i >= 0) {
                m_worn = f;
                m_list[i].texture = url;
                saveList();
                m_accounts->setFace(m_for, QImage(f));
            }
            tell();
        });
    }
    m_wearing.clear();
    tell();
}

void Skins::wear(const QString &file)
{
    const int i = find(file);
    QFile f(file);
    if (i < 0 || !f.open(QIODevice::ReadOnly)) return;
    const QByteArray png = f.readAll();
    const QByteArray variant = m_list.at(i).slim ? "slim" : "classic";
    if (!m_known) { // so that the one worn now is kept first
        if (m_busy) return;
        auto once = std::make_shared<QMetaObject::Connection>();
        *once = connect(this, &Skins::changed, this, [this, file, once] {
            if (m_busy) return;
            disconnect(*once);
            if (m_known && m_error.isEmpty()) wear(file);
            else if (!m_error.isEmpty()) emit message(m_error, true);
        });
        look();
        return;
    }
    if (m_busy) return;
    m_wearing = file;
    ask(QStringLiteral("/skins"), [this, png, variant](const QNetworkRequest &q) {
        auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart kind, picture;
        kind.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"variant\""));
        kind.setBody(variant);
        picture.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("image/png"));
        picture.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"file\"; filename=\"skin.png\""));
        picture.setBody(png);
        form->append(kind);
        form->append(picture);
        QNetworkReply *r = m_net->post(q, form);
        form->setParent(r);
        return r;
    }, tr("You're wearing %1. Servers may show the old one until you join again.").arg(m_list.at(i).name));
}

void Skins::wearCape(const QString &id)
{
    ask(QStringLiteral("/capes/active"), [this, id](QNetworkRequest q) {
        if (id.isEmpty()) return m_net->deleteResource(q);
        q.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        return m_net->put(q, QJsonDocument(QJsonObject{ { "capeId", id } }).toJson(QJsonDocument::Compact));
    }, id.isEmpty() ? tr("The cape is off.") : tr("The cape is on."));
}

void Skins::setElsewhere(bool on)
{
    if (on == m_elsewhere) return;
    m_elsewhere = on;
    saveList();
    lookElsewhere(true);
}

void Skins::other(const QString &name, const QString &state, const QString &file)
{
    for (QVariant &x : m_others) {
        QVariantMap m = x.toMap();
        if (m.value(QStringLiteral("name")) != name) continue;
        m.insert(QStringLiteral("state"), state);
        m.insert(QStringLiteral("file"), file);
        x = m;
    }
    emit changed();
}

void Skins::download(const QUrl &url, const std::function<void(int, const QByteArray &)> &then)
{
    constexpr qint64 most = 8 * 1024 * 1024;
    QNetworkReply *r = m_net->get(Util::request(url));
    connect(r, &QNetworkReply::downloadProgress, r, [r](qint64 now, qint64 total) { if (now > most || total > most) r->abort(); });
    connect(r, &QNetworkReply::finished, this, [r, then] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // A connection that broke off isn't an answer, whatever it began with.
        const bool whole = r->error() == QNetworkReply::NoError || status >= 400;
        then(whole ? status : 0, whole ? r->readAll() : QByteArray());
    });
}

// Older capes are only as big as their picture (46x22), and moving ones have their pictures below each other.
QImage Skins::capeSheet(const QByteArray &png)
{
    QBuffer b;
    b.setData(png);
    QImageReader r(&b, "PNG");
    const QSize s = r.size();
    if (s.width() < 22 || s.height() < 17 || s.width() > 4096 || qint64(s.width()) * s.height() > 32 * 1024 * 1024) return {};
    QImage i = r.read().convertToFormat(QImage::Format_ARGB32);
    if (i.isNull()) return {};
    if (s.width() % 64 == 0 && s.height() >= s.width()) i = i.copy(0, 0, s.width(), s.width() / 2);
    int w = 64;
    while (w < i.width() || w / 2 < i.height()) w *= 2;
    return i.width() == w && i.height() == w / 2 ? i : i.copy(0, 0, w, w / 2); // what's added is see-through
}

// LabyMod sends its own logo for players without a cape. The Capes mod knows it by the same four pixels.
static bool isLabyLogo(const QImage &i)
{
    return i.pixel(0, 0) == 0xff305f81 && i.pixel(1, 0) == 0xff305f90 && i.pixel(2, 0) == 0xff305f90 && i.pixel(3, 0) == 0xff305f90;
}

void Skins::lookElsewhere(bool again)
{
    const QString id = m_accounts->current(), player = m_accounts->currentName();
    if (!again && m_othersFor == id) return;
    const int gen = ++m_otherGen;
    m_othersFor = m_elsewhere ? id : QString();
    m_others.clear();
    QDir(otherFolder()).removeRecursively();
    if (m_othersFor.isEmpty() || player.isEmpty()) { emit changed(); return; }

    QString plain = id, dashed;
    plain.remove(QLatin1Char('-'));
    dashed = plain;
    for (const int at : { 20, 16, 12, 8 }) if (dashed.size() > at) dashed.insert(at, QLatin1Char('-'));

    // inside: where in the answer the picture's address is. Empty: the answer is the picture.
    struct Place { QString name, page, url; QStringList inside; };
    const QList<Place> places{
        { QStringLiteral("OptiFine"), QStringLiteral("https://optifine.net/home"), QStringLiteral("http://s.optifine.net/capes/%1.png").arg(QString::fromLatin1(QUrl::toPercentEncoding(player))), {} },
        { QStringLiteral("MinecraftCapes"), QStringLiteral("https://minecraftcapes.net"), QStringLiteral("https://api.minecraftcapes.net/profile/") + plain, { QStringLiteral("cape_url") } },
        { QStringLiteral("LabyMod"), QStringLiteral("https://www.labymod.net"), QStringLiteral("https://dl.labymod.net/capes/") + dashed, {} },
        { QStringLiteral("Cosmetica"), QStringLiteral("https://cosmetica.cc"), QStringLiteral("https://api.cosmetica.cc/users/%1/cape").arg(dashed), { QStringLiteral("cloak"), QStringLiteral("texture") } },
    };
    for (const Place &p : places) m_others << QVariantMap{ { "name", p.name }, { "page", p.page }, { "state", "looking" }, { "file", QString() } };
    emit changed();
    for (const Place &p : places) {
        const auto picture = [this, gen, p](int status, const QByteArray &d) {
            if (gen != m_otherGen) return;
            if (status == 400 || status == 404 || status == 410 || (status >= 200 && status < 300 && d.isEmpty())) { other(p.name, QStringLiteral("none")); return; }
            const QImage i = status >= 200 && status < 300 ? capeSheet(d) : QImage();
            if (i.isNull()) { other(p.name, QStringLiteral("failed")); return; }
            if (p.name == QLatin1String("LabyMod") && isLabyLogo(i)) { other(p.name, QStringLiteral("none")); return; }
            QByteArray png;
            QBuffer b(&png);
            b.open(QIODevice::WriteOnly);
            i.save(&b, "PNG");
            const QString file = otherFolder() + QLatin1Char('/') + p.name + QLatin1Char('-') + QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(12)) + QStringLiteral(".png");
            const bool ok = Util::writeFile(file, png);
            other(p.name, ok ? QStringLiteral("has") : QStringLiteral("failed"), ok ? file : QString());
        };
        if (p.inside.isEmpty()) { download(QUrl(p.url), picture); continue; }
        download(QUrl(p.url), [this, gen, p, picture](int status, const QByteArray &d) {
            if (gen != m_otherGen) return;
            if (status < 200 || status >= 300) { picture(status, d); return; }
            QJsonParseError bad;
            QJsonValue v = QJsonDocument::fromJson(d, &bad).object();
            for (const QString &k : p.inside) v = v.toObject().value(k);
            if (bad.error != QJsonParseError::NoError) { other(p.name, QStringLiteral("failed")); return; }
            const QUrl at(v.toString());
            if (at.isEmpty()) other(p.name, QStringLiteral("none"));
            else if (at.scheme() != QLatin1String("https")) other(p.name, QStringLiteral("failed"));
            else download(at, picture);
        });
    }
}
