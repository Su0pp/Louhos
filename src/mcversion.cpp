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
    const Features features{ { QStringLiteral("is_demo_user"), l.demo },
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
