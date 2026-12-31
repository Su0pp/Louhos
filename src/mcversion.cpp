#include "mcversion.h"

#include <QRegularExpression>
#include <QSet>

namespace McVersion {

bool allowed(const QJsonArray &rules, const Features &features)
{
    if (rules.isEmpty()) return true;
    bool ok = false;
    for (const QJsonValue &v : rules) { // the last rule that applies decides
        const QJsonObject r = v.toObject(), os = r.value(QLatin1String("os")).toObject();
        const QString name = os.value(QLatin1String("name")).toString();
        if (!name.isEmpty() && name != QLatin1String("linux")) continue;
        const QString arch = os.value(QLatin1String("arch")).toString();
        if (!arch.isEmpty() && arch != QLatin1String("x86_64")) continue;
        if (name.isEmpty() && os.contains(QLatin1String("version"))) continue; // only used for Windows and macOS
        const QJsonObject f = r.value(QLatin1String("features")).toObject();
        bool match = true;
        for (auto it = f.begin(); it != f.end(); ++it)
            if (features.value(it.key(), false) != it.value().toBool()) match = false;
        if (match) ok = r.value(QLatin1String("action")).toString() == QLatin1String("allow");
    }
    return ok;
}

static bool addFile(const QJsonObject &o, const QString &root, Libraries &out, QString *path)
{
    FileTask t;
    t.path = Util::safeJoin(root, o.value(QLatin1String("path")).toString());
    if (t.path.isEmpty()) {
        out.error = QStringLiteral("The version file has a library with an unusable path.");
        return false;
    }
    t.url = QUrl(o.value(QLatin1String("url")).toString());
    t.sha1 = o.value(QLatin1String("sha1")).toString().toLower();
    t.size = o.value(QLatin1String("size")).toInteger(-1);
    for (const FileTask &have : std::as_const(out.files))
        if (have.path == t.path) { *path = t.path; return true; }
    out.files << t;
    *path = t.path;
    return true;
}

QString mavenPath(const QString &name)
{
    const QString ext = name.contains(u'@') ? name.section(u'@', 1, 1) : QStringLiteral("jar");
    const QStringList p = name.section(u'@', 0, 0).split(u':');
    if (p.size() < 3 || p.size() > 4) return {};
    QString group = p.at(0);
    const QString file = p.at(1) + u'-' + p.at(2) + (p.size() > 3 ? u'-' + p.at(3) : QString()) + u'.' + ext;
    return group.replace(u'.', u'/') + u'/' + p.at(1) + u'/' + p.at(2) + u'/' + file;
}

// What makes two libraries the same one in different versions.
static QString libraryKey(const QJsonObject &lib)
{
    const QStringList p = lib.value(QLatin1String("name")).toString().split(u':');
    return p.value(0) + u':' + p.value(1) + u':' + p.value(3);
}

QJsonObject merged(const QJsonObject &game, const QJsonObject &loader)
{
    const QLatin1String argsKey("arguments"), oldKey("minecraftArguments"), jvmKey("jvm"), gameKey("game");
    QJsonObject out = game;
    for (const char *k : { "id", "mainClass", "javaVersion", "logging" })
        if (loader.contains(QLatin1String(k)) && !loader.value(QLatin1String(k)).toObject(QJsonObject{ { "x", 1 } }).isEmpty())
            out.insert(QLatin1String(k), loader.value(QLatin1String(k)));

    QSet<QString> mine;
    QJsonArray libs = loader.value(QLatin1String("libraries")).toArray();
    for (const QJsonValue &l : std::as_const(libs)) mine.insert(libraryKey(l.toObject()));
    for (const QJsonValue &l : game.value(QLatin1String("libraries")).toArray())
        if (!mine.contains(libraryKey(l.toObject()))) libs << l;
    out.insert(QLatin1String("libraries"), libs);

    if (loader.contains(oldKey)) { // complete in itself
        out.insert(oldKey, loader.value(oldKey));
        out.remove(argsKey);
    } else if (loader.contains(argsKey)) {
        QJsonObject args = game.value(argsKey).toObject();
        QJsonArray g = args.value(gameKey).toArray(), j = args.value(jvmKey).toArray();
        if (game.contains(oldKey))
            for (const QString &a : game.value(oldKey).toString().split(u' ', Qt::SkipEmptyParts)) g << a;
        if (!args.contains(jvmKey)) j = { "-Djava.library.path=${natives_directory}", "-cp", "${classpath}" };
        const QJsonObject more = loader.value(argsKey).toObject();
        for (const QJsonValue &a : more.value(gameKey).toArray()) g << a;
        for (const QJsonValue &a : more.value(jvmKey).toArray()) j << a;
        out.insert(argsKey, QJsonObject{ { "game", g }, { "jvm", j } });
    }
    return out;
}

Libraries libraries(const QJsonObject &version, const QString &root)
{
    Libraries out;
    for (const QJsonValue &v : version.value(QLatin1String("libraries")).toArray()) {
        const QJsonObject lib = v.toObject();
        if (!allowed(lib.value(QLatin1String("rules")).toArray())) continue;
        const QJsonObject dl = lib.value(QLatin1String("downloads")).toObject();
        QString path;
        if (dl.contains(QLatin1String("artifact"))) {
            if (!addFile(dl.value(QLatin1String("artifact")).toObject(), root, out, &path)) return out;
            if (!out.classpath.contains(path)) out.classpath << path;
        }
        if (dl.isEmpty()) {
            // Only a name and a Maven server, as Fabric, Quilt and old Forge write them.
            if (lib.value(QLatin1String("clientreq")).toBool(true) == false) continue;
            const QString rel = mavenPath(lib.value(QLatin1String("name")).toString());
            FileTask t;
            t.path = Util::safeJoin(root, rel);
            if (t.path.isEmpty()) { out.error = QStringLiteral("The version file has a library with an unusable path."); return out; }
            QString base = lib.value(QLatin1String("url")).toString(QStringLiteral("https://libraries.minecraft.net/"));
            static const QRegularExpression oldForge(QStringLiteral("^https?://files\\.minecraftforge\\.net/maven/?"));
            base.replace(oldForge, QStringLiteral("https://maven.minecraftforge.net/"));
            if (base.startsWith(QLatin1String("http://"))) base.replace(0, 4, QStringLiteral("https"));
            if (!base.isEmpty()) {
                if (!base.endsWith(u'/')) base += u'/';
                t.url = QUrl(base + rel);
                t.fallback = QUrl(QStringLiteral("https://repo1.maven.org/maven2/") + rel);
            }
            t.sha1 = lib.value(QLatin1String("sha1")).toString().toLower();
            t.size = lib.value(QLatin1String("size")).toInteger(-1);
            t.sidecar = t.sha1.isEmpty();
            if (!out.classpath.contains(t.path)) { out.files << t; out.classpath << t.path; }
            continue;
        }
        QString classifier = lib.value(QLatin1String("natives")).toObject().value(QLatin1String("linux")).toString();
        classifier.replace(QLatin1String("${arch}"), QLatin1String("64"));
        const QJsonObject native = dl.value(QLatin1String("classifiers")).toObject().value(classifier).toObject();
        if (!classifier.isEmpty() && !native.isEmpty()) {
            if (!addFile(native, root, out, &path)) return out;
            Native n{ path, {} };
            for (const QJsonValue &e : lib.value(QLatin1String("extract")).toObject()
                                           .value(QLatin1String("exclude")).toArray())
                n.exclude << e.toString();
            out.natives << n;
        }
    }
    return out;
}

static void collect(const QJsonArray &args, const Features &features, QStringList &out)
{
    for (const QJsonValue &a : args) {
        if (a.isString()) { out << a.toString(); continue; }
        const QJsonObject o = a.toObject();
        if (!allowed(o.value(QLatin1String("rules")).toArray(), features)) continue;
        const QJsonValue v = o.value(QLatin1String("value"));
        if (v.isString()) out << v.toString();
        for (const QJsonValue &s : v.toArray()) out << s.toString();
    }
}

QStringList arguments(const QJsonObject &version, const Launch &l)
{
    const Features features{ { QStringLiteral("is_quick_play_singleplayer"), !l.world.isEmpty() },
                             { QStringLiteral("is_quick_play_multiplayer"), !l.server.isEmpty() },
                             { QStringLiteral("has_quick_plays_support"), !l.world.isEmpty() || !l.server.isEmpty() },
                             { QStringLiteral("is_demo_user"), l.demo },
                             { QStringLiteral("has_custom_resolution"), l.width > 0 && l.height > 0 } };
    const QHash<QString, QString> vars{
        { "auth_player_name", l.playerName },
        { "version_name", version.value(QLatin1String("id")).toString() },
        { "game_directory", l.gameDir },
        { "assets_root", l.assetsRoot },
        { "game_assets", l.legacyAssets.isEmpty() ? l.assetsRoot : l.legacyAssets },
        { "assets_index_name", version.value(QLatin1String("assetIndex")).toObject()
                                   .value(QLatin1String("id")).toString(version.value(QLatin1String("assets")).toString()) },
        { "auth_uuid", l.uuid },
        { "auth_access_token", l.accessToken },
        { "auth_session", QStringLiteral("token:%1:%2").arg(l.accessToken, l.uuid) },
        { "clientid", l.clientId },
        { "auth_xuid", l.xuid },
        { "user_type", l.userType },
        { "version_type", version.value(QLatin1String("type")).toString() },
        { "user_properties", "{}" },
        { "quickPlaySingleplayer", l.world },
        { "quickPlayMultiplayer", l.server },
        { "quickPlayPath", l.quickPlayLog },
        { "resolution_width", QString::number(l.width) },
        { "resolution_height", QString::number(l.height) },
        { "natives_directory", l.nativesDir },
        { "launcher_name", "Louhos" },
        { "launcher_version", LOUHOS_VERSION },
        { "library_directory", l.librariesDir },
        { "classpath_separator", ":" },
        { "classpath", l.classpath.join(QLatin1Char(':')) },
    };
    // One pass, so a value that happens to contain ${...} is left alone.
    auto fill = [&vars](const QString &in) {
        static const QRegularExpression re(QStringLiteral("\\$\\{([a-zA-Z_]+)\\}"));
        QString out;
        qsizetype at = 0;
        for (auto it = re.globalMatch(in); it.hasNext();) {
            const auto m = it.next();
            out += QStringView(in).mid(at, m.capturedStart() - at);
            out += vars.value(m.captured(1));
            at = m.capturedEnd();
        }
        out += QStringView(in).mid(at);
        return out;
    };

    QStringList jvm, game;
    const QJsonObject args = version.value(QLatin1String("arguments")).toObject();
    if (args.contains(QLatin1String("jvm")))
        collect(args.value(QLatin1String("jvm")).toArray(), features, jvm);
    else
        jvm = { QStringLiteral("-Djava.library.path=${natives_directory}"), QStringLiteral("-cp"), QStringLiteral("${classpath}") };

    if (args.contains(QLatin1String("game"))) {
        collect(args.value(QLatin1String("game")).toArray(), features, game);
    } else {
        game = version.value(QLatin1String("minecraftArguments")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    }
    if (version.contains(QLatin1String("minecraftArguments"))) { // these versions don't list what's optional
        if (l.demo) game << QStringLiteral("--demo");
        if (l.width > 0 && l.height > 0)
            game << QStringLiteral("--width") << QString::number(l.width) << QStringLiteral("--height") << QString::number(l.height);
    }

    QStringList out{ QStringLiteral("-Xmx%1M").arg(l.memoryMb) };
    if (!l.logArg.isEmpty()) out << l.logArg;
    out += l.javaArgs;
    for (const QString &a : std::as_const(jvm)) out << fill(a);
    out << version.value(QLatin1String("mainClass")).toString();
    for (const QString &a : std::as_const(game)) out << fill(a);
    if (!l.server.isEmpty() && !out.contains(QLatin1String("--quickPlayMultiplayer"))) { // before 1.20
        const bool six = l.server.startsWith(u'[');
        const qsizetype cut = six ? l.server.indexOf(u']') + 1 : l.server.contains(u':') ? l.server.indexOf(u':') : l.server.size();
        out << QStringLiteral("--server") << (six ? l.server.mid(1, cut - 2) : l.server.left(cut))
            << QStringLiteral("--port") << (cut < l.server.size() ? l.server.mid(cut + 1) : QStringLiteral("25565"));
    }
    return out;
}

QStringList splitCommand(const QString &s, bool *ok)
{
    QStringList out;
    QString cur;
    bool have = false;
    QChar quote;
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == u'\\' && quote != u'\'' && i + 1 < s.size()) { cur += s.at(++i); have = true; }
        else if (!quote.isNull()) { if (c == quote) quote = QChar(); else cur += c; }
        else if (c == u'"' || c == u'\'') { quote = c; have = true; }
        else if (c.isSpace()) { if (have) out << cur; cur.clear(); have = false; }
        else { cur += c; have = true; }
    }
    if (have) out << cur;
    if (ok) *ok = quote.isNull();
    return out;
}
}
