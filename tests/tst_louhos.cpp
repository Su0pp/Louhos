#include "core.h"
#include "logview.h"
#include "java.h"
#include "contentview.h"
#include "skinview.h"
#include "crash.h"
#include "shared.h"
#include "modclash.h"
#include "modhunt.h"
#include "options.h"
#include "packorder.h"
#include "speed.h"
#include "standin.h"
#include <QBuffer>
#include <QDirIterator>
#include <QLocalServer>
#include <QtEndian>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>
#include <archive.h>
#include <archive_entry.h>

using O = QJsonObject;
using A = QJsonArray;

static QByteArray zip(const QHash<QString, QByteArray> &files)
{
    QByteArray out(1 << 20, 0);
    size_t used = 0;
    archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_open_memory(a, out.data(), size_t(out.size()), &used);
    for (auto it = files.begin(); it != files.end(); ++it) {
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, it.key().toUtf8().constData());
        archive_entry_set_size(e, it.value().size());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_write_header(a, e);
        archive_write_data(a, it.value().constData(), size_t(it.value().size()));
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
    return out.left(qsizetype(used));
}

// level.dat the way Minecraft writes it: gzipped NBT
struct NbtOut {
    QByteArray d;
    void n(qint64 v, int bytes) { for (int i = bytes - 1; i >= 0; --i) d += char(v >> (8 * i)); }
    void s(const QByteArray &t) { n(t.size(), 2); d += t; }
    void head(int type, const QByteArray &name) { n(type, 1); s(name); }
    void text(const QByteArray &k, const QByteArray &v) { head(8, k); s(v); }
    void number(const QByteArray &k, qint64 v, int type) { head(type, k); n(v, type == 1 ? 1 : type == 3 ? 4 : 8); }
};
static QByteArray gz(const QByteArray &in)
{
    QByteArray out(1 << 16, 0);
    size_t used = 0;
    archive *a = archive_write_new();
    archive_write_add_filter_gzip(a);
    archive_write_set_format_raw(a);
    archive_write_open_memory(a, out.data(), size_t(out.size()), &used);
    archive_entry *e = archive_entry_new();
    archive_entry_set_filetype(e, AE_IFREG);
    archive_write_header(a, e);
    archive_write_data(a, in.constData(), size_t(in.size()));
    archive_entry_free(e);
    archive_write_close(a);
    archive_write_free(a);
    return out.left(qsizetype(used));
}
static QByteArray level(const QByteArray &name, bool modern)
{
    NbtOut o;
    o.head(10, "");
    o.head(10, "Data");
    o.text("LevelName", name);
    o.number("LastPlayed", 1700000000000, 4);
    o.number("GameType", 0, 3);
    o.head(9, "ServerBrands"); o.n(8, 1); o.n(1, 4); o.s("vanilla");
    o.head(11, "singleplayer_uuid"); o.n(4, 4); o.n(1, 8); o.n(2, 8);
    if (modern) { o.head(10, "difficulty_settings"); o.text("difficulty", "hard"); o.number("hardcore", 0, 1); o.n(0, 1); }
    else { o.number("Difficulty", 1, 1); o.number("hardcore", 0, 1); }
    o.head(10, "Version"); o.text("Name", modern ? "26.3" : "1.12.2"); o.n(0, 1);
    o.n(0, 1);
    o.n(0, 1);
    return gz(o.d);
}

class Tst : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    StandIn m_net;
    Core *m_core = nullptr;
    QString m_javaPath = QStringLiteral("/x/java");

    // "Java" is a script that prints how it was started.
    static QByteArray script()
    {
        return "#!/bin/sh\n"
               // A mod loader's patching program: patch.Main --out FILE --side SIDE
               "if [ \"$3\" = patch.Main ]; then [ -f \"$0.broken\" ] && exit 1; mkdir -p \"$(dirname \"$5\")\"; printf \"patched $7\" > \"$5\"; exit 0; fi\npwd\nfor a in \"$@\"; do echo \"arg:$a\"; done\n"
               "echo '<log4j:Event logger=\"x\" timestamp=\"1700000000000\" level=\"WARN\" thread=\"main\">'\n"
               "echo '<log4j:Message><![CDATA[careful <now>]]></log4j:Message></log4j:Event>'\n"
               "[ -f slow ] && sleep 30\n[ -f crash ] && exit 3\nexit 0\n";
    }

    void addVersion(const QString &id, const QByteArray &index, bool old, A &list)
    {
        O v{ { "id", id }, { "type", "release" }, { "mainClass", "net.example.Main" }, { "assets", "7" },
             { "javaVersion", O{ { "component", "java-runtime-test" }, { "majorVersion", 25 } } } };
        O ai = m_net.add(QStringLiteral("piston-meta.mojang.com/") + id + "/index.json", index);
        ai.insert("id", old ? "legacy" : "7");
        v.insert("assetIndex", ai);
        v.insert("downloads", O{ { "client", m_net.add("piston-data.mojang.com/" + id + "/client.jar", "client " + id.toUtf8()) } });
        O lib = m_net.add("libraries.minecraft.net/a/a.jar", "library a");
        lib.insert("path", "a/a.jar");
        O win = m_net.add("libraries.minecraft.net/w/w.jar", "windows only");
        win.insert("path", "w/w.jar");
        A libs{ O{ { "name", "a:a:1" }, { "downloads", O{ { "artifact", lib } } } },
                O{ { "name", "w:w:1" }, { "downloads", O{ { "artifact", win } } },
                   { "rules", A{ O{ { "action", "allow" }, { "os", O{ { "name", "windows" } } } } } } } };
        if (old) {
            O nat = m_net.add("libraries.minecraft.net/n/n-natives.jar",
                              zip({ { "liblwjgl.so", "elf" }, { "META-INF/x.so", "no" }, { "../../../escape.so", "no" }, { "readme.txt", "no" } }));
            nat.insert("path", "n/n-natives.jar");
            libs << O{ { "name", "n:n:1" }, { "natives", O{ { "linux", "natives-linux" } } },
                       { "extract", O{ { "exclude", A{ "META-INF/" } } } },
                       { "downloads", O{ { "classifiers", O{ { "natives-linux", nat } } } } } };
            v.insert("minecraftArguments", "--username ${auth_player_name} --session ${auth_session} --assetsDir ${game_assets}");
        } else {
            v.insert("arguments", O{
                { "game", A{ "--username", "${auth_player_name}", "--accessToken", "${auth_access_token}", "--gameDir", "${game_directory}",
                             O{ { "rules", A{ O{ { "action", "allow" }, { "features", O{ { "is_demo_user", true } } } } } }, { "value", "--demo" } },
                             O{ { "rules", A{ O{ { "action", "allow" }, { "features", O{ { "has_custom_resolution", true } } } } } },
                                { "value", A{ "--width", "${resolution_width}" } } } } },
                { "jvm", A{ "-Dnatives=${natives_directory}", "-cp", "${classpath}" } } });
            O log = m_net.add("piston-data.mojang.com/log.xml", "<log/>");
            log.insert("id", "client.xml");
            v.insert("logging", O{ { "client", O{ { "argument", "-Dlog4j.configurationFile=${path}" }, { "file", log } } } });
        }
        v.insert("libraries", libs);
        O entry = m_net.add("piston-meta.mojang.com/" + id + ".json", StandIn::json(v));
        entry.insert("id", id);
        entry.insert("type", "release");
        entry.insert("releaseTime", "2026-06-01T10:00:00+00:00");
        list << entry;
    }

    QString waitFor(const QString &id, const QString &state)
    {
        [&] { QTRY_COMPARE_WITH_TIMEOUT(m_core->instances()->get(id).value("state_").toString(), state, 15000); }();
        return m_core->instances()->get(id).value("state_").toString();
    }
    QStringList lines(const QString &id)
    {
        QStringList out;
        GameLog *l = m_core->log(id);
        for (int i = 0; i < l->rowCount(); ++i) out << l->data(l->index(i), Qt::UserRole).toString();
        return out;
    }
    void playToEnd(const QString &id) { m_core->play(id); waitFor(id, "idle"); }

    void signInServices(int minecraftStatus = 200, qint64 xerr = 0)
    {
        const O xbl{ { "Token", "xbl" }, { "DisplayClaims", O{ { "xui", A{ O{ { "uhs", "hash" } } } } } } };
        m_net.handlers["/login.microsoftonline.com/consumers/oauth2/v2.0/token"] = [this](const QByteArray &, const QByteArray &b) {
            m_tokenForms << QUrlQuery(QString::fromUtf8(b));
            return StandIn::Answer{ 200, StandIn::json({ { "access_token", "ms" }, { "refresh_token", "refresh-2" } }) };
        };
        m_net.handlers["/user.auth.xboxlive.com/user/authenticate"] = [xbl](const QByteArray &, const QByteArray &b) {
            return b.contains("d=ms") ? StandIn::Answer{ 200, StandIn::json(xbl) } : StandIn::Answer{ 400, {} };
        };
        m_net.handlers["/xsts.auth.xboxlive.com/xsts/authorize"] = [xbl, xerr](const QByteArray &, const QByteArray &) {
            return xerr ? StandIn::Answer{ 401, StandIn::json({ { "XErr", xerr } }) } : StandIn::Answer{ 200, StandIn::json(xbl) };
        };
        m_net.handlers["/api.minecraftservices.com/authentication/login_with_xbox"] = [this, minecraftStatus](const QByteArray &, const QByteArray &b) {
            if (minecraftStatus != 200 || !b.contains("XBL3.0 x=hash;xbl")) return StandIn::Answer{ minecraftStatus == 200 ? 400 : minecraftStatus, StandIn::json({ { "errorMessage", minecraftStatus == 403 ? "Invalid app registration, see https://aka.ms/AppRegInfo" : "Something else" } }) };
            return StandIn::Answer{ 200, StandIn::json({ { "access_token", "minecraft-token-secret" }, { "expires_in", m_expires } }) };
        };
        m_net.handlers["/api.minecraftservices.com/minecraft/profile"] = [](const QByteArray &h, const QByteArray &) {
            return h.contains("Bearer minecraft-token-secret") ? StandIn::Answer{ 200, StandIn::json({ { "id", "abc123" }, { "name", "Kaivaja" } }) }
                                                               : StandIn::Answer{ 401, {} };
        };
    }
    QList<QUrlQuery> m_tokenForms;
    int m_expires = 86400;

    // What the browser does after the person signs in.
    QByteArray browser(const QString &query)
    {
        const QUrl back(QUrlQuery(QUrl(m_core->accounts()->signInUrl())).queryItemValue("redirect_uri", QUrl::FullyDecoded));
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, quint16(back.port()));
        if (!s.waitForConnected(2000)) return "refused";
        s.write("GET /?" + query.toUtf8() + " HTTP/1.1\r\n\r\n");
        QElapsedTimer t;
        t.start();
        while (s.state() == QAbstractSocket::ConnectedState && t.elapsed() < 5000) QTest::qWait(10);
        return s.readAll();
    }
    QString stateOf() { return QUrlQuery(QUrl(m_core->accounts()->signInUrl())).queryItemValue("state"); }

private slots:
    void initTestCase()
    {
        qputenv("HOME", m_dir.path().toUtf8()); // settings and Trash stay in here too
        qputenv("LOUHOS_DATA_DIR", m_dir.path().toUtf8() + "/data");
        qputenv("LOUHOS_TEST_SERVER", m_net.url().toUtf8());
        qputenv("LOUHOS_NO_KEYRING", "1");
        qputenv("XDG_RUNTIME_DIR", (m_dir.path() + "/none").toUtf8()); // not to a real Discord
        QStandardPaths::setTestModeEnabled(true);

        const QByteArray sound = "ding";
        const QString h = StandIn::sha1(sound);
        m_net.add("resources.download.minecraft.net/" + h.left(2) + "/" + h, sound);
        const O objects{ { "sounds/ding.ogg", O{ { "hash", h }, { "size", sound.size() } } } };
        A versions;
        addVersion("26.3", StandIn::json({ { "objects", objects } }), false, versions);
        addVersion("1.5.2", StandIn::json({ { "objects", objects }, { "virtual", true } }), true, versions);
        m_net.add("piston-meta.mojang.com/mc/game/version_manifest_v2.json",
                  StandIn::json({ { "latest", O{ { "release", "26.3" } } }, { "versions", versions } }));

        O java = m_net.add("piston-data.mojang.com/java", script());
        const O files{ { "bin", O{ { "type", "directory" } } },
                       { "bin/java", O{ { "type", "file" }, { "executable", true }, { "downloads", O{ { "raw", java } } } } },
                       { "bin/link", O{ { "type", "link" }, { "target", "java" } } } };
        O man = m_net.add("piston-meta.mojang.com/java.json", StandIn::json({ { "files", files } }));
        m_net.add("launchermeta.mojang.com/v1/products/java-runtime/2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json",
                  StandIn::json({ { "linux", O{ { "java-runtime-test", A{ O{ { "manifest", man } } } } } } }));
        m_core = new Core(this);
        QTRY_COMPARE(m_core->versions()->property("latestRelease").toString(), QString("26.3"));
    }

    void rules()
    {
        using McVersion::allowed;
        const O linux_{ { "action", "allow" }, { "os", O{ { "name", "linux" } } } }, notMac{ { "action", "disallow" }, { "os", O{ { "name", "osx" } } } };
        QVERIFY(allowed({}));
        QVERIFY(allowed({ linux_ }));
        QVERIFY(allowed({ O{ { "action", "allow" } }, notMac }));
        QVERIFY(!allowed({ O{ { "action", "allow" }, { "os", O{ { "arch", "x86" } } } } }));
        QVERIFY(!allowed({ O{ { "action", "allow" }, { "features", O{ { "is_quick_play_realms", true } } } } }));
    }

    void paths()
    {
        QCOMPARE(Util::safeJoin("/a/b", "c/d"), QString("/a/b/c/d"));
        for (const char *bad : { "", "../x", "c/../../x", "/etc/passwd", "..", "." }) QCOMPARE(Util::safeJoin("/a/b", bad), QString());
        QCOMPARE(InstanceStore::slug("../../Ääkköset & co"), QString("aakkoset-co"));
        QCOMPARE(InstanceStore::slug("🎮"), QString("instance"));
    }

    void commands()
    {
        bool ok;
        QCOMPARE(McVersion::splitCommand("-Da=\"b c\"  'd e' \"\" f\\ g", &ok), QStringList({ "-Da=b c", "d e", "", "f g" }));
        QVERIFY(ok);
        McVersion::splitCommand("\"open", &ok);
        QVERIFY(!ok);
    }

    void installAndPlayDemo()
    {
        m_net.damaged["/piston-data.mojang.com/26.3/client.jar"] = 1; // fixed by trying again
        const QString id = m_core->instances()->create("Survival World", "26.3", "release", 0, "blue");
        QCOMPARE(id, QString("survival-world"));
        m_core->instances()->update(id, { { "window", "windowed" }, { "width", 1280 }, { "height", 720 }, { "memoryMb", 3072 }, { "javaArgs", "-Dx='a b'" } });
        QSignalSpy msg(m_core, &Core::message);
        playToEnd(id);
        QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        const QStringList l = lines(id);
        const QString data = Util::dataDir();
        QVERIFY(l.contains(data + "/instances/survival-world/minecraft"));
        QVERIFY(l.contains("arg:-Xmx3072M"));
        QVERIFY(l.contains("arg:-Dx=a b"));
        QVERIFY(l.contains("arg:--demo"));
        QVERIFY(l.contains("arg:1280"));
        QVERIFY(l.contains("arg:" + data + "/libraries/a/a.jar:" + data + "/versions/26.3/26.3.jar"));
        QVERIFY(l.contains("arg:-Dlog4j.configurationFile=" + data + "/assets/log_configs/client.xml"));
        QVERIFY(l.filter("careful <now>").first().contains("[main/WARN]"));
        QVERIFY(l.filter("log4j:Event").isEmpty());
        QCOMPARE(m_net.hits.value("/libraries.minecraft.net/w/w.jar"), 0);
        QCOMPARE(m_net.hits.value("/piston-data.mojang.com/26.3/client.jar"), 2);
        QCOMPARE(QFile::symLinkTarget(data + "/java/java-runtime-test/bin/link"), data + "/java/java-runtime-test/bin/java");
        QVERIFY(m_core->instances()->get(id).value("lastPlayed").toDateTime().isValid());
    }

    void oldVersion()
    {
        const QString id = m_core->instances()->create("Old", "1.5.2", "release", 0, "blue");
        playToEnd(id);
        const QString natives = Util::path("versions/1.5.2/natives");
        QVERIFY(QFileInfo::exists(natives + "/liblwjgl.so"));
        QCOMPARE(QDir(natives).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{ "liblwjgl.so" });
        QVERIFY(!QFileInfo::exists(m_dir.path() + "/escape.so") && !QFileInfo::exists(Util::path("escape.so")));
        QVERIFY(QFileInfo::exists(Util::path("assets/virtual/legacy/sounds/ding.ogg")));
        QVERIFY(lines(id).contains("arg:" + Util::path("assets/virtual/legacy")));
        QVERIFY(lines(id).contains("arg:--demo"));
    }

    void versionNumbers()
    {
        using Util::compareVersions;
        QVERIFY(compareVersions("0.20.0-beta.9", "0.24.0") < 0);
        QVERIFY(compareVersions("0.20.0-beta.9", "0.20.0") < 0);
        QVERIFY(compareVersions("0.20.0-beta.10", "0.20.0-beta.9") > 0);
        QVERIFY(compareVersions("1.21.11", "1.21.9") > 0);
        QVERIFY(compareVersions("26.3.0.101", "26.3.0.75-beta") > 0);
        QVERIFY(compareVersions("1.21", "1.21.1") < 0);
        QCOMPARE(compareVersions("1.7.10", "1.7.10"), 0);
        const QHash<QString, QString> neo{ { "26.3.0.101", "26.3" }, { "26.1.2.71", "26.1.2" }, { "26.1.0.1-beta", "26.1" }, { "21.1.269", "1.21.1" },
                                           { "21.0.5-beta", "1.21" }, { "20.2.88", "1.20.2" }, { "26.1.0.0-alpha.2+snapshot-1", "26.1-snapshot-1" }, { "0.25w14craftmine.1-beta", "" } };
        for (auto it = neo.begin(); it != neo.end(); ++it) QCOMPARE(LoaderList::neoForgeGame(it.key()), it.value());

        const QByteArray forge = StandIn::json({ { "1.7.10", A{ "1.7.10-10.13.0.1150", "1.7.10-10.13.4.1614-1.7.10" } }, { "1.5.2", A{ "1.5.2-7.8.1.738" } } });
        const auto f = LoaderList::parse("forge", "1.7.10", forge, StandIn::json({ { "promos", O{ { "1.7.10-recommended", "10.13.4.1614" } } } }));
        QCOMPARE(f.first().version, QString("10.13.4.1614-1.7.10"));
        QVERIFY(f.first().stable && !f.last().stable);
        QVERIFY(LoaderList::parse("forge", "1.5.2", forge).isEmpty());
        // Quilt's list comes unsorted
        const QByteArray q = QJsonDocument(A{ O{ { "loader", O{ { "version", "0.20.0-beta.9" } } } }, O{ { "loader", O{ { "version", "0.24.0" } } } } }).toJson();
        QCOMPARE(LoaderList::parse("quilt", "26.3", q).first().version, QString("0.24.0"));
    }

    void mavenAndMerging()
    {
        QCOMPARE(McVersion::mavenPath("org.a.b:c:1.0"), QString("org/a/b/c/1.0/c-1.0.jar"));
        QCOMPARE(McVersion::mavenPath("a:b:1:client@lzma"), QString("a/b/1/b-1-client.lzma"));
        QCOMPARE(McVersion::mavenPath("nonsense"), QString());
        // Fabric on a version that lists its arguments the old way
        const O old{ { "id", "1.12.2" }, { "mainClass", "Old" }, { "minecraftArguments", "--username ${auth_player_name}" },
                     { "libraries", A{ O{ { "name", "org.ow2.asm:asm:5.0" } }, O{ { "name", "x:y:1" } } } } };
        const O fab{ { "id", "fab" }, { "mainClass", "Knot" }, { "arguments", O{ { "game", A{} }, { "jvm", A{ "-Dfab= x " } } } },
                     { "libraries", A{ O{ { "name", "org.ow2.asm:asm:9.10" } } } } };
        const O m = McVersion::merged(old, fab);
        QCOMPARE(m.value("libraries").toArray().size(), 2); // one asm, the loader's
        McVersion::Launch l;
        l.playerName = "P";
        l.demo = true;
        l.classpath = QStringList{ "a", "b" };
        const QStringList a = McVersion::arguments(m, l);
        QCOMPARE(a.mid(1), QStringList({ "-Djava.library.path=", "-cp", "a:b", "-Dfab= x ", "Knot", "--username", "P", "--demo" }));
    }

    void fabric()
    {
        m_net.files["/meta.fabricmc.net/v2/versions/loader/26.3"] = QJsonDocument(A{ O{ { "loader", O{ { "version", "0.20.1" }, { "stable", true } } } } }).toJson();
        m_net.files["/meta.fabricmc.net/v2/versions/loader/26.3/0.20.1/profile/json"] = StandIn::json({
            { "id", "fabric-loader-0.20.1-26.3" }, { "inheritsFrom", "26.3" }, { "mainClass", "Knot" },
            { "arguments", O{ { "game", A{} }, { "jvm", A{ "-DFabricMcEmu= net.minecraft.client.main.Main " } } } },
            { "libraries", A{ O{ { "name", "net.fabricmc:fabric-loader:0.20.1" }, { "url", "https://maven.fabricmc.net/" } } } } });
        const QString jar = "/maven.fabricmc.net/net/fabricmc/fabric-loader/0.20.1/fabric-loader-0.20.1.jar";
        m_net.files[jar] = "the loader";
        m_net.files[jar + ".sha1"] = StandIn::sha1("the loader").toLatin1();
        m_net.damaged[jar] = 1; // noticed through the .sha1 file
        LoaderList *l = m_core->loaders();
        l->look("fabric", "26.3");
        QTRY_COMPARE(l->best(), QString("0.20.1"));
        l->look("fabric", "b1.7.3");
        QTRY_VERIFY(l->error().contains("no Fabric for Minecraft b1.7.3"));

        const QString id = m_core->instances()->create("Modded", "26.3", "release", 0, "blue", "fabric", "0.20.1");
        QSignalSpy msg(m_core, &Core::message);
        playToEnd(id);
        QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        const QStringList a = lines(id);
        QVERIFY(a.contains("arg:Knot"));
        QVERIFY(a.contains("arg:-DFabricMcEmu= net.minecraft.client.main.Main "));
        const QString cp = a.filter("fabric-loader-0.20.1.jar").first();
        QVERIFY(cp.startsWith("arg:" + Util::path("libraries/net/fabricmc/")) && cp.endsWith("/loaders/fabric/26.3-0.20.1/fabric-loader-0.20.1-26.3.jar"));
        QCOMPARE(m_net.hits.value(jar), 2);
    }

    void forge()
    {
        const QByteArray tool = zip({ { "META-INF/MANIFEST.MF", "Manifest-Version: 1.0\r\nMain-Class: patch.\r\n Main\r\n" } });
        O toolLib = m_net.add("maven.neoforged.net/releases/t/tool/1/tool-1.jar", tool);
        toolLib.insert("path", "t/tool/1/tool-1.jar");
        const O version{ { "id", "neoforge-26.3.0.101" }, { "inheritsFrom", "26.3" }, { "mainClass", "Neo" },
                         { "arguments", O{ { "game", A{ "--fml", "x" } }, { "jvm", A{ "-DignoreList=${version_name}.jar", "-Dlibs=${library_directory}" } } } },
                         { "libraries", A{ O{ { "name", "n:made:1:client" }, { "downloads", O{ { "artifact", O{ { "path", "n/made/1/made-1-client.jar" }, { "url", "" } } } } } },
                                           O{ { "name", "n:inside:1" }, { "downloads", O{ { "artifact", O{ { "path", "n/inside/1/inside-1.jar" }, { "url", "" } } } } } } } } };
        const O profile{ { "minecraft", "26.3" }, { "libraries", A{ O{ { "name", "t:tool:1" }, { "downloads", O{ { "artifact", toolLib } } } } } },
                         { "data", O{ { "MADE", O{ { "client", "[n:made:1:client]" } } }, { "SUM", O{ { "client", "'" + StandIn::sha1("patched client") + "'" } } },
                                      { "PATCH", O{ { "client", "/data/client.lzma" } } } } },
                         { "processors", A{ O{ { "sides", A{ "server" } }, { "jar", "gone:gone:1" } },
                                            O{ { "jar", "t:tool:1" }, { "classpath", A{} }, { "args", A{ "--out", "{MADE}", "--side", "{SIDE}", "--patch", "{PATCH}" } },
                                               { "outputs", O{ { "{MADE}", "{SUM}" } } } } } } };
        const QString jar = "/maven.neoforged.net/releases/net/neoforged/neoforge/26.3.0.101/neoforge-26.3.0.101-installer.jar";
        m_net.files[jar] = zip({ { "install_profile.json", StandIn::json(profile) }, { "version.json", StandIn::json(version) }, { "data/client.lzma", "p" },
                                 { "maven/n/inside/1/inside-1.jar", "inside" }, { "maven/../../../../bad.jar", "no" } });
        const QString id = m_core->instances()->create("Neo", "26.3", "release", 0, "blue", "neoforge", "26.3.0.101");
        const QString java = Util::path("java/java-runtime-test/bin/java");

        QVERIFY(Util::writeFile(java + ".broken", "x")); // the program fails: says so, starts nothing
        QSignalSpy msg(m_core, &Core::message);
        playToEnd(id);
        QCOMPARE(msg.size(), 1);
        QVERIFY(msg.first().first().toString().contains("Setting up NeoForge failed"));
        QFile::remove(java + ".broken");
        msg.clear();

        playToEnd(id);
        QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        QCOMPARE(Util::sha1OfFile(Util::path("libraries/n/made/1/made-1-client.jar")), StandIn::sha1("patched client"));
        QVERIFY(QFileInfo::exists(Util::path("libraries/n/inside/1/inside-1.jar")));
        QVERIFY(QDir(m_dir.path()).entryList({ "bad.jar" }).isEmpty() && !QFileInfo::exists(Util::path("bad.jar")));
        const QStringList a = lines(id);
        QVERIFY(a.contains("arg:-DignoreList=neoforge-26.3.0.101.jar"));
        QVERIFY(a.contains("arg:-Dlibs=" + Util::path("libraries")));
        QVERIFY(a.filter("made-1-client.jar").first().endsWith("/neoforge-26.3.0.101.jar"));
        QVERIFY(a.filter("tool-1.jar").isEmpty());

        // Something it made went missing: made again. And repair goes through all of it.
        QFile::remove(Util::path("libraries/n/made/1/made-1-client.jar"));
        playToEnd(id);
        QVERIFY(QFileInfo::exists(Util::path("libraries/n/made/1/made-1-client.jar")));
        m_core->repair(id);
        waitFor(id, "idle");
        QCOMPARE(msg.size(), 1);
        QCOMPARE(msg.first().at(1).toBool(), false);
    }

    void oldForge()
    {
        const O info{ { "id", "1.5.2-Forge" }, { "mainClass", "launchwrapper" }, { "minecraftArguments", "--username ${auth_player_name} --tweakClass FML" },
                      { "libraries", A{ O{ { "name", "net.minecraftforge:forge:1.5.2-7" }, { "url", "http://files.minecraftforge.net/maven/" } },
                                        O{ { "name", "s:scala:1" }, { "url", "http://files.minecraftforge.net/maven/" } },
                                        O{ { "name", "s:server:1" }, { "clientreq", false } } } } };
        m_net.files["/repo1.maven.org/maven2/s/scala/1/scala-1.jar"] = "scala"; // not on Forge's server any more
        m_net.files["/maven.minecraftforge.net/net/minecraftforge/forge/1.5.2-7/forge-1.5.2-7-installer.jar"] = zip({
            { "install_profile.json", StandIn::json({ { "install", O{ { "filePath", "forge-universal.jar" }, { "path", "net.minecraftforge:forge:1.5.2-7" } } }, { "versionInfo", info } }) },
            { "forge-universal.jar", "universal" } });
        const QString id = m_core->instances()->create("Old forge", "1.5.2", "release", 0, "blue", "forge", "7");
        QSignalSpy msg(m_core, &Core::message);
        playToEnd(id);
        QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        QVERIFY(lines(id).contains("arg:--tweakClass"));
        QVERIFY(lines(id).contains("arg:--demo"));
        const QString cp = lines(id).filter("scala-1.jar").first();
        QVERIFY(cp.contains("forge-1.5.2-7.jar") && !cp.contains("server-1.jar"));
    }

    void modrinth()
    {
        auto version = [this](const QString &project, const QString &ver, const QString &type, const A &deps) {
            const QByteArray jar = zip({ { "fabric.mod.json", StandIn::json({ { "id", project.toLower() }, { "name", project }, { "version", ver } }) } });
            const O f = m_net.add("cdn.modrinth.com/" + project + "-" + ver + ".jar", jar);
            return O{ { "id", project + ver }, { "project_id", project }, { "version_number", ver }, { "version_type", type }, { "date_published", "2026-0" + ver },
                      { "dependencies", deps }, { "files", A{ O{ { "url", f.value("url") }, { "filename", project + "-" + ver + ".jar" }, { "primary", true }, { "size", f.value("size") },
                                                                { "hashes", O{ { "sha1", f.value("sha1") } } } } } } };
        };
        const A needsApi{ O{ { "project_id", "API" }, { "dependency_type", "required" } }, O{ { "project_id", "NO" }, { "dependency_type", "optional" } } };
        auto arr = [](const A &a) { return QJsonDocument(a).toJson(); };
        const O map = version("Map", "1", "release", needsApi), api = version("API", "1", "release", {});
        m_net.files["/api.modrinth.com/v2/project/Map/version"] = arr({ version("Map", "3", "beta", {}), map });
        m_net.files["/api.modrinth.com/v2/project/API/version"] = arr({ api });
        m_net.files["/api.modrinth.com/v2/project/Lonely/version"] = arr({ version("Lonely", "1", "release", { O{ { "project_id", "Old" }, { "dependency_type", "required" } } }) });
        m_net.files["/api.modrinth.com/v2/project/Old/version"] = "[]";
        m_net.files["/api.modrinth.com/v2/project/Old"] = "{\"title\":\"Old Library\"}";
        m_net.files["/api.modrinth.com/v2/projects"] = arr({ O{ { "id", "Map" }, { "title", "Big Map" }, { "project_type", "mod" } }, O{ { "id", "API" }, { "title", "The API" }, { "project_type", "mod" } } });
        QByteArray asked;
        m_net.handlers["/api.modrinth.com/v2/search"] = [&](const QByteArray &h, const QByteArray &) {
            asked = QByteArray::fromPercentEncoding(h.split('\n').first());
            return StandIn::Answer{ 200, StandIn::json({ { "total_hits", 1 }, { "hits", A{ O{ { "project_id", "Map" }, { "title", "Big Map" } } } } }) };
        };
        Modrinth *m = m_core->modrinth();
        Content *c = m_core->content();
        QSignalSpy msg(m_core, &Core::message);
        c->setInstance("modded");
        m->open("modded", "mod");
        QTRY_COMPARE(m->count(), 1);
        QVERIFY2(asked.contains("[[\"project_type:mod\"],[\"versions:26.3\"],[\"categories:fabric\"]]"), asked);
        const QModelIndex hit = m->index(0);
        const int progress = Qt::UserRole + 6;
        m->install("Map");
        QCOMPARE(m->data(hit, progress).toString(), QString("installing"));
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Big Map is installed, with one other it needs."));
        QTRY_COMPARE(c->count(), 2);
        QCOMPARE(m->data(hit, progress).toString(), QString("installed"));
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 2).toString(), QString("Big Map"));
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 3).toString(), QString("1")); // the release, not the newer beta

        // Off and on again
        c->setEnabled("Map-1.jar", false);
        const QString mods = m_core->instances()->find("modded")->gameDir() + "/mods/";
        QVERIFY(QFileInfo::exists(mods + "Map-1.jar.disabled") && !QFileInfo::exists(mods + "Map-1.jar"));
        QTRY_COMPARE(c->data(c->index(0), Qt::UserRole + 1).toBool(), false);
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 2).toString(), QString("Big Map"));
        c->setEnabled("Map-1.jar.disabled", true);
        QTRY_COMPARE(c->data(c->index(0), Qt::UserRole + 1).toBool(), true);

        // Something it needs doesn't exist for this version: nothing is left behind
        msg.clear();
        m->install("Lonely");
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(msg.first().first().toString().contains("Old Library"), qPrintable(msg.first().first().toString()));
        QCOMPARE(QDir(mods).entryList(QDir::Files).size(), 2);

        // Removing what another one needs says so
        msg.clear();
        c->remove("API-1.jar");
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(msg.first().first().toString().contains("needed by Big Map"), qPrintable(msg.first().first().toString()));
        QVERIFY(QFileInfo::exists(m_dir.path() + "/.qttest/share/Trash/files/API-1.jar")); // the Trash, not wherever this runs
        QVERIFY(!QFileInfo::exists("files/API-1.jar"));
        QTRY_COMPARE(c->count(), 1);

        // Put in by hand: noticed by itself, and recognised by its checksum
        const QByteArray jar = m_net.files.value("/cdn.modrinth.com/API-1.jar");
        m_net.handlers["/api.modrinth.com/v2/version_files"] = [&](const QByteArray &, const QByteArray &b) {
            return b.contains(StandIn::sha1(jar).toLatin1()) ? StandIn::Answer{ 200, StandIn::json({ { StandIn::sha1(jar), api } }) } : StandIn::Answer{ 200, "{}" };
        };
        QVERIFY(Util::writeFile(mods + "renamed.jar", jar));
        QTRY_COMPARE(c->count(), 2);
        QTRY_COMPARE(c->data(c->index(1), Qt::UserRole + 2).toString(), QString("The API"));
        QVERIFY(Content::installedProjects("modded").contains("API"));
        QVERIFY(m->groups().size() == 2 && m->groups().last().toMap()["options"].toList().size() > 10); // there without Modrinth's list too
        // Filters: some are joined by "or", most by "and"
        m_net.files["/api.modrinth.com/v2/tag/category"] = QJsonDocument(A{ O{ { "name", "storage" }, { "project_type", "mod" }, { "header", "categories" } }, O{ { "name", "brand-new" }, { "project_type", "mod" }, { "header", "categories" } },
            O{ { "name", "64x" }, { "project_type", "resourcepack" }, { "header", "resolutions" } }, O{ { "name", "512x+" }, { "project_type", "resourcepack" }, { "header", "resolutions" } }, O{ { "name", "gui" }, { "project_type", "resourcepack" }, { "header", "features" } } }).toJson();
        m->open("modded", "mod");
        QTRY_VERIFY(!m->groups().isEmpty() && m->groups().last().toMap()["options"].toList().size() == 2); // what Modrinth says now
        QCOMPARE(m->groups().last().toMap()["options"].toList().at(0).toMap()["text"].toString(), QString("Brand new"));
        const auto facets = [&] { const QByteArray q = asked.mid(asked.indexOf("facets=") + 7); return q.left(q.indexOf("]]") + 2); };
        const auto search = [&](const std::function<void()> &change) { asked.clear(); change(); for (int k = 0; k < 200 && (asked.isEmpty() || m->busy()); ++k) QTest::qWait(10); return facets(); };
        QCOMPARE(search([&] { m->setFilter("side", "client"); }), QByteArray("[[\"project_type:mod\"],[\"versions:26.3\"],[\"categories:fabric\"],[\"environment:client_only\",\"environment:client_only_server_optional\",\"environment:client_or_server\",\"environment:client_or_server_prefers_both\"]]"));
        m->setFilter("side", "");
        QCOMPARE(search([&] { m->toggleCategory("storage"); m->toggleCategory("brand-new"); }), QByteArray("[[\"project_type:mod\"],[\"versions:26.3\"],[\"categories:fabric\"],[\"categories:storage\"],[\"categories:brand-new\"]]"));
        QVERIFY(asked.contains("index=downloads"));
        search([&] { m->setFilter("sort", "updated"); });
        QVERIFY(asked.contains("index=updated"));
        QCOMPARE(m->filtering(), 2);
        // Each kind has its own
        search([&] { m->open("modded", "resourcepack"); });
        QCOMPARE(m->filtering(), 0);
        QCOMPARE(search([&] { m->toggleCategory("64x"); m->toggleCategory("gui"); m->toggleCategory("512x+"); }), QByteArray("[[\"project_type:resourcepack\"],[\"versions:26.3\"],[\"categories:gui\"],[\"categories:64x\",\"categories:512x+\"]]"));
        search([&] { m->open({}, "modpack"); });
        QCOMPARE(search([&] { m->setFilter("version", "1.21.1"); m->setFilter("loader", "neoforge"); }), QByteArray("[[\"project_type:modpack\"],[\"versions:1.21.1\"],[\"categories:neoforge\"]]"));
        search([&] { m->open("modded", "mod"); });
        QCOMPARE(m->filtering(), 2);
        m->clearFilters();
        QCOMPARE(m->filters(), (QVariantMap{ { "sort", "updated" } }));
        m->setFilter("sort", "");
        QTRY_VERIFY(!m->busy());
        QVERIFY(Modrinth::usualTags().size() > 50);
        QCOMPARE(Modrinth::tagTitle("kitchen-sink"), QString("Kitchen sink"));
        m_net.handlers.remove("/api.modrinth.com/v2/search");

        // ---- A newer Map comes out, which needs something new. Map is switched off, and stays off.
        c->setEnabled("Map-1.jar", false);
        O newer = version("Map", "2", "release", { O{ { "project_id", "Extra" }, { "dependency_type", "required" } } });
        newer.insert("game_versions", A{ "26.3" });
        m_net.files["/api.modrinth.com/v2/version/Map2"] = StandIn::json(newer);
        m_net.files["/api.modrinth.com/v2/project/Extra/version"] = arr({ version("Extra", "1", "release", {}) });
        m_net.files["/api.modrinth.com/v2/projects"] = arr({ O{ { "id", "Map" }, { "title", "Big Map" }, { "project_type", "mod" } }, O{ { "id", "Extra" }, { "title", "Extra" }, { "project_type", "mod" } } });
        const QString mapSha = StandIn::sha1(m_net.files.value("/cdn.modrinth.com/Map-1.jar")), apiSha = StandIn::sha1(jar);
        QByteArray question;
        m_net.handlers["/api.modrinth.com/v2/version_files/update"] = [&](const QByteArray &, const QByteArray &b) {
            question = b;
            return StandIn::Answer{ 200, StandIn::json({ { mapSha, newer }, { apiSha, api } }) }; // API is already the newest
        };
        m_core->instances()->update("modded", { { "loaderVersion", "0.20.1" } });
        c->setKind("shader");
        c->setKind("mod");
        QTRY_COMPARE(c->updates(), 1);
        QVERIFY2(question.contains("\"version_types\":[\"release\"]") && question.contains("\"game_versions\":[\"26.3\"]"), question);
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 6).toString(), QString("2"));

        // One that fails leaves the old one alone
        const QByteArray extra = m_net.files.take("/cdn.modrinth.com/Extra-1.jar");
        msg.clear();
        m->updateAll();
        QTRY_COMPARE_WITH_TIMEOUT(msg.size(), 1, 10000);
        QVERIFY(msg.first().at(1).toBool());
        QVERIFY(QFileInfo::exists(mods + "Map-1.jar.disabled") && !QFileInfo::exists(mods + "Map-2.jar"));
        m_net.files["/cdn.modrinth.com/Extra-1.jar"] = extra;
        msg.clear();
        m->updateAll();
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Big Map is up to date. New ones they need: 1."));
        QCOMPARE(QDir(mods).entryList(QDir::Files, QDir::Name), QStringList({ "Extra-1.jar", "Map-2.jar.disabled", "renamed.jar" }));
        QVERIFY(QDir(mods + "../..").entryList({ ".staging*" }, QDir::AllEntries | QDir::Hidden).isEmpty());
        QVERIFY(QFileInfo::exists(m_dir.path() + "/.qttest/share/Trash/files/Map-1.jar.disabled"));
        QTRY_COMPARE(c->updates(), 0);

        // On another Minecraft version it says which ones aren't made for it
        QTRY_COMPARE(c->count(), 3);
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 7).toBool(), true);
        m_core->instances()->update("modded", { { "version", "26.4" } });
        QCOMPARE(c->data(c->index(0), Qt::UserRole + 7).toBool(), false); // Big Map lists 26.3
        m_core->instances()->update("modded", { { "version", "26.3" } });
        m_net.handlers.remove("/api.modrinth.com/v2/version_files/update");
        m_net.handlers.remove("/api.modrinth.com/v2/version_files");
    }

    void modVersions()
    {
        // Goes on with "modded": Big Map 2 (off), Extra, and the API
        ModVersions *v = m_core->modVersions();
        Content *c = m_core->content();
        Modrinth *m = m_core->modrinth();
        const QString mods = m_core->instances()->find("modded")->gameDir() + "/mods/";
        auto ver = [this](const char *id, const char *n, const char *type, const char *date, const char *game, const char *notes) {
            const O f = m_net.add(QString("cdn.modrinth.com/Map-") + n + ".jar", zip({ { "fabric.mod.json", StandIn::json({ { "id", "map" }, { "name", "Map" }, { "version", n } }) } }));
            return O{ { "id", id }, { "project_id", "Map" }, { "version_number", n }, { "name", "x" }, { "version_type", type }, { "date_published", date }, { "game_versions", A{ game } }, { "loaders", A{ "fabric" } }, { "changelog", notes }, { "dependencies", A{} },
                      { "files", A{ O{ { "url", f.value("url") }, { "filename", QString("Map-") + n + ".jar" }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } };
        };
        const A all{ ver("Map1", "1", "release", "2026-01-01T00:00:00Z", "26.3", "one"), ver("Map3", "3", "release", "2026-03-01T00:00:00Z", "26.3", "## three"), ver("Map2", "2", "release", "2026-02-01T00:00:00Z", "26.3", ""), ver("Map4", "4", "beta", "2026-04-01T00:00:00Z", "26.4", "four") };
        QByteArray asked, notes;
        m_net.handlers["/api.modrinth.com/v2/project/Map/version"] = [&](const QByteArray &h, const QByteArray &) { asked = QByteArray::fromPercentEncoding(h.split('\n').first()); return StandIn::Answer{ 200, QJsonDocument(all).toJson() }; };
        m_net.handlers["/api.modrinth.com/v2/versions"] = [&](const QByteArray &h, const QByteArray &) { notes = QByteArray::fromPercentEncoding(h.split('\n').first()); return StandIn::Answer{ 200, QJsonDocument(all).toJson() }; };
        for (const QJsonValue &x : all) m_net.files["/api.modrinth.com/v2/version/" + x.toObject().value("id").toString()] = StandIn::json(x.toObject());
        c->setInstance("modded");
        c->setKind("mod");
        QTRY_COMPARE(c->count(), 3);
        v->look("modded", "mod", "Map");
        QVERIFY(v->busy());
        QTRY_COMPARE(v->list().size(), 4);
        QVERIFY2(asked.contains("loaders=[\"fabric\"]") && !asked.contains("game_versions"), asked);
        QStringList order;
        for (const QVariant &x : v->list()) order << x.toMap().value("id").toString() + (x.toMap().value("fits").toBool() ? "" : "!");
        QCOMPARE(order, QStringList({ "Map4!", "Map3", "Map2", "Map1" }));
        v->read({ "Map3", "Map2" });
        QTRY_VERIFY(!v->reading());
        QVERIFY2(notes.contains("[\"Map3\",\"Map2\"]"), notes);
        QVERIFY2(v->notes().contains("### 3, 1 Mar 2026") && v->notes().contains("**three**") && v->notes().contains("didn't write"), qPrintable(v->notes()));

        const QString t = ModVersions::tidy("# Big\r\n![a](http://x/y.png)[![b](c)](d) <img src=x onerror=y>text<br>next <https://a.example/b>\nUnder\n-----\n`a < b` <script>bad <unfinished\n\n\n\nend");
        QVERIFY2(!t.contains("png") && !t.contains("<img") && !t.contains("<script") && !t.contains("<unf") && t.contains("**Big**") && t.contains("**Under**") && t.contains("https://a.example/b") && t.contains("a < b") && !t.contains("\n\n\n"), qPrintable(t));

        // An older one, kept: it stays off as it was, and updates leave it alone
        QSignalSpy msg(m_core, &Core::message);
        m->use("modded", "mod", "Map", "Map1", true);
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Big Map 1 is installed."));
        QTRY_VERIFY(QFileInfo::exists(mods + "Map-1.jar.disabled") && !QFileInfo::exists(mods + "Map-2.jar.disabled"));
        const QString sha = StandIn::sha1(m_net.files.value("/cdn.modrinth.com/Map-1.jar"));
        m_net.handlers["/api.modrinth.com/v2/version_files/update"] = [&](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 200, StandIn::json({ { sha, all.at(1).toObject() } }) }; };
        c->setKind("shader");
        c->setKind("mod");
        auto row = [c](const QString &name) { for (int i = 0; i < c->count(); ++i) if (c->data(c->index(i), Qt::UserRole + 2).toString() == name) return i; return -1; };
        QTRY_COMPARE(c->sorts().value("newer").toInt(), 1);
        QCOMPARE(c->updates(), 0);
        QVERIFY(c->data(c->index(row("Big Map")), Qt::UserRole + 8).toBool());
        msg.clear();
        m->updateAll();
        m->updateSome({ "Map" });
        QTest::qWait(50);
        QVERIFY(msg.isEmpty() && !m->updating());
        c->setLocked("Map", false);
        QCOMPARE(c->updates(), 1);
        QVERIFY(!Content::readIndex("modded").value("mods/Map-1.jar").toObject().contains("locked"));
        c->setLocked("Map", true);
        // Moved on by hand it's still kept, unless said otherwise
        msg.clear();
        m->use("modded", "mod", "Map", "Map2", true);
        QTRY_COMPARE(msg.size(), 1);
        QTRY_VERIFY(Content::readIndex("modded").value("mods/Map-2.jar").toObject().value("locked").toBool());
        msg.clear();
        m->use("modded", "mod", "Map", "Map3", false);
        QTRY_COMPARE(msg.size(), 1);
        QTRY_COMPARE(c->count(), 3);
        QVERIFY(!Content::readIndex("modded").value("mods/Map-3.jar").toObject().contains("locked"));

        // Searching and sorting out. Libraries that nothing asks for any more, by project or by mod id
        QJsonObject idx = Content::readIndex("modded");
        for (const QString &k : idx.keys()) { QJsonObject o = idx.value(k).toObject(); o.remove("library"); o.insert("requires", A{}); idx.insert(k, o); }
        Util::writeJson(Content::indexFile("modded"), idx);
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(A{ O{ { "id", "Extra" }, { "categories", A{ "library" } } }, O{ { "id", "API" }, { "categories", A{ "library", "utility" } } }, O{ { "id", "Map" }, { "categories", A{ "adventure" } } } }).toJson();
        Util::writeFile(mods + "mine.jar", zip({ { "fabric.mod.json", StandIn::json({ { "id", "mine" }, { "name", "Mine" }, { "version", "1" }, { "depends", O{ { "api", "*" }, { "fabricloader", "*" } } } }) } }));
        c->setInstance({});
        c->setInstance("modded");
        QTRY_COMPARE(c->count(), 4);
        QTRY_COMPARE(c->sorts().value("spare").toInt(), 1);
        ContentView view;
        view.of(c);
        QCOMPARE(view.count(), 4);
        view.setShow("spare");
        QCOMPARE(view.count(), 1);
        QCOMPARE(view.data(view.index(0, 0), Qt::UserRole + 2).toString(), QString("Extra"));
        view.setShow("off");
        QCOMPARE(view.count(), 1);
        view.setShow("all");
        view.setWords("BIG ma");
        QCOMPARE(view.count(), 1);
        QFile::remove(mods + "mine.jar");
        QTRY_COMPARE(c->sorts().value("spare").toInt(), 2); // nothing needs the API any more either
        QCOMPARE(view.count(), 1);
        // The needs of other loaders' mods
        Util::writeFile(m_dir.path() + "/f.jar", zip({ { "META-INF/mods.toml", "[[mods]]\nmodId=\"a\"\ndisplayName=\"A\"\nversion=\"1\"\n[[dependencies.a]]\n    modId=\"forge\"\n    mandatory=true\n[[dependencies.a]]\nmodId='geckolib'\n" } }));
        const auto f = Content::read(m_dir.path() + "/f.jar", "mod");
        QCOMPARE(f.needs, QStringList({ "forge", "geckolib" }));
        QCOMPARE(f.gives.at(0), QString("a"));
        for (const char *h : { "/api.modrinth.com/v2/project/Map/version", "/api.modrinth.com/v2/versions", "/api.modrinth.com/v2/version_files/update" }) m_net.handlers.remove(h);
    }

    static QStringList tree(const QString &dir)
    {
        QStringList out;
        QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) out << QDir(dir).relativeFilePath(it.next());
        out.sort();
        return out;
    }

    void modpack()
    {
        O mod = m_net.add("cdn.modrinth.com/data/P/m.jar", "a mod");
        auto file = [](const O &f, const QString &path, const QString &client) {
            return O{ { "path", path }, { "hashes", O{ { "sha1", f.value("sha1") } } }, { "env", O{ { "client", client } } }, { "downloads", A{ f.value("url") } }, { "fileSize", f.value("size") } };
        };
        const O index{ { "formatVersion", 1 }, { "name", "My Pack" }, { "dependencies", O{ { "minecraft", "26.3" }, { "fabric-loader", "0.20.1" } } },
                       { "files", A{ file(mod, "mods/m.jar", "required"), file(mod, "mods/server.jar", "unsupported") } } };
        const QByteArray pack = zip({ { "modrinth.index.json", StandIn::json(index) }, { "overrides/config/a.txt", "first" }, { "client-overrides/config/a.txt", "second" },
                                      { "overrides/../../../evil.txt", "no" }, { "server-overrides/s.txt", "no" } });
        const O f = m_net.add("cdn.modrinth.com/pack.mrpack", pack);
        m_net.files["/api.modrinth.com/v2/version/V1"] = StandIn::json({ { "id", "V1" }, { "files", A{ O{ { "url", f.value("url") }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } });
        QSignalSpy msg(m_core, &Core::message), made(m_core->packs(), &Packs::created);
        m_core->packs()->install("PROJ", "Pack Title", "V1");
        QCOMPARE(made.size(), 1);
        const QString id = made.first().first().toString();
        QList<double> bar; // one that only goes up
        QStringList said;
        const auto watch = connect(m_core->instances(), &InstanceStore::instanceChanged, this, [&](const QString &x) {
            const QVariantMap i = m_core->instances()->get(x);
            if (x == id && i.value("state_") == "preparing") { bar << i.value("progress").toDouble(); said << i.value("status").toString(); }
        });
        m_core->play(id); // not while it's being made
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Pack Title is ready to play."));
        disconnect(watch);
        QVERIFY(std::is_sorted(bar.begin(), bar.end()) && bar.first() >= 0 && bar.last() > 0.95);
        QVERIFY(said.contains("Reading the modpack") && said.contains("Unpacking"));
        const QString dir = Util::path("instances/" + id);
        QCOMPARE(tree(dir), QStringList({ "instance.json", "minecraft/config/a.txt", "minecraft/mods/m.jar" }));
        QFile a(dir + "/minecraft/config/a.txt");
        QVERIFY(a.open(QIODevice::ReadOnly));
        QCOMPARE(a.readAll(), QByteArray("second"));
        const O saved = Util::readJson(dir + "/instance.json");
        QCOMPARE(saved.value("loader").toString() + saved.value("loaderVersion").toString() + saved.value("version").toString(), QString("fabric0.20.126.3"));
        QCOMPARE(saved.value("pack").toString(), QString("PROJ"));
        msg.clear();
        playToEnd(id);
        QVERIFY(msg.isEmpty());
        QVERIFY(lines(id).contains("arg:Knot"));

        // From a file, named by the pack itself. Then ones that can't work: nothing stays behind.
        const QString path = m_dir.path() + "/download.mrpack";
        Util::writeFile(path, pack);
        m_core->packs()->installFile(path);
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("My Pack is ready to play."));
        QVERIFY(QFileInfo::exists(path)); // theirs, left alone
        const int before = m_core->instances()->count();
        const QStringList folders = QDir(Util::path("instances")).entryList(QDir::Dirs);
        O outside = index, elsewhere = index;
        outside.insert("files", A{ file(mod, "../../x.jar", "required") });
        elsewhere.insert("files", A{ O{ { "path", "mods/x.jar" }, { "hashes", mod }, { "downloads", A{ "https://example.com/x.jar" } } } });
        for (const QByteArray &bad : { zip({ { "modrinth.index.json", StandIn::json(outside) } }), zip({ { "modrinth.index.json", StandIn::json(elsewhere) } }), QByteArray("not a zip") }) {
            Util::writeFile(path, bad);
            msg.clear();
            m_core->packs()->installFile(path);
            QTRY_COMPARE(msg.size(), 1);
            QVERIFY(msg.first().at(1).toBool());
            QCOMPARE(m_core->instances()->count(), before);
        }
        QCOMPARE(QDir(Util::path("instances")).entryList(QDir::Dirs), folders);

        // Cancelled
        Util::writeFile(path, pack);
        made.clear();
        m_core->packs()->installFile(path);
        m_core->stop(made.first().first().toString());
        QTest::qWait(300);
        QCOMPARE(QDir(Util::path("instances")).entryList(QDir::Dirs), folders);

        // Closed halfway last time: cleared away at the next start
        Util::writeFile(Util::path("instances/half/.unfinished"), "");
        Util::writeFile(Util::path("instances/half/minecraft/mods/x.jar"), "x");
        InstanceStore again;
        QVERIFY(!again.find("half") && !QFileInfo::exists(Util::path("instances/half")));
        QCOMPARE(again.count(), before);
    }

    void modpackUpdate()
    {
        const QString id = "pack-title";
        const QString game = m_core->instances()->find(id)->gameDir() + "/";
        auto cdn = [this](const QString &project, const QString &name, const QByteArray &data) {
            const O f = m_net.add("cdn.modrinth.com/data/" + project + "/versions/x/" + name, data);
            return O{ { "path", "mods/" + name }, { "hashes", O{ { "sha1", f.value("sha1") } } }, { "downloads", A{ f.value("url") } }, { "fileSize", f.value("size") } };
        };
        auto pack = [this](const QString &ver, const A &files, QHash<QString, QByteArray> over) {
            over.insert("modrinth.index.json", StandIn::json({ { "formatVersion", 1 }, { "dependencies", O{ { "minecraft", "26.3" }, { "fabric-loader", "0.20.1" } } }, { "files", files } }));
            const O f = m_net.add("cdn.modrinth.com/" + ver + ".mrpack", zip(over));
            return O{ { "id", ver }, { "version_number", ver + ".0" }, { "version_type", "release" }, { "date_published", "2026-0" + ver.right(1) },
                      { "files", A{ O{ { "url", f.value("url") }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } };
        };
        const O same = cdn("SAME", "same.jar", "same"), gone = cdn("GONE", "gone.jar", "gone"), a1 = cdn("AAA", "a-1.jar", "a one"), a2 = cdn("AAA", "a-2.jar", "a two"),
                b1 = cdn("BBB", "b-1.jar", "b one"), b3 = cdn("BBB", "b-3.jar", "b three"), extra = cdn("NEW", "new.jar", "new");
        const O v1 = pack("V1", { same, gone, a1, b1 }, { { "overrides/config/pack.txt", "old" }, { "overrides/config/mine.txt", "old" }, { "overrides/config/dropped.txt", "x" }, { "overrides/config/deleted.txt", "1" } });
        const O v2 = pack("V2", { same, a2, b3, extra }, { { "overrides/config/pack.txt", "new" }, { "overrides/config/mine.txt", "new" }, { "overrides/config/deleted.txt", "2" }, { "overrides/config/fresh.txt", "f" } });
        m_net.files["/api.modrinth.com/v2/project/PROJ/version"] = QJsonDocument(A{ v2, v1 }).toJson();
        m_net.files["/api.modrinth.com/v2/versions"] = QJsonDocument(A{ v2, v1 }).toJson();

        // The instance as V1 left it, and then lived in
        QDir(game + "mods").removeRecursively();
        QDir(game + "config").removeRecursively();
        Util::writeFile(game + "mods/same.jar", "same");
        Util::writeFile(game + "mods/gone.jar", "gone");
        Util::writeFile(game + "mods/a-1.jar.disabled", "a one");  // switched off
        Util::writeFile(game + "mods/b-2.jar", "b two");           // updated by hand
        Util::writeFile(game + "mods/own.jar", "own");             // added by hand
        Util::writeFile(game + "config/pack.txt", "old");
        Util::writeFile(game + "config/mine.txt", "changed");
        Util::writeFile(game + "config/dropped.txt", "x");
        Util::writeFile(game + "saves/W/level.dat", level("W", true));
        Content::addToIndex(id, { { "mods/a-1.jar", O{ { "project", "AAA" } } }, { "mods/b-2.jar", O{ { "project", "BBB" } } } });

        Packs *p = m_core->packs();
        QSignalSpy newer(p, &Packs::newerChanged), msg(m_core, &Core::message);
        p->check(id);
        QTRY_COMPARE(newer.size(), 1);
        QCOMPARE(p->newer(id).value("name").toString(), QString("V2.0"));

        // A download that fails changes nothing
        const QStringList before = tree(game);
        const QByteArray keep = m_net.files.take("/cdn.modrinth.com/data/NEW/versions/x/new.jar");
        p->update(id, "V2");
        QTRY_COMPARE_WITH_TIMEOUT(msg.size(), 1, 10000);
        QVERIFY(msg.first().at(1).toBool());
        QCOMPARE(tree(game), before);
        QCOMPARE(m_core->instances()->find(id)->packVersion, QString("V1"));
        m_net.files["/cdn.modrinth.com/data/NEW/versions/x/new.jar"] = keep;

        msg.clear();
        p->update(id, "V2");
        QTRY_COMPARE_WITH_TIMEOUT(msg.size(), 1, 10000);
        QCOMPARE(msg.first().first().toString(), QString("Pack Title is updated. A settings file you had changed was kept."));
        QCOMPARE(tree(game + "mods"), QStringList({ "a-2.jar.disabled", "b-3.jar", "new.jar", "own.jar", "same.jar" }));
        QCOMPARE(tree(game + "config"), QStringList({ "fresh.txt", "mine.txt", "pack.txt" }));
        auto read = [&](const QString &f) { QFile x(game + f); return x.open(QIODevice::ReadOnly) ? x.readAll() : QByteArray(); };
        QCOMPARE(read("config/pack.txt") + read("config/mine.txt"), QByteArray("newchanged"));
        QCOMPARE(m_core->instances()->find(id)->packVersion, QString("V2"));
        QVERIFY(p->newer(id).isEmpty());
        QVERIFY(QDir(Util::path("instances/" + id)).entryList({ ".staging*" }, QDir::AllEntries | QDir::Hidden).isEmpty());
        QCOMPARE(tree(Util::path("instances/" + id + "/backups/W")).size(), 2); // before each try
    }

private:
    static QByteArray jar(const QString &id, const QString &version = "1") { return zip({ { "fabric.mod.json", StandIn::json({ { "id", id }, { "name", id }, { "version", version } }) } }); }

private slots:
    // The same mod dropped in by hand and then from Modrinth
    void sameModTwice()
    {
        for (const char *p : { "search", "version_files/update", "version_files" }) m_net.handlers.remove(QStringLiteral("/api.modrinth.com/v2/") + QLatin1String(p)); // they refer to what's gone
        m_net.files["/api.modrinth.com/v2/version_files"] = "{}";
        m_core->instances()->create("Twice", "26.3", "release", 0, "red", "fabric", "0.20.1");
        const QString mods = m_core->instances()->find("twice")->gameDir() + "/mods/";
        Util::writeFile(mods + "lib-mine.jar", jar("lib"));
        Util::writeFile(mods + "map-mine.jar.disabled", jar("map", "0"));
        auto version = [this](const QString &project, const QByteArray &data, const A &deps) {
            const O f = m_net.add("cdn.modrinth.com/" + project + ".jar", data);
            return QJsonDocument(A{ O{ { "id", project + "1" }, { "project_id", project }, { "version_type", "release" }, { "dependencies", deps },
                { "files", A{ O{ { "url", f.value("url") }, { "filename", project + ".jar" }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } } }).toJson();
        };
        m_net.files["/api.modrinth.com/v2/project/TMAP/version"] = version("TMAP", jar("map"), { O{ { "project_id", "TLIB" }, { "dependency_type", "required" } } });
        m_net.files["/api.modrinth.com/v2/project/TLIB/version"] = version("TLIB", jar("lib", "2"), {});
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(A{ O{ { "id", "TMAP" }, { "title", "Map" }, { "project_type", "mod" } }, O{ { "id", "TLIB" }, { "title", "Lib" }, { "project_type", "mod" } } }).toJson();
        QSignalSpy msg(m_core, &Core::message);
        m_core->content()->setInstance("twice");
        m_core->content()->setKind("mod");
        m_core->modrinth()->open("twice", "mod");
        m_core->modrinth()->install("TMAP");
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Map is installed."));
        // What was asked for replaces it, and stays off; what only comes along doesn't
        QCOMPARE(tree(mods), QStringList({ "TMAP.jar.disabled", "lib-mine.jar" }));
    }

    void versionCheckAndUndo()
    {
        const QString id = "twice", mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        QDir(mods).removeRecursively();
        QFile::remove(Content::indexFile(id));
        const QByteArray mr = jar("modr"), mr2 = jar("modr", "2");
        const QHash<QString, QByteArray> now{ { "modr-1.jar", mr }, { "minimap-3.jar", jar("minimap", "3") }, { "stuck.jar", jar("stuck") }, { "own.jar", jar("own") }, { "off.jar.disabled", jar("off") } };
        for (auto it = now.begin(); it != now.end(); ++it) Util::writeFile(mods + it.key(), it.value());
        auto entry = [](const char *p, const char *v, const QByteArray &d) { return O{ { "project", p }, { "version", v }, { "title", p }, { "sha1", StandIn::sha1(d) }, { "games", A{ "26.3" } }, { "channel", "release" } }; };
        Content::addToIndex(id, { { "mods/modr-1.jar", entry("MODR", "M1", mr) }, { "mods/minimap-3.jar", entry("MINI", "I3", jar("minimap", "3")) }, { "mods/stuck.jar", entry("STUCK", "S1", jar("stuck")) } });
        const O f = m_net.add("cdn.modrinth.com/modr-2.jar", mr2);
        const O v2{ { "id", "M2" }, { "project_id", "MODR" }, { "version_number", "2" }, { "version_type", "beta" }, { "game_versions", A{ "1.5.2" } }, { "loaders", A{ "fabric" } },
                    { "files", A{ O{ { "url", f.value("url") }, { "filename", "modr-2.jar" }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } };
        m_net.files["/api.modrinth.com/v2/version/M2"] = StandIn::json(v2);
        const O g = m_net.add("cdn.modrinth.com/minimap-old.jar", jar("minimap", "old"));
        const O i2{ { "id", "I2" }, { "project_id", "MINI" }, { "version_number", "old" }, { "version_type", "release" }, { "game_versions", A{ "1.5.2" } }, { "loaders", A{ "fabric" } },
                    { "files", A{ O{ { "url", g.value("url") }, { "filename", "minimap-old.jar" }, { "primary", true }, { "size", g.value("size") }, { "hashes", O{ { "sha1", g.value("sha1") } } } } } } };
        m_net.files["/api.modrinth.com/v2/version/I2"] = StandIn::json(i2);
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(A{ O{ { "id", "MODR" }, { "title", "Modr" }, { "project_type", "mod" } }, O{ { "id", "MINI" }, { "title", "Minimap" }, { "project_type", "mod" } } }).toJson();
        const auto oldHandler = m_net.handlers.value("/api.modrinth.com/v2/version_files/update");
        m_net.handlers["/api.modrinth.com/v2/version_files/update"] = [&](const QByteArray &, const QByteArray &b) {
            // A release for one, only a beta for the other, and both only for the other Minecraft version
            const O o = QJsonDocument::fromJson(b).object();
            const A hashes = o.value("hashes").toArray();
            O out;
            if (!o.value("game_versions").toArray().contains("1.5.2")) return StandIn::Answer{ 200, "{}" };
            if (const QString h = StandIn::sha1(jar("minimap", "3")); hashes.contains(h)) out.insert(h, i2);
            if (!o.contains("version_types") && hashes.contains(StandIn::sha1(mr))) out.insert(StandIn::sha1(mr), v2);
            return StandIn::Answer{ 200, StandIn::json(out) };
        };
        ModCheck *c = m_core->modCheck();
        c->look(id, "1.5.2", "fabric");
        QTRY_VERIFY(!c->busy());
        QVERIFY(c->error().isEmpty());
        QCOMPARE(c->total(), 4);
        QCOMPARE(c->ready(), 2);
        QCOMPARE(c->missing(), QStringList{ "STUCK" });
        QCOMPARE(c->unknown(), QStringList{ "own" });

        QSignalSpy msg(m_core, &Core::message);
        const QStringList was = tree(mods);
        m_core->change(id, { { "version", "1.5.2" }, { "type", "release" }, { "loader", "fabric" }, { "loaderVersion", "0.20.1" } }, false, true);
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(!msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        QCOMPARE(tree(mods), QStringList({ "minimap-old.jar", "modr-2.jar", "off.jar.disabled", "own.jar", "stuck.jar.disabled" }));

        History *h = m_core->history();
        h->setInstance(id);
        const QVariantMap e = h->entries().first().toMap();
        QCOMPARE(e.value("why").toString(), QString("Before changing to Minecraft 1.5.2"));
        QCOMPARE(e.value("version").toString() + e.value("mods").toString(), QString("26.34"));
        h->restore(e.value("id").toString());
        QCOMPARE(tree(mods), was);
        for (auto it = now.begin(); it != now.end(); ++it) { QFile x(mods + it.key()); QVERIFY(x.open(QIODevice::ReadOnly)); QCOMPARE(x.readAll(), it.value()); }
        QCOMPARE(m_core->instances()->find(id)->version, QString("26.3"));
        QCOMPARE(Content::readIndex(id).value("mods/modr-1.jar").toObject().value("version").toString(), QString("M1"));
        // And that can be undone too
        h->restore(h->entries().first().toMap().value("id").toString());
        QVERIFY(QFileInfo::exists(mods + "modr-2.jar") && !QFileInfo::exists(mods + "modr-1.jar"));
        h->restore("../../survival-world");
        QVERIFY(QFileInfo::exists(mods + "modr-2.jar"));
        for (int i = 0; i < 20; ++i) { History::take(id, "x"); QTest::qWait(2); }
        QCOMPARE(h->entries().size(), History::Keep);
        // The oldest one, which making room would throw out
        h->restore(h->entries().last().toMap().value("id").toString());
        QVERIFY(QFileInfo::exists(mods + "modr-2.jar"));
        if (oldHandler) m_net.handlers["/api.modrinth.com/v2/version_files/update"] = oldHandler;
        else m_net.handlers.remove("/api.modrinth.com/v2/version_files/update");
    }

    void windowModes()
    {
        const QString id = "survival-world", options = m_core->instances()->find(id)->gameDir() + "/options.txt";
        auto text = [&] { QFile f(options); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
        QFile::remove(options);
        auto set = [&](const char *mode, int w = 0, int h = 0) { m_core->instances()->update(id, { { "window", mode }, { "width", w }, { "height", h } }); playToEnd(id); };
        set("windowed", 1600, 900);
        QVERIFY(lines(id).contains("arg:1600") && text().isEmpty());
        set("fullscreen", 1600, 900);
        QVERIFY(!lines(id).contains("arg:1600"));
        QCOMPARE(text(), QByteArray("fullscreen:true\n"));
        Util::writeFile(options, "version:1\nfullscreen:true\nfov:0.0\n");
        set("auto");
        QCOMPARE(text(), QByteArray("version:1\nfullscreen:true\nfov:0.0\n")); // Minecraft's own business
        m_core->setDefaultWindow({ { "mode", "windowed" }, { "width", 1280 }, { "height", 720 } });
        set("");
        QVERIFY(lines(id).contains("arg:1280"));
        QCOMPARE(text(), QByteArray("version:1\nfullscreen:false\nfov:0.0\n"));
        m_core->setDefaultWindow({ { "mode", "auto" } });
    }

    void pictures()
    {
        InstanceStore *s = m_core->instances();
        QImage img(900, 600, QImage::Format_ARGB32);
        img.fill(Qt::red);
        QByteArray png;
        QBuffer b(&png);
        img.save(&b, "PNG");
        m_net.files["/cdn.modrinth.com/icon.png"] = png;
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(A{ O{ { "id", "PROJ" }, { "icon_url", "https://cdn.modrinth.com/icon.png" } } }).toJson();
        QVERIFY(s->get("pack-title").value("picture").toString().isEmpty());
        m_core->packs()->fetchPictures(); // one installed before pictures were kept
        QTRY_VERIFY(!s->get("pack-title").value("picture").toString().isEmpty());
        QCOMPARE(QImage(s->get("pack-title").value("picture").toString()).size(), QSize(512, 341));
        const QString old = s->get("pack-title").value("picture").toString();
        QVERIFY(!s->setPicture("pack-title", "not a picture"));
        QVERIFY(QFileInfo::exists(old));
        // Back to a glyph, and it stays that way
        s->update("pack-title", { { "picture", "" }, { "iconIndex", 3 } });
        QVERIFY(!QFileInfo::exists(old));
        InstanceStore again;
        QVERIFY(again.find("pack-title")->pictureSet && again.find("pack-title")->picture.isEmpty());
    }

    void worlds()
    {
        const QString id = m_core->instances()->create("Worlds", "26.3", "release", 0, "blue"), game = m_core->instances()->find(id)->gameDir();
        const QString dir = game + QString::fromUtf8("/saves/Äänekoski"), backups = Util::path("instances/" + id + QString::fromUtf8("/backups/Äänekoski"));
        Util::writeFile(dir + "/level.dat", level("My World", true));
        Util::writeFile(dir + "/dimensions/minecraft/overworld/region/r.0.0.mca", QByteArray(300000, 'r'));
        Util::writeFile(dir + "/session.lock", "x");
        Util::writeFile(game + "/saves/Old/level.dat", level("Old one", false));
        Util::writeFile(game + "/saves/Broken/level.dat", "nonsense");
        Util::writeFile(game + "/saves/notaworld/x.txt", "x");
        QCOMPARE(Worlds::read(dir).mode, QString("Survival, hard"));
        QCOMPARE(Worlds::read(dir).version, QString("26.3"));
        QCOMPARE(Worlds::read(game + "/saves/Old").mode, QString("Survival, easy"));
        QCOMPARE(Worlds::read(game + "/saves/Broken").name, QString("Broken"));
        bool ok = true;
        for (const QByteArray &bad : { QByteArray(), QByteArray("\x0a"), QByteArray("\x0a\x00\x00\x09\x00\x00\x01\x7f\xff\xff\xff", 11), QByteArray(5000, '\x0a') }) { Worlds::readNbt(bad, &ok); QVERIFY(!ok); }

        Worlds *w = m_core->worlds();
        w->setInstance(id);
        QTRY_COMPARE(w->count(), 3);
        QVERIFY(w->canOpen());
        QSignalSpy msg(m_core, &Core::message);
        const QString folder = QString::fromUtf8("Äänekoski");
        w->backup(folder);
        QCOMPARE(m_core->instances()->get(id).value("state_").toString(), QString("preparing"));
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("My World is backed up."));
        QCOMPARE(w->backups(folder).size(), 1);
        QCOMPARE(tree(backups).size(), 1);

        // Changed, then put back as it was. What it was meanwhile is in the Trash.
        Util::writeFile(dir + "/dimensions/minecraft/overworld/region/r.0.0.mca", "ruined");
        Util::writeFile(dir + "/new.txt", "x");
        msg.clear();
        w->restore(folder, w->backups(folder).first().toMap().value("file").toString());
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(!msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        QCOMPARE(tree(dir), QStringList({ "dimensions/minecraft/overworld/region/r.0.0.mca", "level.dat" }));
        QCOMPARE(QFileInfo(dir + "/dimensions/minecraft/overworld/region/r.0.0.mca").size(), 300000);
        QVERIFY(QFileInfo::exists(m_dir.path() + "/.qttest/share/Trash/files/" + folder + "/new.txt"));

        // A damaged backup leaves the world alone
        Util::writeFile(backups + "/2020-01-01_00-00-00.zip", "not a zip");
        msg.clear();
        w->restore(folder, "2020-01-01_00-00-00.zip");
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY(msg.first().at(1).toBool());
        QVERIFY(QFileInfo::exists(dir + "/level.dat"));
        QCOMPARE(QDir(game + "/saves").entryList({ ".louhos*" }, QDir::AllEntries | QDir::Hidden).size(), 0);

        // Automatic ones after playing: the played world only, and just the newest two are kept
        m_core->instances()->update(id, { { "backupKeep", 2 } });
        for (int n = 1; n < 5; ++n) Util::writeFile(backups + QStringLiteral("/2021-01-0%1_00-00-00_auto.zip").arg(n), "x");
        QFile lv(dir + "/level.dat");
        QVERIFY(lv.open(QIODevice::ReadWrite));
        lv.setFileTime(QDateTime::currentDateTime().addSecs(3600), QFileDevice::FileModificationTime); // as if the game saved it
        lv.close();
        m_core->play(id, folder);
        QTRY_VERIFY(QDir(backups).entryList({ "2021*_auto.zip" }).size() == 1);
        QTRY_COMPARE(m_core->running(), 0);
        waitFor(id, "idle");
        const QStringList left = QDir(backups).entryList({ "*_auto.zip" });
        QCOMPARE(left.size(), 2);
        QCOMPARE(left.first(), QString("2021-01-04_00-00-00_auto.zip"));
        QVERIFY(!QFileInfo::exists(Util::path("instances/" + id + "/backups/Old")));

        // Changing version with a backup first
        m_core->change(id, { { "version", "1.5.2" } }, true);
        QCOMPARE(m_core->instances()->get(id).value("version").toString(), QString("26.3")); // not before that's done
        QTRY_COMPARE(m_core->instances()->get(id).value("version").toString(), QString("1.5.2"));
        QCOMPARE(w->backups(folder).first().toMap().value("kind").toString(), QString("Before changing to 1.5.2"));
        QVERIFY(!w->canOpen());

        // Adding: a zip with the world in a folder, and one with it at the top
        const QString z1 = m_dir.path() + "/dl.zip", z2 = m_dir.path() + "/Top.zip";
        Util::writeFile(z1, zip({ { "readme.txt", "x" }, { "Castle/level.dat", level("Castle", true) }, { "Castle/data/x.dat", "x" } }));
        Util::writeFile(z2, zip({ { "level.dat", level("Top", true) }, { "sub/level.dat", "no" } }));
        msg.clear();
        w->add({ QUrl::fromLocalFile(z1), QUrl::fromLocalFile(z2) });
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(!msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        QCOMPARE(tree(game + "/saves/Castle"), QStringList({ "data/x.dat", "level.dat" }));
        QCOMPARE(tree(game + "/saves/Top"), QStringList({ "level.dat", "sub/level.dat" }));

        w->trash("Old");
        QVERIFY(!QFileInfo::exists(game + "/saves/Old"));
        // Backups outlive their world
        w->trash(folder);
        auto gone = [w, folder] { for (int n = 0; n < w->rowCount(); ++n) if (w->data(w->index(n), Qt::UserRole).toString() == folder) return w->data(w->index(n), Qt::UserRole + 8).toBool(); return false; };
        QTRY_VERIFY(gone());
    }

    void quickPlay()
    {
        const O v{ { "id", "x" }, { "mainClass", "M" }, { "arguments", O{ { "jvm", A{} }, { "game", A{ O{ { "rules", A{ O{ { "action", "allow" }, { "features", O{ { "is_quick_play_singleplayer", true } } } } } },
                   { "value", A{ "--quickPlaySingleplayer", "${quickPlaySingleplayer}" } } } } } } } };
        McVersion::Launch l;
        QVERIFY(!McVersion::arguments(v, l).contains("--quickPlaySingleplayer"));
        l.world = "My ${auth_uuid} world";
        QCOMPARE(McVersion::arguments(v, l).last(), QString("My ${auth_uuid} world"));
        // A server: the new way where the version knows it, the old way otherwise
        l.world.clear();
        l.server = "play.example.net:25570";
        QStringList a = McVersion::arguments(v, l);
        QVERIFY(!a.contains("--quickPlaySingleplayer"));
        QCOMPARE(a.mid(a.size() - 4), QStringList({ "--server", "play.example.net", "--port", "25570" }));
        l.server = "[::1]";
        a = McVersion::arguments(v, l);
        QCOMPARE(a.mid(a.size() - 4), QStringList({ "--server", "::1", "--port", "25565" }));
        const O n{ { "id", "x" }, { "mainClass", "M" }, { "arguments", O{ { "jvm", A{} }, { "game", A{ O{ { "rules", A{ O{ { "action", "allow" }, { "features", O{ { "is_quick_play_multiplayer", true } } } } } },
                   { "value", A{ "--quickPlayMultiplayer", "${quickPlayMultiplayer}" } } } } } } } };
        a = McVersion::arguments(n, l);
        QCOMPARE(a.mid(a.size() - 2), QStringList({ "--quickPlayMultiplayer", "[::1]" }));
        QVERIFY(!a.contains("--server"));
    }

    void crashes_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("action");
        QTest::newRow("fabric missing") << "\t - Mod 'Mod Menu' (modmenu) 11.0 requires any version of fabric-api, which is missing!" << "fabric-api is missing" << "search:fabric-api";
        QTest::newRow("fabric missing, new wording") << " - Mod 'Iris' (iris) 1.8 requires version 0.6 or later of mod 'Sodium' (sodium), which is missing!" << "Sodium is missing" << "search:Sodium";
        QTest::newRow("fabric wrong") << "\t - Mod 'Iris' (iris) 1.8 requires version 0.6.x of 'Sodium' (sodium), but only the wrong version is present: 0.5.8!" << "Sodium is the wrong version" << "";
        QTest::newRow("fabric game") << "\t - Mod 'Lithium' (lithium) 0.1 requires version 26.2 of 'Minecraft' (minecraft), but only the wrong version is present: 26.3!" << "Lithium doesn't fit this instance" << "disable:lithium";
        QTest::newRow("forge missing") << "\tMod ID: 'geckolib', Requested by: 'mobs', Expected range: '[4.4,)', Actual version: '[MISSING]'" << "geckolib is missing" << "search:geckolib";
        QTest::newRow("memory") << "java.lang.OutOfMemoryError: Java heap space" << "It ran out of memory" << "memory";
        QTest::newRow("java") << "java.lang.UnsupportedClassVersionError: a/B has been compiled by a more recent version of the Java Runtime (class file version 69.0)" << "It needs a newer Java" << "java";
        QTest::newRow("xrandr") << "\tat org.lwjgl.opengl.LinuxDisplay.getAvailableDisplayModes(LinuxDisplay.java:951)" << "xrandr isn't installed" << "";
        QTest::newRow("library") << "/x/java: error while loading shared libraries: libXtst.so.6: cannot open shared object file: No such file" << "libXtst.so.6 isn't installed" << "";
        QTest::newRow("entrypoint") << "java.lang.RuntimeException: Could not execute entrypoint stage 'client' due to errors, provided by 'badmod' at" << "badmod may be the cause" << "disable:badmod";
        QTest::newRow("unknown") << "Description: Ticking entity\n\njava.lang.X\nCaused by: java.lang.NullPointerException: oh" << "Louhos doesn't know this one" << "";
    }
    void crashes()
    {
        QFETCH(QString, log);
        QFETCH(QString, title);
        QFETCH(QString, action);
        const auto f = Crash::explain("[12:00:00] [main/INFO]: hello\n" + log + "\nmore\n");
        QCOMPARE(f.size(), 1);
        QCOMPARE(f.first().title, title);
        QCOMPARE(f.first().action, action);
        QVERIFY(!f.first().text.contains("%"));
    }

    void otherLaunchers()
    {
        Instance i;
        const QList<std::array<QString, 4>> ids{ { "fabric-loader-0.15.0-1.20.1", "fabric", "0.15.0", "1.20.1" }, { "quilt-loader-0.20.0-beta.9-1.20.1", "quilt", "0.20.0-beta.9", "1.20.1" },
            { "neoforge-26.3.0.101", "neoforge", "26.3.0.101", "26.3" }, { "1.20.1-forge-47.2.0", "forge", "47.2.0", "1.20.1" },
            { "1.7.10-Forge10.13.4.1614-1.7.10", "forge", "10.13.4.1614-1.7.10", "1.7.10" }, { "26.1-snapshot-1", "", "", "26.1-snapshot-1" } };
        for (const auto &x : ids) {
            i = {};
            Packs::readVersionId(x[0], i);
            QCOMPARE(i.loader + '|' + i.loaderVersion + '|' + i.version, x[1] + '|' + x[2] + '|' + x[3]);
        }

        // Prism, with a world that's really a link to somewhere else
        const QString home = m_dir.path(), prism = home + "/.qttest/share/PrismLauncher", one = home + "/elsewhere/One";
        Util::writeFile(prism + "/prismlauncher.cfg", "[General]\nInstanceDir=" + (home + "/elsewhere").toUtf8() + "\n");
        Util::writeFile(one + "/instance.cfg", "[General]\nname=My \\\\ Modded\nOverrideMemory=true\nMaxMemAlloc=6144\nJvmArgs=-Dignored\nOverrideJavaArgs=false\ntotalTimePlayed=7200\niconKey=my_pack\nManagedPack=true\nManagedPackType=modrinth\nManagedPackID=P1\nManagedPackVersionID=PV\nlastLaunchTime=1700000000000\n");
        Util::writeFile(one + "/mmc-pack.json", StandIn::json({ { "components", A{ O{ { "uid", "org.lwjgl3" }, { "version", "3" } }, O{ { "uid", "net.minecraft" }, { "version", "26.3" } }, O{ { "uid", "net.fabricmc.fabric-loader" }, { "version", "0.20.1" } } } } }));
        Util::writeFile(one + "/minecraft/mods/a.jar", "jar");
        Util::writeFile(one + "/minecraft/logs/latest.log", "log");
        Util::writeFile(home + "/worlds/Big/level.dat", "world");
        QDir().mkpath(one + "/minecraft/saves");
        QFile::link(home + "/worlds/Big", one + "/minecraft/saves/Big");
        QFile::link(one + "/minecraft", one + "/minecraft/saves/loop");
        // The official launcher
        const QString mc = home + "/.minecraft";
        Util::writeFile(mc + "/launcher_profiles.json", StandIn::json({ { "profiles", O{
            { "a", O{ { "name", "" }, { "type", "latest-release" }, { "lastVersionId", "latest-release" }, { "lastUsed", "2026-01-01T00:00:00.000Z" }, { "javaArgs", "-Xmx4G -Dy=1" } } },
            { "b", O{ { "name", "" }, { "type", "latest-snapshot" }, { "lastVersionId", "latest-snapshot" }, { "lastUsed", "1970-01-01T00:00:00.000Z" } } } } } }));
        Util::writeFile(mc + "/saves/W/level.dat", "w");
        Util::writeFile(mc + "/versions/x/x.jar", "big");
        Util::writeFile(mc + "/launcher_accounts.json", "secret");
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(Qt::red);
        QDir().mkpath(prism + "/icons");
        QVERIFY(red.save(prism + "/icons/my_pack.png"));
        const QStringList before = tree(one) + tree(mc);

        Packs *p = m_core->packs();
        p->scan();
        const QVariantList found = p->found();
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.at(0).toMap().value("name").toString(), QString("My \\ Modded"));
        QCOMPARE(found.at(0).toMap().value("line").toString(), QString("Minecraft 26.3, Fabric 0.20.1"));
        QCOMPARE(found.at(1).toMap().value("name").toString(), QString("Latest release"));
        QCOMPARE(found.at(1).toMap().value("line").toString(), QString("Minecraft 26.3"));

        QSignalSpy msg(m_core, &Core::message), made(p, &Packs::created);
        p->import(0);
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(!msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        const QString id = made.first().first().toString(), dir = Util::path("instances/" + id);
        const QVariantMap now = m_core->instances()->get(id);
        QCOMPARE(now.value("pack").toString() + now.value("packVersion").toString(), QString("P1PV"));
        QVERIFY(now.value("picture").toString().startsWith(dir + "/icon-"));
        QFile::remove(now.value("picture").toString());
        QCOMPARE(tree(dir), QStringList({ "instance.json", "minecraft/mods/a.jar", "minecraft/saves/Big/level.dat" }));
        QVERIFY(!QFileInfo(dir + "/minecraft/saves/Big").isSymLink()); // its own copy of the world
        const QVariantMap got = m_core->instances()->get(id);
        QCOMPARE(got.value("memoryMb").toInt(), 6144);
        QCOMPARE(got.value("playSeconds").toInt(), 7200);
        QCOMPARE(got.value("javaArgs").toString(), QString());
        QVERIFY(p->found().at(0).toMap().value("imported").toBool());
        QCOMPARE(p->found().at(0).toMap().value("instance").toString(), id);

        msg.clear();
        made.clear();
        p->import(1);
        QTRY_COMPARE(msg.size(), 1);
        const QString id2 = made.first().first().toString();
        QCOMPARE(tree(Util::path("instances/" + id2)), QStringList({ "instance.json", "minecraft/saves/W/level.dat" }));
        QCOMPARE(m_core->instances()->get(id2).value("memoryMb").toInt(), 4096);
        QCOMPARE(m_core->instances()->get(id2).value("javaArgs").toString(), QString("-Dy=1"));
        QCOMPARE(tree(one) + tree(mc), before); // originals as they were
    }

    void readingJars()
    {
        const QString f = m_dir.path() + "/x.jar";
        Util::writeFile(f, zip({ { "META-INF/neoforge.mods.toml", "modLoader=\"javafml\"\n[[mods]]\nmodId = \"jei\"\nversion=\"${file.jarVersion}\"\ndisplayName='Just Enough'\n[[dependencies.jei]]\nmodId=\"neoforge\"\n" },
                                 { "META-INF/MANIFEST.MF", "Implementation-Version: 9.1\r\n" } }));
        Content::Item i = Content::read(f, "mod");
        QCOMPARE(i.modId + i.name + i.version, QString("jeiJust Enough9.1"));
        Util::writeFile(f, zip({ { "fabric.mod.json", "{\"id\":\"a\",\"name\":\"A\",\"version\":\"2\",\"description\":\"two\nlines\"}" } }));
        i = Content::read(f, "mod");
        QCOMPARE(i.modId + i.name + i.version, QString("aA2"));
        Util::writeFile(f, "not a jar");
        QCOMPARE(Content::read(f, "mod").name, QString("x"));
    }

    void repairFixesDamage()
    {
        const QString jar = Util::path("versions/26.3/26.3.jar");
        QVERIFY(Util::writeFile(jar, "client 26.X")); // same size, wrong contents
        QSignalSpy msg(m_core, &Core::message);
        m_core->repair("survival-world");
        waitFor("survival-world", "idle");
        QFile f(jar);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("client 26.3"));
        QCOMPARE(msg.size(), 1);
        QCOMPARE(msg.first().at(1).toBool(), false);
    }

    void failedDownloadSaysSo()
    {
        QFile::remove(Util::path("libraries/a/a.jar"));
        const QByteArray keep = m_net.files.take("/libraries.minecraft.net/a/a.jar");
        QSignalSpy msg(m_core, &Core::message);
        playToEnd("survival-world");
        QCOMPARE(msg.size(), 1);
        QVERIFY(msg.first().first().toString().contains("a.jar"));
        QVERIFY(!QFileInfo::exists(Util::path("libraries/a/a.jar")));
        m_net.files["/libraries.minecraft.net/a/a.jar"] = keep;
    }

    void cancelWhilePreparing()
    {
        m_core->play("survival-world");
        m_core->stop("survival-world");
        QTest::qWait(300);
        QCOMPARE(m_core->running(), 0);
        QCOMPARE(m_core->instances()->get("survival-world").value("state_").toString(), QString("idle"));
        playToEnd("survival-world"); // and it still works afterwards
        QVERIFY(QFileInfo::exists(Util::path("libraries/a/a.jar")));
    }

    void crashAndStop()
    {
        const QString id = "survival-world", dir = m_core->instances()->find(id)->gameDir();
        QVERIFY(Util::writeFile(dir + "/crash", "x"));
        QSignalSpy msg(m_core, &Core::message);
        playToEnd(id);
        QCOMPARE(msg.size(), 1);
        QCOMPARE(msg.first().at(2).toString(), id);
        QFile::remove(dir + "/crash");

        QVERIFY(Util::writeFile(dir + "/slow", "x"));
        msg.clear();
        m_core->play(id);
        waitFor(id, "running");
        QCOMPARE(m_core->running(), 1);
        QVERIFY(!m_core->instances()->trash(id)); // not while it's open
        QTest::qWait(1200);
        m_core->stop(id);
        waitFor(id, "idle");
        QVERIFY(msg.isEmpty());
        QVERIFY(m_core->instances()->get(id).value("playSeconds").toInt() >= 1);
        QFile::remove(dir + "/slow");
    }

    void signIn()
    {
        signInServices();
        Accounts *a = m_core->accounts();
        a->signIn(false);
        const QUrlQuery q{ QUrl(a->signInUrl()) };
        QCOMPARE(q.queryItemValue("client_id"), QString("70fbfa01-6e08-4e09-bda1-87feab3d8a0e"));
        QVERIFY(browser("code=evil&state=wrong").contains("404"));
        QVERIFY(a->signingIn());
        QVERIFY(browser("code=good&state=" + stateOf()).contains("Signed in"));
        QTRY_VERIFY(!a->signingIn());
        QCOMPARE(a->error(), QString());
        QCOMPARE(a->currentName(), QString("Kaivaja"));
        const QUrlQuery form = m_tokenForms.last();
        QCOMPARE(form.queryItemValue("code"), QString("good"));
        // PKCE: what was sent first is the hash of what's sent now
        QCOMPARE(q.queryItemValue("code_challenge").toLatin1(),
                 QCryptographicHash::hash(form.queryItemValue("code_verifier").toLatin1(), QCryptographicHash::Sha256)
                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));

        playToEnd("survival-world");
        const QStringList l = lines("survival-world");
        QVERIFY(l.contains("arg:Kaivaja"));
        QVERIFY(!l.contains("arg:--demo"));
        QVERIFY(l.contains("arg:<your sign-in>"));
        QVERIFY(l.filter("minecraft-token-secret").isEmpty());
        const QFile::Permissions p = QFileInfo(Util::path("accounts/abc123.secret")).permissions();
        QVERIFY(!(p & (QFile::ReadGroup | QFile::ReadOther)));
    }

    void refreshAndOffline()
    {
        // About to expire: renewed with the refresh token.
        m_expires = 60;
        m_core->accounts()->signIn(false);
        browser("code=again&state=" + stateOf());
        QTRY_VERIFY(!m_core->accounts()->signingIn());
        QCOMPARE(m_core->accounts()->count(), 1);
        playToEnd("survival-world");
        QCOMPARE(m_tokenForms.last().queryItemValue("grant_type"), QString("refresh_token"));
        QCOMPARE(m_tokenForms.last().queryItemValue("refresh_token"), QString("refresh-2"));

        // Sign-in servers down: still playable, as the same player.
        m_net.handlers["/login.microsoftonline.com/consumers/oauth2/v2.0/token"] = [](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 503, {} }; };
        playToEnd("survival-world");
        QVERIFY(lines("survival-world").contains("arg:Kaivaja"));
        QVERIFY(!lines("survival-world").contains("arg:--demo"));

        // Access taken away: says so instead of starting.
        m_net.handlers["/login.microsoftonline.com/consumers/oauth2/v2.0/token"] = [](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 400, "{\"error\":\"invalid_grant\"}" }; };
        QSignalSpy msg(m_core, &Core::message);
        playToEnd("survival-world");
        QCOMPARE(msg.size(), 1);
        QVERIFY(msg.first().first().toString().contains("Sign in again"));
    }

    void signInProblems_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<qint64>("xerr");
        QTest::addColumn<QString>("says");
        QTest::newRow("app not approved") << 403 << qint64(0) << "70fbfa01-6e08-4e09-bda1-87feab3d8a0e";
        QTest::newRow("another reason") << 401 << qint64(0) << "(401): Something else";
        QTest::newRow("no xbox profile") << 200 << qint64(2148916233) << "no Xbox profile";
        QTest::newRow("child") << 200 << qint64(2148916238) << "family";
    }
    void signInProblems()
    {
        QFETCH(int, status);
        QFETCH(qint64, xerr);
        QFETCH(QString, says);
        signInServices(status, xerr);
        m_core->accounts()->signIn(false);
        browser("code=x&state=" + stateOf());
        QTRY_VERIFY(!m_core->accounts()->signingIn());
        QVERIFY2(m_core->accounts()->error().contains(says), qPrintable(m_core->accounts()->error()));
    }

    void faces()
    {
        QImage skin(64, 64, QImage::Format_ARGB32);
        skin.fill(Qt::transparent);
        QPainter p(&skin);
        p.fillRect(8, 8, 8, 8, Qt::red);    // face
        p.fillRect(40, 8, 8, 4, Qt::blue);  // hair, over its upper half
        p.fillRect(16, 8, 8, 8, Qt::green); // side of the head
        p.end();
        const QImage f = Accounts::face(skin);
        QCOMPARE(f.size(), QSize(128, 128));
        QCOMPARE(f.pixelColor(127, 10), QColor(Qt::blue));
        QCOMPARE(f.pixelColor(127, 120), QColor(Qt::red));
        QVERIFY(Accounts::face(QImage()).isNull() && Accounts::face(QImage(10, 10, QImage::Format_RGB32)).isNull());

        QByteArray png;
        QBuffer b(&png);
        skin.save(&b, "PNG");
        m_net.files["/textures.minecraft.net/texture/abc"] = png;
        auto profile = [this](const QByteArray &url) {
            const QByteArray t = StandIn::json({ { "textures", O{ { "SKIN", O{ { "url", QString::fromLatin1(url) } } } } } });
            m_net.files["/sessionserver.mojang.com/session/minecraft/profile/abc123"] = StandIn::json({ { "properties", A{ O{ { "name", "textures" }, { "value", QString::fromLatin1(t.toBase64()) } } } } });
        };
        Accounts *a = m_core->accounts();
        QVERIFY(a->currentHead().isEmpty());
        profile("https://example.com/texture/abc"); // only from Mojang's own server
        a->fetchHeads();
        QTest::qWait(200);
        QVERIFY(a->currentHead().isEmpty());
        profile("http://textures.minecraft.net/texture/abc");
        a->fetchHeads();
        QTRY_VERIFY(!a->currentHead().isEmpty());
        QCOMPARE(QImage(a->currentHead()).size(), QSize(128, 128));
    }

    void skins()
    {
        auto png = [](const QImage &i) { QByteArray d; QBuffer b(&d); i.save(&b, "PNG"); return d; };
        auto skin = [](QColor c, int h = 64) { QImage i(64, h, QImage::Format_ARGB32); i.fill(Qt::transparent); QPainter p(&i); p.fillRect(0, 0, 32, 16, c); p.fillRect(0, 16, 56, 16, c); if (h == 64) p.fillRect(16, 48, 32, 16, c); return i; };
        QImage slim = skin(Qt::blue);
        for (int y = 16; y < 32; ++y) for (int x = 54; x < 56; ++x) slim.setPixel(x, y, 0);
        QVERIFY(SkinView::looksSlim(slim) && !SkinView::looksSlim(skin(Qt::red)));
        // The old format: the left leg is the right one, mirrored
        QImage old = skin(Qt::gray, 32);
        old.setPixelColor(4, 20, Qt::green); // front of the right leg, at its outer edge
        const QImage now = SkinView::modern(old);
        QCOMPARE(now.size(), QSize(64, 64));
        QCOMPARE(now.pixelColor(23, 52), QColor(Qt::green));
        QVERIFY(SkinView::modern(QImage(32, 32, QImage::Format_ARGB32)).isNull());
        // Front, back, and nothing without a skin
        QImage two = skin(Qt::red);
        { QPainter p(&two); p.fillRect(24, 8, 8, 8, Qt::blue); }
        const QSize size(190, 350);
        const QPoint head(95, 55);
        QCOMPARE(SkinView::draw(SkinView::modern(two), {}, false, 0, 0, size).pixelColor(head), QColor(Qt::red));
        const QColor back = SkinView::draw(SkinView::modern(two), {}, false, 180, 0, size).pixelColor(head);
        QVERIFY(back.blue() > 200 && back.red() < 10);
        QCOMPARE(SkinView::draw({}, {}, false, 0, 0, size).pixelColor(head).alpha(), 0);

        // The account: wears one, owns two capes
        const QByteArray first = png(skin(Qt::darkRed)), cape = png(QImage(64, 32, QImage::Format_ARGB32));
        m_net.files["/textures.minecraft.net/texture/first"] = first;
        m_net.files["/textures.minecraft.net/texture/cape"] = cape;
        O me{ { "id", "abc123" }, { "name", "Kaivaja" }, { "skins", A{ O{ { "state", "INACTIVE" }, { "url", "http://textures.minecraft.net/texture/none" } }, O{ { "state", "ACTIVE" }, { "variant", "CLASSIC" }, { "url", "http://textures.minecraft.net/texture/first" } } } },
              { "capes", A{ O{ { "id", "c1" }, { "state", "INACTIVE" }, { "alias", "Migrator" }, { "url", "http://textures.minecraft.net/texture/cape" } }, O{ { "id", "c2" }, { "state", "INACTIVE" }, { "alias", "Elsewhere" }, { "url", "https://example.com/cape" } } } } };
        QByteArray sent, how, capeSent;
        signInServices();
        m_expires = 86400;
        m_core->accounts()->signIn(false);
        browser("code=x&state=" + stateOf());
        QTRY_VERIFY(!m_core->accounts()->signingIn());
        m_net.handlers["/api.minecraftservices.com/minecraft/profile"] = [&](const QByteArray &h, const QByteArray &) { return h.contains("Bearer minecraft-token-secret") ? StandIn::Answer{ 200, StandIn::json(me) } : StandIn::Answer{ 401, {} }; };
        m_net.handlers["/api.minecraftservices.com/minecraft/profile/skins"] = [&](const QByteArray &h, const QByteArray &b) {
            how = h; sent = b;
            me["skins"] = A{ O{ { "state", "ACTIVE" }, { "variant", b.contains("slim") ? "SLIM" : "CLASSIC" }, { "url", "http://textures.minecraft.net/texture/second" } } };
            return StandIn::Answer{ 200, StandIn::json(me) };
        };
        m_net.handlers["/api.minecraftservices.com/minecraft/profile/capes/active"] = [&](const QByteArray &h, const QByteArray &b) {
            how = h; capeSent = b;
            return h.startsWith("PUT") ? StandIn::Answer{ 400, StandIn::json({ { "errorMessage", "profile does not own cape" } }) } : StandIn::Answer{ 200, StandIn::json(me) };
        };
        Skins *s = m_core->skins();
        QSignalSpy msg(m_core, &Core::message), added(s, &Skins::added);
        const QString file = m_dir.path() + "/My_new_skin.png", bad = m_dir.path() + "/photo.png";
        Util::writeFile(file, png(slim));
        Util::writeFile(bad, png(QImage(100, 100, QImage::Format_RGB32)));
        s->add({ QUrl::fromLocalFile(bad) });
        QCOMPARE(msg.size(), 1);
        s->add({ QUrl::fromLocalFile(file), QUrl::fromLocalFile(file) }); // twice: still one
        QCOMPARE(s->count(), 1);
        const QString mine = added.first().first().toString();
        QCOMPARE(s->data(s->index(0), Qt::UserRole + 1).toString(), QString("My new skin"));
        QVERIFY(s->data(s->index(0), Qt::UserRole + 2).toBool());
        // Wearing it right away: the one worn so far is fetched and kept first
        msg.clear();
        s->wear(mine);
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY2(msg.first().first().toString().contains("My new skin") && !msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        QCOMPARE(s->count(), 2);
        QCOMPARE(QImage(s->data(s->index(0), Qt::UserRole).toString()).pixelColor(1, 1), QColor(Qt::darkRed));
        QVERIFY(how.startsWith("POST") && how.toLower().contains("content-type: multipart/form-data; boundary=") && how.contains("Bearer minecraft-token-secret"));
        QVERIFY(sent.contains("name=\"variant\"\r\n\r\nslim") && sent.contains("name=\"file\"; filename=") && sent.contains(png(slim)));
        QCOMPARE(s->worn(), mine);
        QVERIFY(s->wornSlim() && !s->busy());
        QCOMPARE(QImage(m_core->accounts()->currentHead()).pixelColor(5, 5), QColor(Qt::blue)); // the face too
        // Known by its address from now on, so it isn't fetched or doubled
        s->look(true);
        QTRY_VERIFY(!s->busy());
        QCOMPARE(s->count(), 2);
        QCOMPARE(s->worn(), mine);
        QCOMPARE(m_net.hits.value("/textures.minecraft.net/texture/second"), 0);
        // Capes: only from Mojang's own server
        QCOMPARE(s->capes().size(), 2);
        QTRY_VERIFY(!s->capes().at(0).toMap().value("file").toString().isEmpty());
        QVERIFY(s->capes().at(1).toMap().value("file").toString().isEmpty() && s->cape().isEmpty());
        msg.clear();
        s->wearCape("c1");
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY(msg.first().first().toString().contains("does not own cape") && s->error().contains("does not own cape"));
        QCOMPARE(capeSent, QByteArray("{\"capeId\":\"c1\"}"));
        s->wearCape("");
        QTRY_VERIFY(how.startsWith("DELETE") && !s->busy());
        QVERIFY(s->error().isEmpty());
        // Capes from other places: nobody is asked until that's switched on
        m_net.files["/s.optifine.net/capes/Kaivaja.png"] = png(QImage(46, 22, QImage::Format_ARGB32));
        QVERIFY(!s->elsewhere() && s->others().isEmpty());
        s->lookElsewhere();
        QCOMPARE(m_net.hits.value("/s.optifine.net/capes/Kaivaja.png"), 0);
        QImage moving(128, 192, QImage::Format_ARGB32);
        moving.fill(Qt::red);
        { QPainter p(&moving); p.fillRect(0, 0, 128, 64, Qt::green); }
        QByteArray asked;
        QImage logo(64, 32, QImage::Format_ARGB32);
        logo.fill(0xff305f90);
        logo.setPixel(0, 0, 0xff305f81);
        const auto state = [s](int i) { return s->others().at(i).toMap().value("state").toString(); };
        const auto settled = [s] { for (const QVariant &v : s->others()) if (v.toMap().value("state") == "looking") return false; return s->others().size() == 4; };
        m_net.handlers["/api.minecraftcapes.net/profile/abc123"] = [&](const QByteArray &h, const QByteArray &) { asked = h; return StandIn::Answer{ 200, StandIn::json({ { "animatedCape", true }, { "cape_url", "https://api.minecraftcapes.net/moving" } }) }; };
        m_net.files["/api.minecraftcapes.net/moving"] = png(moving);
        m_net.files["/dl.labymod.net/capes/abc123"] = png(logo);
        m_net.handlers["/api.cosmetica.cc/users/abc123/cape"] = [](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 503, "busy" }; };
        s->setElsewhere(true);
        QTRY_VERIFY(settled());
        QCOMPARE(QStringList({ state(0), state(1), state(2), state(3) }), QStringList({ "has", "has", "none", "failed" }));
        QVERIFY(!asked.isEmpty() && !asked.toLower().contains("authorization") && !asked.contains("secret"));
        QCOMPARE(QImage(s->others().at(0).toMap().value("file").toString()).size(), QSize(64, 32));
        const QImage frame(s->others().at(1).toMap().value("file").toString());
        QCOMPARE(frame.size(), QSize(128, 64));
        QCOMPARE(frame.pixelColor(127, 63), QColor(Qt::green)); // only the first of the pictures
        QVERIFY(Util::readJson(Util::path("skins/skins.json")).value("elsewhere").toBool());
        QCOMPARE(m_net.hits.value("/s.optifine.net/capes/Kaivaja.png"), 1);
        s->lookElsewhere(); // known already
        QCOMPARE(m_net.hits.value("/s.optifine.net/capes/Kaivaja.png"), 1);
        // A real cape at LabyMod, none at MinecraftCapes, an address that isn't safe, and no cape at all
        m_net.files["/dl.labymod.net/capes/abc123"] = cape;
        m_net.files.remove("/s.optifine.net/capes/Kaivaja.png");
        m_net.handlers["/api.minecraftcapes.net/profile/abc123"] = [](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 200, "{\"cape_url\":null}" }; };
        m_net.handlers["/api.cosmetica.cc/users/abc123/cape"] = [](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 200, "{\"cloak\":{\"texture\":\"file:///etc/passwd\",\"frames\":1}}" }; };
        s->lookElsewhere(true);
        QTRY_VERIFY(settled());
        QCOMPARE(QStringList({ state(0), state(1), state(2), state(3) }), QStringList({ "none", "none", "has", "failed" }));
        QVERIFY(Skins::capeSheet(png(QImage(92, 44, QImage::Format_ARGB32))).size() == QSize(128, 64) && Skins::capeSheet("no picture").isNull() && Skins::capeSheet(png(QImage(8, 8, QImage::Format_ARGB32))).isNull());
        s->setElsewhere(false);
        QVERIFY(s->others().isEmpty() && !QFileInfo::exists(Util::path("skins/elsewhere")));
        m_net.handlers.remove("/api.minecraftcapes.net/profile/abc123");
        m_net.handlers.remove("/api.cosmetica.cc/users/abc123/cape");
        s->rename(mine, " Best ");
        QCOMPARE(Util::readJson(Util::path("skins/skins.json")).value("skins").toArray().at(1).toObject().value("name").toString(), QString("Best"));
        s->remove(mine);
        QCOMPARE(s->count(), 1);
        QVERIFY(!QFileInfo::exists(mine));
    }

    void servers()
    {
        const QString id = m_core->instances()->create("Servers", "26.3", "release", 0, "blue"), file = m_core->instances()->find(id)->gameDir() + "/servers.dat";
        using T = Servers::Tag;
        auto str = [](const char *n, const QByteArray &v) { return T{ 8, n, QByteArray(1, char(v.size() >> 8)) + char(v.size()) + v }; };
        // As Minecraft writes it, with things in it that Louhos doesn't know
        const QList<QList<T>> before{ { str("ip", "play.example.net"), str("name", "One"), { 3, "acceptedCodeOfConduct", QByteArray("\1\2\3\4") }, { 10, "later", QByteArray("\1\0\1x\5\0", 6) } },
                                      { { 1, "hidden", QByteArray(1, 1) }, str("ip", "hidden.example.net"), str("name", "Direct") }, { str("ip", "127.0.0.1:1"), str("name", "\xc2\xa7" "aGreen \xed\xa0\xbd\xed\xb8\x80") } };
        const QList<T> root{ { 4, "other", QByteArray(8, 3) } };
        const QByteArray d = Servers::write(root, before);
        QList<T> r;
        QList<QList<T>> l;
        QVERIFY(Servers::parse(d, r, l));
        QCOMPARE(Servers::write(r, l), d);
        for (int cut : { 0, 1, 5, 30, int(d.size()) - 3 }) Servers::parse(d.left(cut), r, l); // no crash
        QVERIFY(!Servers::parse(d.left(40), r, l));

        Util::writeFile(file, d);
        Servers *s = m_core->servers();
        QSignalSpy msg(m_core, &Core::message);
        s->setInstance(id);
        auto at = [s](int row, int role) { return s->data(s->index(row), Qt::UserRole + role); };
        QCOMPARE(s->count(), 2); // the hidden one stays out of sight
        QCOMPARE(at(1, 0).toString(), QString::fromUtf8("Green \xf0\x9f\x98\x80"));
        s->save(1, QString::fromUtf8("Uusi \xc3\xa4 \xf0\x9f\x98\x80"), "127.0.0.1:1");
        s->save(-1, "", " [::1]:25570 ");
        s->save(-1, "No", "not an address");
        QCOMPARE(msg.size(), 1);
        QCOMPARE(s->count(), 3);
        QCOMPARE(at(2, 0).toString(), QString("[::1]:25570"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly) && Servers::parse(f.readAll(), r, l));
        QCOMPARE(l.size(), 4);
        QCOMPARE(r.at(0).value, QByteArray(8, 3));
        QCOMPARE(l.at(0).size(), 4);
        QCOMPARE(l.at(0).at(3).value, before.at(0).at(3).value);
        QCOMPARE(l.at(2).at(1).value.mid(2), QByteArray("Uusi \xc3\xa4 \xed\xa0\xbd\xed\xb8\x80"));
        s->save(0, "One", "other.example.net"); // what was agreed with the old one doesn't go for another
        f.seek(0);
        QFile g(file);
        QVERIFY(g.open(QIODevice::ReadOnly) && Servers::parse(g.readAll(), r, l));
        QCOMPARE(l.at(0).size(), 3);
        s->remove(0);
        QCOMPARE(s->count(), 2);
        // Damaged: left alone
        Util::writeFile(file, "\x0a nonsense");
        s->look();
        QVERIFY(s->damaged());
        s->save(-1, "x", "a.example.net");
        QCOMPARE(QFileInfo(file).size(), 10);
        s->setInstance({});

        QString host;
        int port;
        for (const char *a : { "a b", "x:", "x:0", "x:70000", "[::1", "::1", "a/b", "" }) QVERIFY2(!ServerPing::split(a, host, port), a);
        QVERIFY(ServerPing::split("play.example.net:25570", host, port) && host == "play.example.net" && port == 25570);
    }

    void pinging()
    {
        const auto a = ServerPing::read("{\"version\":{\"name\":\"§cPaper 26.3\"},\"players\":{\"max\":20,\"online\":3,\"sample\":[{\"name\":\"Alex\"},{\"name\":\"§aBuy now at x\"},{\"name\":\"Alex\"}]},\"description\":{\"text\":\"<b>\",\"color\":\"dark_blue\",\"extra\":[\"§lbig\",\"\\n\",{\"text\":\"x\",\"color\":\"#000000\"}]},\"favicon\":\"data:image/png;base64,iVBORw0=\"}");
        QVERIFY(a.on && a.online == 3 && a.max == 20);
        QCOMPARE(a.names, QStringList{ "Alex" });
        QCOMPARE(a.version, QString("Paper 26.3"));
        QVERIFY2(a.motd.contains("&lt;b&gt;") && a.motd.contains("<b>big</b>") && a.motd.contains("<br>") && !a.motd.contains("#000000"), qPrintable(a.motd));
        QVERIFY(ServerPing::read("{}").on && ServerPing::read("{}").online == -1 && !ServerPing::read("[]").on);

        // A new server, one that only knows the old question, and one that talks nonsense
        QTcpServer now, old, odd;
        QByteArray hello;
        QVERIFY(now.listen(QHostAddress::LocalHost) && old.listen(QHostAddress::LocalHost) && odd.listen(QHostAddress::LocalHost));
        connect(&now, &QTcpServer::newConnection, &now, [&] {
            QTcpSocket *s = now.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                const QByteArray d = s->readAll();
                if (d.endsWith(QByteArray(8, '\7'))) { s->write(d); return; }
                hello = d;
                const QByteArray json = "{\"players\":{\"online\":1,\"max\":2},\"description\":\"hi\"}", body = QByteArray(1, 0) + ServerPing::number(quint32(json.size())) + json, all = ServerPing::number(quint32(body.size())) + body;
                s->write(all.left(20)); // in two pieces
                QTimer::singleShot(30, s, [s, all] { s->write(all.mid(20)); });
            });
        });
        connect(&old, &QTcpServer::newConnection, &old, [&] {
            QTcpSocket *s = old.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [s] {
                if (!s->readAll().startsWith("\xfe\x01")) { s->disconnectFromHost(); return; }
                const QString t = QStringLiteral("§1") + QChar(0) + "61" + QChar(0) + "1.5.2" + QChar(0) + "Old one" + QChar(0) + "4" + QChar(0) + "30";
                QByteArray d("\xff");
                d += char(0); d += char(t.size());
                for (QChar c : t) { d += char(c.unicode() >> 8); d += char(c.unicode() & 0xff); }
                s->write(d);
            });
        });
        connect(&odd, &QTcpServer::newConnection, &odd, [&] { odd.nextPendingConnection()->write(QByteArray(64, '\xff')); });
        auto ping = [this](const QString &to) {
            ServerPing::Answer got;
            bool done = false;
            connect(new ServerPing(to, this), &ServerPing::done, this, [&](const ServerPing::Answer &x) { got = x; done = true; });
            if (!QTest::qWaitFor([&] { return done; }, 8000)) got.problem = "never";
            return got;
        };
        auto n = ping("127.0.0.1:" + QString::number(now.serverPort()));
        QVERIFY2(n.on, qPrintable(n.problem));
        QVERIFY(n.online == 1 && n.max == 2 && n.motd == "hi" && n.ms >= 0);
        QCOMPARE(hello.left(8), QByteArray("\x15\0\xff\xff\xff\xff\x0f\x09", 8) .replace(0, 1, hello.left(1)));
        QVERIFY(hello.contains("127.0.0.1") && hello.endsWith(QByteArray("\1\1\0", 3)));
        n = ping("127.0.0.1:" + QString::number(old.serverPort()));
        QVERIFY2(n.on, qPrintable(n.problem));
        QVERIFY(n.online == 4 && n.max == 30 && n.version == "1.5.2" && n.motd == "Old one");
        n = ping("127.0.0.1:" + QString::number(odd.serverPort()));
        QVERIFY(!n.on && !n.problem.isEmpty() && n.problem != "never");
        QVERIFY(!ping("no good").on);
    }

    void joining()
    {
        m_core->join("survival-world", "bad address");
        QCOMPARE(m_core->instances()->get("survival-world").value("state_").toString(), QString("idle"));
        m_core->join("survival-world", " play.example.net:25570 ");
        waitFor("survival-world", "idle");
        const QStringList l = lines("survival-world");
        QVERIFY2(l.contains("arg:play.example.net:25570") || (l.contains("arg:--server") && l.contains("arg:play.example.net") && l.contains("arg:25570")), qPrintable(l.join("\n")));
        playToEnd("survival-world"); // only that once
        QVERIFY(lines("survival-world").filter("play.example.net").isEmpty());
    }

    void signOut()
    {
        m_core->accounts()->signOut("abc123");
        QCOMPARE(m_core->accounts()->count(), 0);
        QTRY_VERIFY(!QFileInfo::exists(Util::path("accounts/abc123.secret")));
        QCOMPARE(QDir(Util::path("accounts")).entryList({ "*.png" }).size(), 0);
    }

    void fromOutside()
    {
        QSignalSpy open(m_core, &Core::openInstance), show(m_core, &Core::showWindow), msg(m_core, &Core::message);
        m_core->command({ "--launch", "survival-world" }, false);
        QCOMPARE(m_core->instances()->get("survival-world").value("state_").toString(), QString("preparing"));
        waitFor("survival-world", "idle");
        QVERIFY(msg.isEmpty() && show.isEmpty()); // no window needed
        m_core->command({ "--show", "survival-world" }, false);
        QCOMPARE(open.size(), 1);
        QCOMPARE(show.size(), 1);
        m_core->command({ "--launch", "nope" }, true);
        QCOMPARE(msg.size(), 1);
        m_core->command({}, false); // started a second time
        QCOMPARE(show.size(), 2);
    }

    // Last: from here on there's no network at all.
    void sharedSettings()
    {
        for (const char *v : { "1.12.2", "1.8", "b1.7.3", "a1.0.4", "17w06a" }) QVERIFY2(Shared::oldKeys(QString::fromLatin1(v)), v);
        for (const char *v : { "1.13", "1.20.1", "26.3", "18w01a", "25w14craftmine", "1.21-pre1" }) QVERIFY2(!Shared::oldKeys(QString::fromLatin1(v)), v);
        QCOMPARE(Shared::partOf("key_key.attack"), QString("controls"));
        QCOMPARE(Shared::partOf("soundCategory_master"), QString("video"));
        QVERIFY(Shared::partOf("resourcePacks").isEmpty() && Shared::partOf("version").isEmpty());

        InstanceStore *s = m_core->instances();
        const QString a = s->create("Share A", "26.3", "release", 0, "blue"), b = s->create("Share B", "26.3", "release", 0, "blue"), c = s->create("Share C", "26.3", "release", 0, "blue"),
                      o = s->create("Share Old", "1.5.2", "release", 0, "blue");
        auto put = [&](const QString &id, const char *f, const QByteArray &d) { QVERIFY(Util::writeFile(s->find(id)->gameDir() + u'/' + QLatin1String(f), d)); };
        auto text = [&](const QString &id, const char *f) { QFile x(s->find(id)->gameDir() + u'/' + QLatin1String(f)); return x.open(QIODevice::ReadOnly) ? x.readAll() : QByteArray(); };
        put(a, "options.txt", "version:4000\nkey_key.attack:key.mouse.left\nfov:0.5\nresourcePacks:[\"a\"]\n");
        put(a, "servers.dat", "servers of a");
        put(b, "options.txt", "version:3000\r\nkey_key.attack:key.keyboard.x\r\nfov:0.0\r\nonlyHere:1\r\nresourcePacks:[\"b\"]\r\n");
        // The first one to share says how it is
        m_core->share(a, "controls,servers,nonsense");
        QCOMPARE(s->find(a)->share, QString("controls,servers"));
        m_core->share(b, "controls,servers");
        m_core->share(c, "controls,video");
        m_core->share(o, "controls,servers");
        playToEnd(b);
        QCOMPARE(text(b, "options.txt"), QByteArray("version:3000\nkey_key.attack:key.mouse.left\nfov:0.0\nonlyHere:1\nresourcePacks:[\"b\"]\n"));
        QCOMPARE(text(b, "servers.dat"), QByteArray("servers of a"));
        QVERIFY(text(b, "options.txt.before-sharing").contains("key.keyboard.x"));
        // One without options gets the number that goes with them
        playToEnd(c);
        QCOMPARE(text(c, "options.txt"), QByteArray("version:4000\nkey_key.attack:key.mouse.left\n"));
        QVERIFY(text(c, "servers.dat").isEmpty());
        // Keys of old versions are numbers: never mixed
        playToEnd(o);
        QVERIFY(text(o, "options.txt").isEmpty());
        QCOMPARE(text(o, "servers.dat"), QByteArray("servers of a"));
        // Changed while playing
        put(b, "slow", "");
        m_core->play(b);
        waitFor(b, "running");
        QTest::qWait(300);
        put(b, "options.txt", "version:3000\nkey_key.attack:key.keyboard.k\nkey_key.mod.zoom:key.keyboard.z\nfov:0.9\n");
        put(b, "servers.dat", "more servers");
        QFile::remove(s->find(b)->gameDir() + "/slow");
        m_core->stop(b);
        waitFor(b, "idle");
        playToEnd(a);
        QCOMPARE(text(a, "options.txt"), QByteArray("version:4000\nkey_key.attack:key.keyboard.k\nfov:0.5\nresourcePacks:[\"a\"]\nkey_key.mod.zoom:key.keyboard.z\n"));
        QCOMPARE(text(a, "servers.dat"), QByteArray("more servers"));
        // No longer shared: left alone
        m_core->share(a, "");
        put(a, "options.txt", "fov:0.1\n");
        playToEnd(a);
        QCOMPARE(text(a, "options.txt"), QByteArray("fov:0.1\n"));
        playToEnd(b);
        QVERIFY(text(b, "options.txt").contains("key.keyboard.k"));
    }

    void modSets()
    {
        const QString id = m_core->instances()->create("Sets", "26.3", "release", 0, "red", "fabric", "0.20.1"), mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        for (const char *m : { "a", "b", "c" }) Util::writeFile(mods + m + QStringLiteral("-1.jar"), jar(QString::fromLatin1(m)));
        ModSets *s = m_core->modSets();
        s->setInstance(id);
        QVERIFY(s->names().isEmpty());
        s->create("Light", "Standard");
        QCOMPARE(s->names(), QStringList({ "Light", "Standard" }));
        QCOMPARE(s->current(), QString("Light"));
        QVERIFY(QFile::rename(mods + "b-1.jar", mods + "b-1.jar.disabled")); // switched in the list
        s->use("Standard");
        QCOMPARE(tree(mods), QStringList({ "a-1.jar", "b-1.jar", "c-1.jar" }));
        // An update has another file name, and one that's new here stays as it is
        QVERIFY(QFile::rename(mods + "b-1.jar", mods + "b-2.jar"));
        Util::writeFile(mods + "d-1.jar", jar("d"));
        s->setInstance({});
        s->setInstance(id); // from the file
        s->use("Light");
        QCOMPARE(tree(mods), QStringList({ "a-1.jar", "b-2.jar.disabled", "c-1.jar", "d-1.jar" }));
        s->rename("Light", "Quick");
        QCOMPARE(s->current(), QString("Quick"));
        s->remove("Quick"); // in use
        QCOMPARE(s->names().size(), 2);
        QSignalSpy msg(m_core, &Core::message);
        s->create(" quick ", "x");
        QCOMPARE(msg.size(), 1);
        s->remove("Standard");
        s->remove("Quick");
        QVERIFY(s->names().isEmpty() && s->current().isEmpty());
        s->create("Light", "Standard");
    }

    void playtime()
    {
        Stats *s = m_core->stats();
        const QString id = m_core->instances()->create("Counting", "26.3", "release", 0, "red", "fabric", "0.20.1");
        const Instance *i = m_core->instances()->find(id);
        const QString logs = i->gameDir() + "/logs/";
        Util::writeFile(logs + "2026-01-01-1.log.gz", gz("[23:30:00] [main/INFO]: Loading Minecraft 26.2 with Fabric Loader 0.19\n    at x\n[23:59:30] [Render thread/INFO]: Stopping!\n"));
        Util::writeFile(logs + "2026-01-01-2.log.gz", gz("[10:00:00] [main/INFO]: x\n[10:10:00] [x]: Stopping!\n"));
        Util::writeFile(logs + "2026-01-02-1.log.gz", gz("[01Jan2026 23:59:00.123] [main/INFO]: x\n[02Jan2026 00:01:00.456] [x]: y\n"));
        Util::writeFile(logs + "2026-01-03-1.log.gz", gz("nothing\n"));
        const auto l = Stats::fromLogs(logs, "26.3");
        QCOMPARE(l.keys(), QStringList({ "2026-01-01", "2026-01-02" }));
        QCOMPARE(l["2026-01-01"], (QMap<QString, qint64>{ { "26.2", 1770 }, { "26.3", 600 } }));
        QCOMPARE(l["2026-01-02"]["26.3"], qint64(120));

        // Over midnight, and a day the logs know too
        s->record(*i, QDateTime(QDate(2026, 1, 2), QTime(23, 0)), 2 * 3600);
        const QString key = [&] { const O all = Util::readJson(Util::path("playtime.json")); for (const QString &k : all.keys()) if (k.startsWith(id + "@")) return k; return QString(); }();
        const auto days = [&] { return Util::readJson(Util::path("playtime.json")).value(key).toObject().value("days").toObject(); };
        QCOMPARE(days().value("2026-01-02").toObject().value("26.3").toInt(), 3600);
        QCOMPARE(days().value("2026-01-03").toObject().value("26.3").toInt(), 3600);
        s->look();
        QTRY_VERIFY(!s->reading() && !s->counting());
        QCOMPARE(days().value("2026-01-01").toObject().value("26.2").toInt(), 1770);
        QCOMPARE(days().value("2026-01-02").toObject().value("26.3").toInt(), 3600); // what was counted wins
        s->look(); // the logs only once
        QVERIFY(!s->reading());
        QTRY_VERIFY(!s->counting());

        // An imported one gets the days from the logs of its original, up to where its own begin
        const QString copy = m_core->instances()->create("From Prism", "26.3", "release", 0, "red"), prism = m_dir.path() + "/elsewhere/orig/";
        Util::writeFile(m_dir.path() + "/.qttest/share/PrismLauncher/prismlauncher.cfg", "[General]\nInstanceDir=" + (m_dir.path() + "/elsewhere").toUtf8() + "\n");
        Util::writeFile(prism + "instance.cfg", "InstanceType=OneSix\nname=From Prism\n");
        Util::writeFile(prism + "mmc-pack.json", "{\"components\":[{\"uid\":\"net.minecraft\",\"version\":\"26.3\"}]}");
        for (const char *d : { "2025-11-01", "2025-11-09" }) Util::writeFile(prism + "minecraft/logs/" + d + "-1.log.gz", gz("[10:00:00] [main/INFO]: x\n[11:00:00] [x]: y\n"));
        m_core->instances()->addPlaytime(copy, 9000);
        s->record(*m_core->instances()->find(copy), QDateTime(QDate(2025, 11, 5), QTime(12, 0)), 60);
        const auto copied = [&] { const O all = Util::readJson(Util::path("playtime.json")); for (const QString &k : all.keys()) if (k.startsWith(copy + "@")) return all.value(k).toObject().value("days").toObject(); return O(); };
        s->look();
        QTRY_VERIFY(!s->reading() && !s->counting());
        QCOMPARE(copied().keys(), QStringList({ "2025-11-01", "2025-11-05" }));
        QCOMPARE(copied().value("2025-11-01").toObject().value("26.3").toInt(), 3600);
        s->look();
        QVERIFY(!s->reading());
        QTRY_VERIFY(!s->counting());
        QDir(prism).removeRecursively();
        i = m_core->instances()->find(id); // the list has grown

        const auto day = [](qint64 n, const char *v = "26.3") { return O{ { QString::fromLatin1(v), n } }; };
        const O data{ { key, O{ { "id", id }, { "name", "old name" }, { "days", O{ { "2026-03-01", day(100) }, { "2026-03-02", day(200, "1.12.2") }, { "2026-03-04", day(50) }, { "2025-01-01", day(7) } } } } },
                      { "gone@1", O{ { "id", "gone" }, { "name", "Gone" }, { "days", O{ { "2026-03-03", day(1000) } } } } } };
        m_core->instances()->addPlaytime(id, 407);
        const QDate today(2026, 3, 4);
        QVariantMap w = s->sum(data, "week", today);
        QCOMPARE(w["total"].toInt(), 1350);
        QCOMPARE(w["days"].toInt(), 4);
        QCOMPARE(w["streak"].toInt(), 4);
        QCOMPARE(w["longest"].toInt(), 1000);
        QCOMPARE(w["bars"].toList().size(), 7);
        QCOMPARE(w["bars"].toList().last().toMap()["seconds"].toInt(), 50);
        QCOMPARE(w["instances"].toList().at(0).toMap()["name"].toString(), QString("Gone"));
        QCOMPARE(w["instances"].toList().at(0).toMap()["id"].toString(), QString());
        QCOMPARE(w["instances"].toList().at(1).toMap()["name"].toString(), QString("Counting"));
        QCOMPARE(w["versions"].toList().at(1).toMap()["name"].toString(), QString("1.12.2"));
        QCOMPARE(s->sum(data, "month", today)["bars"].toList().size(), 30);
        const QVariantMap y = s->sum(data, "year", today);
        QCOMPARE(y["bars"].toList().size(), 12);
        QCOMPARE(y["bars"].toList().last().toMap()["seconds"].toInt(), 1350);
        const QVariantMap all = s->sum(data, "all", today);
        QCOMPARE(all["bars"].toList().size(), 15);
        qint64 counting = 0;
        for (const QVariant &v : all["instances"].toList()) if (v.toMap()["name"] == "Counting") counting = v.toMap()["seconds"].toInt();
        QCOMPARE(counting, qint64(407)); // 357 have a day, 50 don't
        QVERIFY(all["undated"].toInt() >= 50);

        // A game adds itself
        const auto total = [&] { qint64 n = 0; const O d = days(); for (const QJsonValue &v : d) { const O o = v.toObject(); for (const QJsonValue &x : o) n += x.toInteger(); } return n; };
        const qint64 before = total();
        Util::writeFile(i->gameDir() + "/slow", "x");
        m_core->play(id);
        waitFor(id, "running");
        QTest::qWait(1200);
        m_core->stop(id);
        waitFor(id, "idle");
        QVERIFY(total() > before);
        QFile::remove(i->gameDir() + "/slow");
    }
    void countedByMinecraft()
    {
        const QString id = m_core->instances()->create("Worlds counted", "26.3", "release", 0, "red"), saves = m_core->instances()->find(id)->gameDir() + "/saves/";
        const QByteArray mine = StandIn::json({ { "stats", O{ { "minecraft:custom", O{ { "minecraft:play_time", 72000 }, { "minecraft:walk_one_cm", 150000 }, { "minecraft:boat_one_cm", 50000 }, { "minecraft:fall_one_cm", 999999 }, { "minecraft:deaths", 2 }, { "minecraft:mob_kills", 5 }, { "minecraft:jump", 9 } } },
            { "minecraft:mined", O{ { "minecraft:deepslate_diamond_ore", 3 }, { "minecraft:stone", 40 } } }, { "minecraft:killed", O{ { "minecraft:zombie", 5 } } } } } });
        Util::writeFile(saves + "new/players/stats/11111111-2222-3333-4444-555555555555.json", mine);
        Util::writeFile(saves + "new/level.dat", level("Brand new", true));
        Util::writeFile(saves + "old/stats/11111111-2222-3333-4444-555555555555.json", "{\"stat.mineBlock.minecraft.stone\":10,\"stat.killEntity.CaveSpider\":2,\"stat.playOneMinute\":1200,\"stat.walkOneCm\":100,\"stat.deaths\":1,\"achievement.x\":{\"value\":1}}");
        QDir().mkpath(saves + "empty");
        // A friend's, once the account is known
        Util::writeFile(saves + "new/players/stats/99999999-2222-3333-4444-555555555555.json", mine);
        QCOMPARE(Stats::files(saves + "new", { "11111111222233334444555555555555" }).size(), 1);
        QCOMPARE(Stats::files(saves + "new", { "abc" }).size(), 2);
        QFile::remove(saves + "new/players/stats/99999999-2222-3333-4444-555555555555.json");
        Stats *s = m_core->stats();
        s->count(id);
        QTRY_VERIFY(!s->counting());
        QVariantMap c = s->counted();
        QCOMPARE(c["worlds"].toInt(), 2);
        QCOMPARE(c["time"].toInt(), 3660);
        QCOMPARE(c["distance"].toInt(), 2001);
        QCOMPARE(c["deaths"].toInt(), 3);
        QCOMPARE(c["mined"].toInt(), 53);
        const QVariantMap lists = c["lists"].toMap();
        QCOMPARE(lists["mined"].toList().at(0).toMap()["count"].toInt(), 50); // both versions' stone
        QCOMPARE(lists["mined"].toList().at(1).toMap()["name"].toString(), QString("Deepslate diamond ore"));
        QCOMPARE(lists["killed"].toList().at(1).toMap()["name"].toString(), QString("Cave spider"));
        QCOMPARE(lists["moved"].toList().at(0).toMap()["name"].toString(), QString("On foot"));
        QCOMPARE(s->worldsOf(id).size(), 2);
        QCOMPARE(s->worldsOf(id).at(0).toMap()["text"].toString(), QString("Brand new"));
        s->count(id, "old");
        QTRY_VERIFY(!s->counting());
        QCOMPARE(s->counted()["mined"].toInt(), 10);
    }
    void schematics()
    {
        const auto litematic = [](const QByteArray &author, bool picture, bool regionsFirst) {
            NbtOut o;
            o.head(10, "");
            const auto regions = [&o] { o.head(10, "Regions"); o.head(10, "Main"); o.head(12, "BlockStates"); o.n(3, 4); for (int i = 0; i < 3; ++i) o.n(i, 8);
                o.head(9, "BlockStatePalette"); o.n(10, 1); o.n(1, 4); o.text("Name", "minecraft:air"); o.n(0, 1); o.n(0, 1); o.n(0, 1); };
            if (regionsFirst) regions();
            o.number("MinecraftDataVersion", 4000, 3);
            o.head(10, "Metadata");
            o.text("Name", "Iron farm"); o.text("Author", author);
            o.number("TotalBlocks", 1234, 3);
            o.head(10, "EnclosingSize"); o.number("x", 16, 3); o.number("y", 20, 3); o.number("z", 5, 3); o.n(0, 1);
            if (picture) { o.head(11, "PreviewImageData"); o.n(64, 4); for (int i = 0; i < 64; ++i) o.n(i == 9 ? 0xffff0000 : 0xff00ff00, 4); }
            o.n(0, 1);
            if (!regionsFirst) regions();
            o.n(0, 1);
            return gz(o.d);
        };
        const QString a = m_core->instances()->create("Builds", "26.3", "release", 0, "red", "fabric", "0.20.1"), b = m_core->instances()->create("Other builds", "26.3", "release", 0, "red");
        const QString from = m_core->instances()->find(a)->gameDir() + "/schematics/", to = m_core->instances()->find(b)->gameDir() + "/schematics/";
        Util::writeFile(from + "Iron farm.litematic", litematic("Kaivaja", true, true));
        Util::writeFile(from + "farms/wool.litematic", litematic("x", false, false));
        NbtOut sch; sch.head(10, "Schematic"); sch.number("Width", 0, 1); sch.head(2, "Width"); sch.n(40000, 2); sch.head(2, "Height"); sch.n(3, 2); sch.head(2, "Length"); sch.n(4, 2); sch.head(7, "Blocks"); sch.n(2, 4); sch.n(0, 2); sch.n(0, 1);
        Util::writeFile(from + "castle.schematic", gz(sch.d));
        NbtOut cr; cr.head(10, ""); cr.head(9, "size"); cr.n(3, 1); cr.n(3, 4); for (int n : { 7, 8, 9 }) cr.n(n, 4); cr.head(9, "blocks"); cr.n(10, 1); cr.n(1, 4); cr.head(9, "pos"); cr.n(3, 1); cr.n(1, 4); cr.n(5, 4); cr.n(0, 1); cr.n(0, 1);
        Util::writeFile(from + "train.nbt", gz(cr.d));
        Util::writeFile(from + "broken.schem", "not a schematic");
        Util::writeFile(from + "readme.txt", "x");
        Schematics *s = m_core->schematics();
        s->setInstance(a);
        QTRY_COMPARE(s->count(), 5);
        const auto get = [s](const QString &file, int role) { for (int r = 0; r < s->rowCount(); ++r) if (s->data(s->index(r), Qt::UserRole).toString() == file) return s->data(s->index(r), Qt::UserRole + role); return QVariant(); };
        QCOMPARE(get("Iron farm.litematic", 5).toString(), QString("16 × 20 × 5"));
        QCOMPARE(get("Iron farm.litematic", 6).toInt(), 1234);
        QCOMPARE(get("Iron farm.litematic", 3).toString(), QString("Kaivaja"));
        const QImage img = QImage::fromData(QByteArray::fromBase64(get("Iron farm.litematic", 4).toString().section(u',', 1).toLatin1()));
        QCOMPARE(img.size(), QSize(8, 8));
        QCOMPARE(img.pixelColor(1, 1), QColor(255, 0, 0));
        QCOMPARE(get("farms/wool.litematic", 2).toString(), QString("farms"));
        QCOMPARE(get("farms/wool.litematic", 5).toString(), QString("16 × 20 × 5"));
        QCOMPARE(get("castle.schematic", 5).toString(), QString("40000 × 3 × 4"));
        QCOMPARE(get("train.nbt", 5).toString(), QString("7 × 8 × 9"));
        QCOMPARE(get("broken.schem", 5).toString(), QString());
        QVERIFY(!s->usable());
        Util::writeFile(m_core->instances()->find(a)->gameDir() + "/mods/l.jar", jar("litematica"));
        s->refresh();
        QTRY_VERIFY(s->usable());

        QSignalSpy msg(m_core, &Core::message);
        s->copyTo("farms/wool.litematic", { b, a });
        s->copyTo("farms/wool.litematic", { b }); // the same one: still once
        QCOMPARE(tree(to), QStringList("farms/wool.litematic"));
        Util::writeFile(to + "castle.schematic", "another");
        s->copyTo("castle.schematic", { b });
        QCOMPARE(tree(to), QStringList({ "castle (2).schematic", "castle.schematic", "farms/wool.litematic" }));
        s->rename("train.nbt", "Night train");
        QTRY_VERIFY(get("Night train.nbt", 7).isValid());
        msg.clear();
        s->rename("Night train.nbt", "../out");
        s->rename("Night train.nbt", "castle"); // another ending, so it's free
        QCOMPARE(msg.size(), 1);
        QVERIFY(QFileInfo::exists(from + "castle.nbt") && !QFileInfo::exists(from + "../out.nbt"));
        const QString own = m_dir.path() + "/mine.litematic";
        Util::writeFile(own, litematic("me", false, true));
        msg.clear();
        s->add({ QUrl::fromLocalFile(own), QUrl::fromLocalFile(m_dir.path() + "/x.txt") });
        QCOMPARE(msg.size(), 1);
        QTRY_VERIFY(get("mine.litematic", 7).isValid());
        s->trash("../../instance.json");
        QVERIFY(QFileInfo::exists(from + "../../instance.json"));
    }
    void materials()
    {
        // Seven kinds take 3 bits, so blocks sit across two numbers. Sizes can go backwards.
        const QVector<QPair<QByteArray, QVector<QPair<QByteArray, QByteArray>>>> kinds{ { "minecraft:air", {} }, { "minecraft:stone", {} }, { "minecraft:oak_door", { { "half", "lower" } } }, { "minecraft:oak_door", { { "half", "upper" } } },
            { "minecraft:stone_slab", { { "type", "double" } } }, { "minecraft:redstone_wall_torch", { { "facing", "north" } } }, { "create:shaft", {} } };
        const int blocks = 5 * 6 * 7;
        QMap<int, int> want;
        QVector<quint64> longs((blocks * 3 + 63) / 64, 0);
        for (int i = 0; i < blocks; ++i) {
            const quint64 id = quint64((i * 5 + i / 7) % 7);
            ++want[int(id)];
            const int bit = i * 3;
            longs[bit / 64] |= id << (bit % 64);
            if (bit % 64 > 61) longs[bit / 64 + 1] |= id >> (64 - bit % 64);
        }
        NbtOut o;
        const auto palette = [&](const QByteArray &name) {
            o.head(9, name); o.n(10, 1); o.n(kinds.size(), 4);
            for (const auto &k : kinds) { o.text("Name", k.first); if (!k.second.isEmpty()) { o.head(10, "Properties"); for (const auto &p : k.second) o.text(p.first, p.second); o.n(0, 1); } o.n(0, 1); }
        };
        o.head(10, ""); o.head(10, "Regions"); o.head(10, "Main"); o.head(10, "Size"); o.number("x", -5, 3); o.number("y", 6, 3); o.number("z", -7, 3); o.n(0, 1);
        palette("BlockStatePalette");
        o.head(12, "BlockStates"); o.n(longs.size(), 4); for (const quint64 l : longs) o.n(qint64(l), 8);
        o.n(0, 1); o.n(0, 1); o.n(0, 1);
        const QString id = m_core->instances()->create("Material", "26.3", "release", 0, "red"), dir = m_core->instances()->find(id)->gameDir() + "/schematics/";
        Util::writeFile(dir + "a.litematic", gz(o.d));
        QString error;
        const Materials::Counts got = Materials::read(dir + "a.litematic", &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(got, (Materials::Counts{ { "stone", want[1] }, { "oak_door", want[2] }, { "stone_slab", want[4] * 2 }, { "redstone_torch", want[5] }, { "create:shaft", want[6] } }));

        // WorldEdit's, with a number over 127, and its third version
        for (const bool third : { false, true }) {
            NbtOut s;
            s.head(10, third ? "" : "Schematic");
            if (third) { s.head(10, "Schematic"); s.head(10, "Blocks"); }
            s.head(10, "Palette"); s.number("minecraft:dirt", 0, 3); s.number("minecraft:oak_stairs[facing=east,half=top]", 200, 3); s.n(0, 1);
            s.head(7, third ? "Data" : "BlockData"); s.n(5, 4); for (int b : { 0, 0xc8, 0x01, 0, 0 }) s.n(b, 1);
            for (int i = 0; i < (third ? 3 : 1); ++i) s.n(0, 1);
            Util::writeFile(dir + "b.schem", gz(s.d));
            QCOMPARE(Materials::read(dir + "b.schem", &error), (Materials::Counts{ { "dirt", 3 }, { "oak_stairs", 1 } }));
        }
        o = {};
        o.head(10, ""); palette("palette"); o.head(9, "blocks"); o.n(10, 1); o.n(3, 4); for (int i : { 1, 1, 2 }) { o.number("state", i, 3); o.n(0, 1); } o.n(0, 1);
        Util::writeFile(dir + "c.nbt", gz(o.d));
        QCOMPARE(Materials::read(dir + "c.nbt", &error), (Materials::Counts{ { "stone", 2 }, { "oak_door", 1 } }));
        QVERIFY(error.isEmpty());
        Util::writeFile(dir + "bad.litematic", "nonsense");
        QVERIFY(Materials::read(dir + "bad.litematic", &error).isEmpty() && !error.isEmpty());

        const auto one = [](const QString &b, const QMap<QString, QString> &state = {}) { Materials::Counts c; Materials::item(b, state, 1, c); return c; };
        QCOMPARE(one("minecraft:water", { { "level", "0" } }), (Materials::Counts{ { "water_bucket", 1 } }));
        QVERIFY(one("minecraft:water", { { "level", "3" } }).isEmpty() && one("minecraft:piston_head").isEmpty() && one("minecraft:red_bed", { { "part", "head" } }).isEmpty());
        QCOMPARE(one("minecraft:potted_poppy"), (Materials::Counts{ { "flower_pot", 1 }, { "poppy", 1 } }));
        QCOMPARE(one("minecraft:red_candle_cake"), (Materials::Counts{ { "cake", 1 }, { "red_candle", 1 } }));
        QCOMPARE(one("minecraft:kelp_plant"), (Materials::Counts{ { "kelp", 1 } }));
        QCOMPARE(one("minecraft:cobblestone_wall"), (Materials::Counts{ { "cobblestone_wall", 1 } }));
        QCOMPARE(one("minecraft:oak_wall_hanging_sign"), (Materials::Counts{ { "oak_hanging_sign", 1 } }));
        QCOMPARE(one("minecraft:snow", { { "layers", "3" } }), (Materials::Counts{ { "snow", 3 } }));
        QCOMPARE(Materials::amount(1728 * 2 + 64 + 5, 64), QString("2 shulker boxes + 1 stack + 5"));
        QCOMPARE(Materials::amount(20, 16), QString("1 stack + 4"));

        // Ticked off, and still so in a copy with another name
        Materials *m = m_core->materials();
        m->look(id, "a.litematic");
        QTRY_VERIFY(!m->busy());
        QCOMPARE(m->rows().size(), 5);
        QVERIFY(m->rows().at(0).toMap()["count"].toInt() >= m->rows().at(1).toMap()["count"].toInt());
        m->setDone("stone", true);
        QVERIFY(QFile::copy(dir + "a.litematic", dir + "copy.litematic"));
        m->look(id, "copy.litematic");
        QTRY_VERIFY(!m->busy());
        QCOMPARE(m->gathered(), 1);
        QVERIFY(m->text().contains("[x] ") && m->text().startsWith("copy\n"));
        m->clear();
        QVERIFY(Util::readJson(Util::path("materials.json")).isEmpty());
        m->look(id, "../../instance.json");
        QVERIFY(!m->busy());
        m->close();
    }
    void clashes()
    {
        using ModClash::matches;
        for (const char *yes : { "*", ">=1.0 <2.0", "1.2.x", "~1.2", "^1.0", "1.2.3", "=1.2.3", "<= 1.2.3", ">1.2.3-beta.1" }) QVERIFY2(matches(yes, "1.2.3+mc26.3", false), yes);
        for (const char *no : { "<1.2.3", ">1.2.3", "1.3.x", "~1.3", "^2.0", "1.2", ">=2.0 <1.0", "", "<1.2.3-" }) QVERIFY2(!matches(no, "1.2.3", false), no);
        QVERIFY(!matches("<0.6.0-", "0.6.0-beta.1", false) && matches("<0.6.0", "0.6.0-beta.1", false));
        QVERIFY(!matches("<2.0", "mc26.3-1.0", false) && matches("mc26.3-1.0", "mc26.3-1.0", false));
        QVERIFY(matches("[1.0,2.0)", "1.5", true) && !matches("[1.0,2.0)", "2.0", true) && matches("(,1.0]", "0.4", true) && matches("[1.0]", "1.0", true) && !matches("[1.0]", "1.1", true)
                && matches("[1,2),[3,4)", "3.5", true) && !matches("[1,2),[3,4)", "2.5", true) && matches("", "7", true) && matches("(1.0,)", "1.1", true) && !matches("(1.0,)", "1.0", true));

        const QString id = m_core->instances()->create("Clashing", "26.3", "release", 0, "red", "fabric", "0.20.1"), mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        Util::writeFile(mods + "opti.jar", zip({ { "fabric.mod.json", StandIn::json({ { "id", "opti" }, { "name", "Opti" }, { "version", "1.0" }, { "breaks", O{ { "sod", "<0.7" }, { "absent", "*" } } }, { "conflicts", O{ { "mild", A{ ">=9", "*" } } } } }) } }));
        Util::writeFile(mods + "sod.jar", zip({ { "fabric.mod.json", StandIn::json({ { "id", "sodium" }, { "provides", A{ "sod" } }, { "name", "Sod" }, { "version", "0.6.5" }, { "breaks", O{ { "opti", "*" } } } }) } }));
        Util::writeFile(mods + "mild.jar", jar("mild"));
        const auto found = ModClash::find(ModClash::read(mods));
        QCOMPARE(found.size(), 2);
        QCOMPARE(std::count_if(found.cbegin(), found.cend(), [](const auto &c) { return c.hard; }), 1);
        const auto neo = Content::read([&] { Util::writeFile(m_dir.path() + "/neo.jar", zip({ { "META-INF/neoforge.mods.toml", "[[mods]]\nmodId=\"a\"\nversion=\"1\"\n[[dependencies.a]]\nmodId=\"bad\"\ntype = \"incompatible\"\nversionRange=\"[1,2)\"\n[[dependencies.a]]\n  modId='good'\n  type='required'\n  versionRange='[1,)'\n[[dependencies.a]]\nmodId=\"meh\"\ntype=\"discouraged\"\n" } })); return m_dir.path() + "/neo.jar"; }(), "mod");
        QCOMPARE(neo.needs, QStringList("good"));
        QCOMPARE(neo.breaks.size(), 2);
        QVERIFY(neo.breaks.at(0).id == "bad" && neo.breaks.at(0).hard && neo.breaks.at(0).ranges == QStringList("[1,2)") && !neo.breaks.at(1).hard);

        Content *c = m_core->content();
        c->setInstance(id);
        c->setKind("mod");
        QTRY_COMPARE(c->sorts().value("clash").toInt(), 3);
        // Not started, and nothing is left behind
        QSignalSpy clash(m_core, &Core::clashFound), runs(m_core, &Core::runningChanged);
        m_core->play(id);
        QTRY_COMPARE(clash.size(), 1);
        QCOMPARE(m_core->instances()->find(id)->state, QString("idle"));
        QCOMPARE(runs.size(), 0);
        const QVariantMap pair = clash.first().at(1).toList().at(0).toMap();
        QCOMPARE(clash.first().at(1).toList().size(), 1); // the mild one doesn't stop anything
        QCOMPARE(QStringList({ pair["one"].toString(), pair["other"].toString() }), QStringList({ "Opti", "Sod" }));
        m_core->playAnyway(id, {}, {});
        waitFor(id, "idle");
        QCOMPARE(clash.size(), 1);
        QVERIFY(runs.size() > 0);
        m_core->switchOff(id, pair["oneFile"].toString());
        playToEnd(id);
        QCOMPARE(clash.size(), 1);
        QTRY_COMPARE(c->sorts().value("clash").toInt(), 0);
    }
    void packOrder()
    {
        const QString id = m_core->instances()->create("Packs", "26.3", "release", 0, "red", "fabric", "0.20.1"), game = m_core->instances()->find(id)->gameDir(), packs = game + "/resourcepacks/";
        const auto pack = [&](const QString &name, const O &about) { Util::writeFile(packs + name, zip({ { "pack.mcmeta", StandIn::json({ { "pack", about } }) } })); };
        pack("A pack.zip", { { "pack_format", 34 } });
        pack("b.zip", { { "pack_format", 15 }, { "supported_formats", A{ 15, 80 } } });
        pack("c.zip", { { "min_format", A{ 70, 1 } }, { "max_format", 90 } });
        Util::writeFile(packs + "folder/pack.mcmeta", StandIn::json({ { "pack", O{ { "pack_format", 75 } } } }));
        Util::writeFile(game + "/options.txt", "version:4500\nresourcePacks:[\"vanilla\",\"file/b.zip\",\"fabric\",\"file/gone.zip\"]\nincompatibleResourcePacks:[]\nfov:0.5\n");
        Content *c = m_core->content();
        c->setInstance(id);
        c->setKind("resourcepack");
        const auto list = [c] { QStringList l; for (int r = 0; r < c->rowCount(); ++r) l << (c->data(c->index(r), Qt::UserRole + 1).toBool() ? "+" : "-") + c->data(c->index(r), Qt::UserRole).toString(); return l; };
        const auto line = [&](const QString &k) { Options o; o.read(game + "/options.txt"); return o.value(k); };
        QTRY_COMPARE(list(), QStringList({ "+b.zip", "-A pack.zip", "-c.zip", "-folder" }));
        c->setEnabled("folder", true);
        QTRY_COMPARE(list(), QStringList({ "+folder", "+b.zip", "-A pack.zip", "-c.zip" }));
        c->setEnabled("A pack.zip", true);
        QTRY_COMPARE(list().first(), QString("+A pack.zip"));
        QCOMPARE(line("resourcePacks"), QString("[\"vanilla\",\"file/b.zip\",\"fabric\",\"file/gone.zip\",\"file/folder\",\"file/A pack.zip\"]"));
        QCOMPARE(line("fov"), QString("0.5"));
        c->move("A pack.zip", false);
        QTRY_COMPARE(list(), QStringList({ "+folder", "+A pack.zip", "+b.zip", "-c.zip" }));
        PackOrder::set(game, "26.3", "gone.zip", false);
        c->move("b.zip", true); // over the one of a mod too
        QTRY_COMPARE(list(), QStringList({ "+folder", "+b.zip", "+A pack.zip", "-c.zip" }));
        QVERIFY(line("resourcePacks").startsWith("[\"vanilla\",\"file/A pack.zip\",\"fabric\",\"file/b.zip\""));
        QVERIFY(!PackOrder::move(game, "folder", true));
        PackOrder::rename(game, "b.zip", "b 2.zip");
        QVERIFY(line("resourcePacks").contains("\"file/b 2.zip\""));
        PackOrder::rename(game, "b 2.zip", "b.zip");
        // The game says which packs fit. The others stay on only if Minecraft was told they may.
        Util::writeFile(Util::path("versions/77.1/77.1.jar"), zip({ { "version.json", "{\"pack_version\":{\"resource_major\":75,\"resource_minor\":0,\"data_major\":90}}" } }));
        QCOMPARE(PackOrder::format("77.1"), 75);
        QCOMPARE(PackOrder::format("1.12.2"), 3);
        QCOMPARE(PackOrder::format("88"), 0);
        PackOrder::settle(game, "77.1");
        QCOMPARE(line("incompatibleResourcePacks"), QString("[\"file/A pack.zip\"]"));
        QCOMPARE(Content::read(packs + "c.zip", "resourcepack").oldest, 70);
        c->setEnabled("A pack.zip", false);
        PackOrder::settle(game, "77.1");
        QCOMPARE(line("incompatibleResourcePacks"), QString("[]"));
        // 1.12: only names. And before the first start there's no file yet.
        const QString old = m_dir.path() + "/oldgame";
        QVERIFY(PackOrder::set(old, "1.12.2", "x.zip", true) && PackOrder::set(old, "1.12.2", "y.zip", true));
        QCOMPARE(PackOrder::on(old), QStringList({ "y.zip", "x.zip" }));
        PackOrder::move(old, "x.zip", true);
        QCOMPARE(PackOrder::on(old), QStringList({ "x.zip", "y.zip" }));
        QVERIFY(!PackOrder::can("1.5.2") && !PackOrder::can("b1.7.3") && PackOrder::can("1.6.4") && PackOrder::can("26.4-snapshot-1"));
        c->setKind("mod");
    }
    void graphicsAndLoader()
    {
        QVERIFY(Core::hasVulkan("26.2") && Core::hasVulkan("26.4-snapshot-1") && Core::hasVulkan("27.1") && !Core::hasVulkan("26.1.2") && !Core::hasVulkan("1.21.11") && !Core::hasVulkan("b1.7.3"));
        const QString g = m_dir.path() + "/gfx";
        const auto text = [&] { QFile f(g + "/options.txt"); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
        Core::writeGraphics(g, "opengl");
        QCOMPARE(text(), QByteArray("preferredGraphicsBackend:\"opengl\"\n"));
        Util::writeFile(g + "/options.txt", "a:1\ngraphicsApiPreference:\"default\"\n");
        Core::writeGraphics(g, "vulkan");
        QCOMPARE(text(), QByteArray("a:1\ngraphicsApiPreference:\"prefer_vulkan\"\n"));
        QCOMPARE(Shared::partOf("preferredGraphicsBackend"), QString());
        // Written when it starts, for versions that have it
        const QString id = "survival-world", options = m_core->instances()->find(id)->gameDir() + "/options.txt";
        const auto now = [&] { Options o; o.read(options); return o.value("preferredGraphicsBackend"); };
        playToEnd(id);
        QCOMPARE(now(), QString());
        m_core->setGraphics("vulkan");
        playToEnd(id);
        QCOMPARE(now(), QString("\"vulkan\""));
        m_core->instances()->update(id, { { "graphics", "opengl" } });
        playToEnd(id);
        QCOMPARE(now(), QString("\"opengl\""));
        m_core->instances()->update(id, { { "graphics", "" } });
        m_core->setGraphics("game");

        LoaderList *l = m_core->loaders();
        m_net.files["/meta.quiltmc.org/v3/versions/loader/26.3"] = QJsonDocument(A{ O{ { "loader", O{ { "version", "0.31.0-beta.1" } } } }, O{ { "loader", O{ { "version", "0.30.0" } } } } }).toJson();
        QSignalSpy known(l, &LoaderList::newestChanged);
        QCOMPARE(l->newer("quilt", "26.3", "0.29.1"), QString());
        QTRY_COMPARE(known.size(), 1);
        QCOMPARE(l->newer("quilt", "26.3", "0.29.1"), QString("0.30.0"));
        QCOMPARE(l->newer("quilt", "26.3", "0.30.0"), QString());
        QCOMPARE(l->newer("quilt", "26.3", "0.31.0-beta.1"), QString());
        QCOMPARE(l->newer("", "26.3", ""), QString());
        QCOMPARE(m_net.hits.value("/meta.quiltmc.org/v3/versions/loader/26.3"), 1);
    }
    void huntLogic()
    {
        // Plays the person: says whether the problem is there, and counts the starts.
        const auto hunt = [](const QVector<QVector<int>> &needs, const std::function<bool(const QSet<int> &)> &there, int *starts) {
            QVector<bool> a;
            for (;;) {
                const ModHunt::Now now = ModHunt::work(needs, a);
                if (!now.verdict.isEmpty() || a.size() > 200) { *starts = int(a.size()); return now; }
                for (const int i : now.on) for (const int j : needs.at(i)) if (!now.on.contains(j)) qFatal("%d is on without %d", i, j);
                a << there(now.on);
            }
        };
        int starts = 0;
        for (const int n : { 1, 2, 3, 7, 40, 100 }) {
            QVector<QVector<int>> needs(n);
            for (int i = 3; i < n; ++i) { if (i % 3 == 0) needs[i] << 0; if (i % 5 == 0) needs[i] << i - 1 << 1; }
            for (int bad = 0; bad < n; ++bad) {
                const auto r = hunt(needs, [bad](const QSet<int> &on) { return on.contains(bad); }, &starts);
                QCOMPARE(r.verdict, QString("mods"));
                QCOMPARE(r.found, QVector<int>{ bad });
                QVERIFY2(starts <= 9, qPrintable(QString::number(starts))); // 100 mods: 7, and one or two to be sure
            }
            if (n < 7) continue;
            for (int b = 1; b < n; b += 2) for (int c = 0; c < b; c += 3) {
                const auto r = hunt(needs, [b, c](const QSet<int> &on) { return on.contains(b) && on.contains(c); }, &starts);
                QCOMPARE(r.verdict, QString("mods"));
                QVERIFY(r.found.contains(b) && r.found.size() <= 2 && (r.found.contains(c) || needs.at(b).contains(c) || r.found.size() == 1));
            }
            QCOMPARE(hunt(needs, [](const QSet<int> &) { return true; }, &starts).verdict, QString("none"));
            QCOMPARE(hunt(needs, [](const QSet<int> &) { return false; }, &starts).verdict, QString("gone"));
        }
        // Two that need each other
        const auto r = hunt({ { 1 }, { 0 }, {} }, [](const QSet<int> &on) { return on.contains(2); }, &starts);
        QCOMPARE(r.found, QVector<int>{ 2 });
    }
    void hunting()
    {
        const QString id = m_core->instances()->create("Hunt", "26.3", "release", 0, "red", "fabric", "0.20.1"), mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        const auto mod = [&](const QString &name, const O &needs, const QByteArray &inside = {}) {
            QHash<QString, QByteArray> files{ { "fabric.mod.json", StandIn::json({ { "id", name }, { "name", name.toUpper() }, { "version", "1" }, { "depends", needs } }) } };
            if (!inside.isEmpty()) files.insert("META-INF/jars/in.jar", inside);
            Util::writeFile(mods + name + "-1.jar", zip(files));
        };
        mod("alpha", { { "zeta", "*" }, { "minecraft", "*" } });
        mod("bad", {});
        mod("carry", { }, jar("hidden"));
        mod("delta", { { "hidden", "*" } });
        mod("zeta", {});
        Util::writeFile(mods + "was-off.jar.disabled", jar("wasoff"));
        const QStringList before = tree(mods);
        ModHunt *h = m_core->hunt();
        h->setInstance(id);
        QVERIFY(!h->active());
        QSignalSpy msg(m_core, &Core::message), done(h, &ModHunt::finished);
        m_core->startHunt(id, true);
        QTRY_VERIFY(h->active());
        QCOMPARE(h->total(), 5);
        const QJsonArray order = Util::readJson(ModHunt::file(id)).value("mods").toArray();
        QStringList names;
        for (const QJsonValue &m : order) names << m.toObject().value("name").toString();
        QCOMPARE(names, QStringList({ "ZETA", "ALPHA", "BAD", "CARRY", "DELTA" }));
        QCOMPARE(order.at(4).toObject().value("needs").toArray(), A{ 3 }); // a mod inside another's file
        QVERIFY(m_core->instances()->get(id).value("hunting").toBool());
        // Nothing else changes the mods meanwhile
        m_core->modSets()->setInstance(id);
        m_core->modSets()->create("x", "y");
        QVERIFY(m_core->modSets()->names().isEmpty());
        m_core->change(id, { { "version", "1.12.2" } }, false);
        QCOMPARE(m_core->instances()->find(id)->version, QString("26.3"));

        const auto isOn = [&](const QString &m) { return QFileInfo::exists(mods + m + "-1.jar"); };
        const QString crash = m_core->instances()->find(id)->gameDir() + "/crash";
        QVERIFY(isOn("zeta") && !isOn("delta"));
        for (int i = 0; h->verdict().isEmpty() && i < 9; ++i) {
            QVERIFY(!h->played() && h->on() == int(tree(mods).filter(QRegularExpression("jar$")).size()));
            if (isOn("bad")) Util::writeFile(crash, "x"); else QFile::remove(crash);
            playToEnd(id);
            QTRY_VERIFY(h->played());
            QCOMPARE(h->crashed(), isOn("bad"));
            if (i == 1) { // Louhos was closed in between, and an answer taken back
                h->setInstance({});
                h->setInstance(id);
                const QStringList then = tree(mods);
                h->answer(!isOn("bad"));
                h->back();
                QCOMPARE(tree(mods), then);
                QVERIFY(h->played());
            }
            h->answer(isOn("bad"));
        }
        QFile::remove(crash);
        QVERIFY(msg.isEmpty() && done.size() >= 3); // the page asks, so no message about crashing
        QCOMPARE(h->verdict(), QString("mods"));
        QCOMPARE(h->found().size(), 1);
        QCOMPARE(h->found().first().toMap().value("file").toString(), QString("bad-1.jar"));
        QCOMPARE(tree(mods), before);
        h->stop({ "bad-1.jar" });
        QVERIFY(!h->active() && !isOn("bad") && isOn("delta") && !QFileInfo::exists(ModHunt::file(id)));
        QVERIFY(QFileInfo::exists(mods + "was-off.jar.disabled") && !m_core->instances()->get(id).value("hunting").toBool());
        // A library goes off with what needs it
        m_core->startHunt(id, false);
        QTRY_VERIFY(h->active());
        while (h->verdict().isEmpty()) h->answer(isOn("carry"));
        QCOMPARE(h->found().first().toMap().value("along").toStringList(), QStringList("DELTA"));
        h->stop({ "carry-1.jar" });
        QVERIFY(!isOn("carry") && !isOn("delta") && isOn("alpha"));
        for (const char *m : { "carry", "delta" }) QFile::rename(mods + m + "-1.jar.disabled", mods + m + "-1.jar");
        // Stopped halfway: as it was
        const QStringList now = tree(mods);
        m_core->startHunt(id, false);
        QTRY_VERIFY(h->active());
        QVERIFY(tree(mods) != now);
        h->stop();
        QCOMPARE(tree(mods), now);
        // Offered after a crash that doesn't say what to do
        Util::writeFile(crash, "x");
        playToEnd(id);
        QCOMPARE(m_core->crash(id).last().toMap().value("action").toString(), QString("hunt"));
        QFile::remove(crash);
    }
    void speed()
    {
        const QString sys = m_dir.path() + "/sys", list = m_dir.path() + "/pci.ids";
        Util::writeFile(list, "# names\n1002  Advanced Micro Devices\n\t744c  Navi 31 [Radeon RX 7900 XTX]\n10de  NVIDIA Corporation\n\t744c  Wrong\n\t2786  AD104 [GeForce RTX 4070]\n\t\t1043 88e1  Someone's\n8086  Intel Corporation\n\t4680  AlderLake-S GT1 [UHD Graphics 770]\n");
        const auto card = [&](const QString &n, const QString &slot, const QByteArray &vendor, const QByteArray &device, const QString &driver) {
            const QString d = sys + "/devices/" + slot;
            Util::writeFile(d + "/vendor", vendor + "\n");
            Util::writeFile(d + "/device", device + "\n");
            QDir().mkpath(sys + "/drivers/" + driver);
            QDir().mkpath(sys + "/class/drm/" + n + "-DP-1");
            QDir().mkpath(sys + "/class/drm/" + n);
            QFile::link(sys + "/drivers/" + driver, d + "/driver");
            QFile::link(d, sys + "/class/drm/" + n + "/device");
        };
        card("card0", "0000:00:02.0", "0x8086", "0x4680", "i915");
        card("card1", "0000:01:00.0", "0x10de", "0x2786", "nvidia");
        const auto all = Speed::cards(sys, { list });
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.at(0).name, QString("Intel UHD Graphics 770"));
        QCOMPARE(all.at(1).name, QString("NVIDIA GeForce RTX 4070"));
        QCOMPARE(Speed::cards(sys, { "/nowhere" }).at(1).name, QString("NVIDIA 01:00.0"));
        QProcessEnvironment e;
        Speed::use(all.at(1), all, e);
        QCOMPARE(e.value("__GLX_VENDOR_LIBRARY_NAME"), QString("nvidia"));
        QCOMPARE(e.value("__NV_PRIME_RENDER_OFFLOAD"), QString("1"));
        QVERIFY(!e.contains("DRI_PRIME"));
        Speed::use(all.at(0), all, e);
        QCOMPARE(e.value("DRI_PRIME"), QString("pci-0000_00_02_0!"));
        QCOMPARE(e.value("__GLX_VENDOR_LIBRARY_NAME"), QString("mesa"));
        QVERIFY(!e.contains("__NV_PRIME_RENDER_OFFLOAD") && !e.contains("__VK_LAYER_NV_optimus"));
        QProcessEnvironment two;
        Speed::use({ "0000:03:00.0", "AMD", "amdgpu" }, { all.at(0), { "0000:03:00.0", "AMD", "amdgpu" } }, two);
        QCOMPARE(two.toStringList(), QStringList("DRI_PRIME=pci-0000_03_00_0!")); // both Mesa's: nothing else to say

        // In front of Java, inside the instance's own wrapper
        const QString bin = m_dir.path() + "/speedbin/", id = "survival-world";
        const QByteArray path = qgetenv("PATH");
        for (const char *p : { "gamemoderun", "mangohud", "own" }) {
            Util::writeFile(bin + p, "#!/bin/sh\necho \"ran:$(basename $0) $1\"\n[ \"$1\" = --dlsym ] && shift\nexec \"$@\"\n");
            QFile::setPermissions(bin + p, QFile::ReadOwner | QFile::ExeOwner);
        }
        qputenv("PATH", bin.toUtf8() + ":" + path);
        const auto ran = [&] { playToEnd(id); QStringList o; for (const QString &l : lines(id)) if (l.startsWith("ran:")) o << QFileInfo(l.mid(4).section(u' ', 0, 0)).fileName(); return o; };
        m_core->instances()->update(id, { { "wrapper", bin + "own" } });
        QCOMPARE(ran(), QStringList("own"));
        m_core->setGameMode(true);
        m_core->setMangoHud(true);
        QCOMPARE(ran(), QStringList({ "own", "gamemoderun", "mangohud" }));
        m_core->instances()->update(id, { { "mangoHud", "off" }, { "wrapper", "gamemoderun" }, { "gpu", "0000:99:00.0" } });
        QCOMPARE(ran(), QStringList("gamemoderun")); // once is enough
        QVERIFY(lines(id).join(u'\n').contains("isn't there any more"));
        QCOMPARE(Util::readJson(Util::path("instances/survival-world/instance.json")).value("mangoHud").toString(), QString("off"));
        m_core->instances()->update(id, { { "wrapper", "" }, { "gpu", "" }, { "mangoHud", "" } });
        QFile::remove(bin + "mangohud");
        QCOMPARE(ran(), QStringList("gamemoderun"));
        QVERIFY(lines(id).join(u'\n').contains("MangoHud is switched on, but isn't installed"));
        qputenv("PATH", path);
        m_core->setGameMode(false);
        m_core->setMangoHud(false);
    }
    void copying()
    {
        const QString id = "sets", game = m_core->instances()->find(id)->gameDir();
        Util::writeFile(game + "/saves/W/level.dat", "w");
        Util::writeFile(game + "/screenshots/s.png", "s");
        Util::writeFile(game + "/config/x.txt", "x");
        Util::writeFile(game + "/crash-reports/c.txt", "c");
        m_core->instances()->update(id, { { "group", "Tests" }, { "memoryMb", 3000 } });
        QImage img(16, 16, QImage::Format_RGB32);
        img.fill(Qt::red);
        QByteArray png;
        QBuffer buf(&png);
        img.save(&buf, "PNG");
        QVERIFY(!m_core->instances()->usePicture(id, game + "/config/x.txt") && m_core->instances()->find(id)->picture.isEmpty());
        Util::writeFile(m_dir.path() + "/a #1 50%.png", png);
        QVERIFY(m_core->instances()->usePicture(id, m_dir.path() + "/a #1 50%.png") && QFileInfo::exists(m_core->instances()->find(id)->picturePath()));
        QSignalSpy msg(m_core, &Core::message), made(m_core->packs(), &Packs::created);
        m_core->packs()->copy(id, "", false, true);
        QCOMPARE(m_core->instances()->find(id)->state, QString("preparing")); // not to be played now
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Sets (copy) is ready."));
        const QString to = made.first().first().toString();
        const Instance *c = m_core->instances()->find(to);
        QVERIFY(c && c->state == "idle" && m_core->instances()->find(id)->state == "idle");
        QCOMPARE(c->loader + c->group + QString::number(c->memoryMb) + QString::number(c->playSeconds), QString("fabricTests30000"));
        QVERIFY(!c->lastPlayed.isValid() && QFileInfo::exists(c->picturePath()) && c->picturePath().contains(to));
        QStringList files = tree(c->gameDir());
        QCOMPARE(files, QStringList({ "config/x.txt", "mods/a-1.jar", "mods/b-2.jar.disabled", "mods/c-1.jar", "mods/d-1.jar", "screenshots/s.png" }));
        QVERIFY(QFileInfo::exists(Util::path("instances/" + to + "/sets.json")));
        // Its own files, not the same ones
        Util::writeFile(c->gameDir() + "/config/x.txt", "changed");
        QFile x(game + "/config/x.txt");
        QVERIFY(x.open(QIODevice::ReadOnly));
        QCOMPARE(x.readAll(), QByteArray("x"));
        // Cancelled: nothing is left, and the first one is free again
        made.clear();
        m_core->packs()->copy(id, "Never", true, true);
        m_core->stop(made.first().first().toString());
        QTRY_COMPARE(m_core->instances()->find(id)->state, QString("idle"));
        QVERIFY(!m_core->instances()->find("never") && !QFileInfo::exists(Util::path("instances/never")));
    }

    void performanceMods()
    {
        const QString id = m_core->instances()->create("Quick", "26.3", "release", 0, "red", "fabric", "0.20.1"), mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        const std::pair<const char *, const char *> have[] = { { "AANobbMI", "sodium" }, { "gvQqBUqZ", "lithium" } };
        A projects;
        for (const auto &[p, name] : have) {
            const O f = m_net.add(QStringLiteral("cdn.modrinth.com/%1.jar").arg(QLatin1String(name)), jar(QString::fromLatin1(name)));
            m_net.files[QStringLiteral("/api.modrinth.com/v2/project/%1/version").arg(QLatin1String(p))] = QJsonDocument(A{ O{ { "id", QString::fromLatin1(p) + "1" }, { "project_id", p }, { "version_type", "release" },
                { "files", A{ O{ { "url", f.value("url") }, { "filename", QString::fromLatin1(name) + ".jar" }, { "primary", true }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } } } } } }).toJson();
            projects << O{ { "id", p }, { "title", name }, { "project_type", "mod" } };
        }
        for (const char *p : { "uXXizFIs", "NNAgCjsB", "5ZwdcRci", "nmDcB62a" }) m_net.files[QStringLiteral("/api.modrinth.com/v2/project/%1/version").arg(QLatin1String(p))] = "[]";
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(projects).toJson();
        QSignalSpy msg(m_core, &Core::message);
        m_core->modrinth()->addPerformance(id);
        QTRY_COMPARE(msg.size(), 2); // it's getting them, and it's done
        QCOMPARE(msg.last().first().toString(), QString("2 performance mods are installed. No version yet for 26.3: Entity Culling, FerriteCore, ImmediatelyFast, ModernFix."));
        QCOMPARE(tree(mods), QStringList({ "lithium.jar", "sodium.jar" }));
        // Again: only what's missing is asked for, and there's nothing. That's fine, since the others are there
        msg.clear();
        m_core->modrinth()->addPerformance(id);
        QTRY_COMPARE(msg.size(), 2);
        QCOMPARE(msg.last().first().toString(), QString("Every performance mod that's out for Minecraft 26.3 is installed already. No version yet: Entity Culling, FerriteCore, ImmediatelyFast, ModernFix."));
        QVERIFY(!msg.last().at(1).toBool());
        // Files from elsewhere count too, and nothing of it is there a second time
        const QString other = m_core->instances()->create("By hand", "26.3", "release", 0, "red", "fabric", "0.20.1"), its = m_core->instances()->find(other)->gameDir() + "/mods/";
        for (const char *n : { "sodium", "lithium", "ferritecore", "entityculling", "immediatelyfast", "modernfix" }) Util::writeFile(its + "own-" + n + ".jar", jar(QString::fromLatin1(n)));
        m_core->content()->setInstance(other);
        m_core->content()->setKind("mod");
        QTRY_COMPARE(m_core->content()->modIds(other).size(), 6);
        msg.clear();
        m_core->modrinth()->addPerformance(other);
        QCOMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("All of the performance mods are installed already."));
        QCOMPARE(tree(its).size(), 6);
        // None there and none out
        const QString bare = m_core->instances()->create("Too new", "26.3", "release", 0, "red", "fabric", "0.20.1");
        for (const auto &[p, name] : have) m_net.files[QStringLiteral("/api.modrinth.com/v2/project/%1/version").arg(QLatin1String(p))] = "[]";
        msg.clear();
        m_core->modrinth()->addPerformance(bare);
        QTRY_COMPARE(msg.size(), 2);
        QVERIFY(msg.last().at(1).toBool() && msg.last().first().toString().contains("None of the performance mods"));
    }

    void exporting()
    {
        const QByteArray known = jar("known"), own = jar("own");
        O f = m_net.add("cdn.modrinth.com/data/KN/versions/1/known%201.jar", known);
        m_net.files["/cdn.modrinth.com/data/KN/versions/1/known 1.jar"] = known;
        const QString id = m_core->instances()->create("To share", "26.3", "release", 0, "red", "fabric", "0.20.1"), game = m_core->instances()->find(id)->gameDir() + "/";
        const QHash<QString, QByteArray> there{ { "mods/known 1.jar", known }, { "mods/own.jar", own }, { "mods/off.jar.disabled", jar("off") }, { "config/a/b.toml", "b" }, { "config/\u00e4.txt", "\u00e4" }, { "options.txt", "fov:1" },
                                                { "saves/W/level.dat", "w" }, { "logs/latest.log", "secret" }, { "servers.dat.before-sharing", "x" }, { ".cache/x", "x" } };
        for (auto it = there.begin(); it != there.end(); ++it) Util::writeFile(game + it.key(), it.value());
        m_net.handlers["/api.modrinth.com/v2/version_files"] = [&, f](const QByteArray &, const QByteArray &b) {
            const bool asked = QJsonDocument::fromJson(b).object().value("hashes").toArray().contains(StandIn::sha1(known));
            const O file{ { "url", f.value("url") }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") }, { "sha512", "512" } } } };
            return StandIn::Answer{ 200, asked ? StandIn::json({ { StandIn::sha1(known), O{ { "project_id", "KN" }, { "id", "1" }, { "files", A{ O{ { "url", "https://cdn.modrinth.com/else.jar" }, { "hashes", O{ { "sha1", "x" } } } }, file } } } } }) : QByteArray("{}") };
        };
        PackExport *e = m_core->packExport();
        e->look(id);
        QTRY_VERIFY(!e->busy());
        QVERIFY(e->error().isEmpty());
        QCOMPARE(e->linked(), 1);
        QCOMPARE(e->loose(), QStringList{ "mods/own.jar" });
        QStringList extras, on;
        for (const QVariant &x : e->extras()) { extras << x.toMap().value("path").toString(); if (x.toMap().value("on").toBool()) on << extras.last(); }
        QCOMPARE(extras, QStringList({ "config", "saves", "options.txt" }));
        QCOMPARE(on, QStringList{ "config" });

        const QString to = m_dir.path() + "/shared pack";
        QSignalSpy done(e, &PackExport::done), msg(m_core, &Core::message), made(m_core->packs(), &Packs::created);
        e->write(to, "My pack", "2.0", "Words", { "config", "../../../x" }, true);
        QTRY_COMPARE(done.size(), 1);
        const O index = QJsonDocument::fromJson(Util::readZip(to + ".mrpack", { "modrinth.index.json" }).value("modrinth.index.json")).object();
        QCOMPARE(index.value("dependencies").toObject(), O({ { "minecraft", "26.3" }, { "fabric-loader", "0.20.1" } }));
        QCOMPARE(index.value("versionId").toString() + index.value("summary").toString(), QString("2.0Words"));
        QCOMPARE(index.value("files").toArray().size(), 1);
        QCOMPARE(index.value("files").toArray().first().toObject().value("hashes").toObject().value("sha512").toString(), QString("512"));
        // And back: the same, without what wasn't chosen
        msg.clear();
        m_core->packs()->installFile(to + ".mrpack");
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("My pack is ready to play."));
        const QString back = Util::path("instances/" + made.first().first().toString() + "/minecraft/");
        QCOMPARE(tree(back), QStringList({ "config/a/b.toml", QString::fromUtf8("config/\u00e4.txt"), "mods/known 1.jar", "mods/own.jar" }));
        // Somewhere it can't go
        msg.clear();
        e->write("/proc/nowhere/x.mrpack", "x", "", "", {}, false);
        QTRY_COMPARE(msg.size(), 1);
        QVERIFY(msg.first().at(1).toBool() && !e->writing());
        m_net.handlers.remove("/api.modrinth.com/v2/version_files");
    }

    void dataPacks()
    {
        const QString id = "to-share", saves = m_core->instances()->find(id)->gameDir() + "/saves/";
        const O f = m_net.add("cdn.modrinth.com/dp.zip", zip({ { "pack.mcmeta", "{}" } })), mod = m_net.add("cdn.modrinth.com/dp.jar", jar("dp"));
        auto file = [](const O &f, const char *name, bool first) { return O{ { "url", f.value("url") }, { "filename", name }, { "primary", first }, { "size", f.value("size") }, { "hashes", O{ { "sha1", f.value("sha1") } } } }; };
        QByteArray asked;
        m_net.handlers["/api.modrinth.com/v2/project/DP/version"] = [&, f, mod](const QByteArray &h, const QByteArray &) {
            asked = QByteArray::fromPercentEncoding(h.split('\n').first());
            return StandIn::Answer{ 200, QJsonDocument(A{ O{ { "id", "DP1" }, { "project_id", "DP" }, { "version_type", "release" }, { "loaders", A{ "datapack", "fabric" } }, { "files", A{ file(mod, "dp.jar", true), file(f, "dp.zip", false) } } } }).toJson() };
        };
        m_net.files["/api.modrinth.com/v2/projects"] = QJsonDocument(A{ O{ { "id", "DP" }, { "title", "Pack" }, { "project_type", "mod" } } }).toJson();
        Content *c = m_core->content();
        c->setInstance(id);
        c->setWorld("W");
        c->setKind("datapack");
        QSignalSpy msg(m_core, &Core::message);
        for (const char *w : { "W", "Other" }) { // having it in one world says nothing about another
            msg.clear();
            c->setWorld(w);
            m_core->modrinth()->open(id, "datapack");
            m_core->modrinth()->install("DP");
            QTRY_COMPARE(msg.size(), 1);
            QVERIFY2(!msg.first().at(1).toBool(), qPrintable(msg.first().first().toString()));
        }
        QVERIFY2(asked.contains("loaders=[\"datapack\"]"), asked);
        QCOMPARE(tree(saves), QStringList({ "Other/datapacks/dp.zip", "W/datapacks/dp.zip", "W/level.dat" }));
        QTRY_COMPARE(c->count(), 1);
        QVERIFY(!Content::installedProjects(id).contains("DP") && Content::installedProjects(id, "W").contains("DP"));
        c->setEnabled("dp.zip", false);
        QVERIFY(QFileInfo::exists(saves + "Other/datapacks/dp.zip.disabled"));
        c->setWorld("../../x");
        QCOMPARE(c->world(), QString("Other"));
        c->setKind("mod");
        m_net.handlers.remove("/api.modrinth.com/v2/project/DP/version");
    }

    void logTools()
    {
        GameLog l;
        LogView v;
        v.setLog(&l);
        l.feed("[1] [main/INFO]: Hello there\n[1] [main/WARN]: careful there\n[1] [main/ERROR]: broken\n\tat a.b.C\n");
        QCOMPARE(v.count(), 4);
        v.setLevel("error");
        QCOMPARE(v.count(), 2);
        v.setLevel("warn");
        QCOMPARE(v.count(), 3);
        v.setWords("THERE care");
        QCOMPARE(v.count(), 1);
        l.feed("[1] [main/ERROR]: careless there\n");
        QCOMPARE(v.count(), 2);

        // On disk
        const QString id = "to-share", game = m_core->instances()->find(id)->gameDir();
        Util::writeFile(game + "/logs/2026-01-01-1.log.gz", gz("[1] [main/INFO]: from before\n"));
        QCOMPARE(m_core->logFiles(id).size(), 2);
        GameLog *old = m_core->openLog(id, "logs/2026-01-01-1.log.gz");
        QCOMPARE(old->text(), QString("[1] [main/INFO]: from before\n"));
        QCOMPARE(m_core->openLog(id, "../../../../etc/passwd"), m_core->log(id));

        // Shared
        old->note("in " + QDir::homePath() + "/x");
        QByteArray sent;
        m_net.handlers["/api.mclo.gs/1/log"] = [&](const QByteArray &, const QByteArray &b) { sent = b; return StandIn::Answer{ 200, StandIn::json({ { "success", true }, { "id", "abc" }, { "url", "https://mclo.gs/abc" } }) }; };
        m_core->shareLog(old);
        QTRY_COMPARE(m_core->sharedLog().value("url").toString(), QString("https://mclo.gs/abc"));
        const QString text = QJsonDocument::fromJson(sent).object().value("content").toString();
        QVERIFY(text.contains("from before") && text.contains("in /home/user/x") && !text.contains(QDir::homePath()));
        m_net.handlers["/api.mclo.gs/1/log"] = [&](const QByteArray &, const QByteArray &) { return StandIn::Answer{ 200, StandIn::json({ { "success", false }, { "error", "Too long" } }) }; };
        m_core->shareLog(old);
        QTRY_COMPARE(m_core->sharedLog().value("error").toString(), QString("Too long"));
        m_net.handlers.remove("/api.mclo.gs/1/log");
    }

    void discord()
    {
        QCOMPARE(Discord::place("[12:00:00] [Render thread/INFO]: Connecting to play.example.net, 25565"), QString("multi:play.example.net"));
        QCOMPARE(Discord::place("[12:00:00] [Render thread/INFO] [net.minecraft.x/]: Connecting to play.example.net., 25565"), QString("multi:play.example.net."));
        QCOMPARE(Discord::place("[12:00:00] [Server thread/INFO]: Starting integrated minecraft server version 26.3"), QString("single"));
        QVERIFY(Discord::place("[12:00:00] [Render thread/INFO]: [System] [CHAT] <x> hi]: Connecting to evil.example.net, 1").isEmpty());
        QVERIFY(Discord::place("Connecting to a.b, 1").isEmpty());
        for (const char *h : { "192.168.1.4", "localhost", "::1", "pc.local", "10.0.0.1." }) QVERIFY2(Discord::isAddress(h), h);
        QVERIFY(!Discord::isAddress("play.example.net"));

        // Two programs: one as itself, one in a Flatpak
        const QString run = m_dir.path() + "/run";
        qputenv("XDG_RUNTIME_DIR", run.toUtf8());
        QDir().mkpath(run + "/app/com.example.App");
        struct Fake { QLocalServer server; QByteArray rest; QList<O> said; QLocalSocket *s = nullptr; } fakes[2];
        int n = 0;
        for (Fake &f : fakes) {
            QVERIFY(f.server.listen(run + (n++ ? "/app/com.example.App/discord-ipc-1" : "/discord-ipc-0")));
            connect(&f.server, &QLocalServer::newConnection, &f.server, [&f] {
                f.s = f.server.nextPendingConnection();
                connect(f.s, &QLocalSocket::readyRead, &f.server, [&f] {
                    f.rest += f.s->readAll();
                    while (f.rest.size() >= 8) {
                        const int op = qFromLittleEndian<qint32>(f.rest.constData()), size = qFromLittleEndian<qint32>(f.rest.constData() + 4);
                        if (f.rest.size() < 8 + size) return;
                        const O o = QJsonDocument::fromJson(f.rest.mid(8, size)).object();
                        f.rest.remove(0, 8 + size);
                        f.said << o;
                        if (op == 0) f.s->write(Discord::frame(1, { { "cmd", "DISPATCH" }, { "evt", "READY" } }));
                    }
                });
            });
        }
        auto now = [&](int i) { return fakes[i].said.last().value("args").toObject().value("activity").toObject(); };
        const QString id = "to-share", game = m_core->instances()->find(id)->gameDir();
        Util::writeFile(game + "/slow", "");
        m_core->play(id);
        waitFor(id, "running");
        QTRY_COMPARE(fakes[0].said.size(), 2);
        QTRY_COMPARE(fakes[1].said.size(), 2);
        QCOMPARE(fakes[0].said.first().value("client_id").toString(), QString("1587912485996855521"));
        QCOMPARE(now(1).value("details").toString(), QString("Minecraft 26.3, Fabric"));
        QCOMPARE(now(1).value("state").toString(), QString("In the menus"));
        QVERIFY(qAbs(now(0).value("timestamps").toObject().value("start").toInteger() - QDateTime::currentSecsSinceEpoch()) < 10);
        m_core->log(id)->feed("[1] [Render thread/INFO]: Connecting to play.example.net, 25565\n");
        QTRY_COMPARE(now(0).value("state").toString(), QString("On a server"));
        m_core->setDiscordServer(true);
        QTRY_COMPARE(now(0).value("state").toString(), QString("On play.example.net"));
        m_core->log(id)->feed("[1] [Render thread/INFO]: Connecting to 84.12.3.4, 25565\n");
        QTRY_COMPARE(now(0).value("state").toString(), QString("On a server"));
        for (const O &o : std::as_const(fakes[0].said)) QVERIFY(!QJsonDocument(o).toJson().contains("84.12") && !QJsonDocument(o).toJson().contains("To share"));
        // A modpack: its name and picture
        m_net.files["/api.modrinth.com/v2/project/PK"] = StandIn::json({ { "title", "Big Pack" }, { "icon_url", "https://cdn.modrinth.com/p.webp" } });
        Instance i = *m_core->instances()->find(id);
        i.pack = "PK";
        m_core->instances()->set(i);
        m_core->log(id)->feed("[1] [Server thread/INFO]: Starting integrated minecraft server version 26.3\n");
        QTRY_COMPARE(now(1).value("details").toString(), QString("Big Pack"));
        QCOMPARE(now(1).value("state").toString(), QString("Playing alone"));
        QCOMPARE(now(1).value("assets").toObject().value("large_image").toString(), QString("https://cdn.modrinth.com/p.webp"));
        QFile::remove(game + "/slow");
        m_core->stop(id);
        waitFor(id, "idle");
        QTRY_VERIFY(!fakes[1].said.last().value("args").toObject().contains("activity")); // gone again
        QTRY_COMPARE(fakes[0].s->state(), QLocalSocket::UnconnectedState);
        const int before = int(fakes[0].said.size());
        m_core->setDiscordOn(false);
        playToEnd(id);
        QTest::qWait(100);
        QCOMPARE(fakes[0].said.size(), before);
        m_core->setDiscordOn(true);
        qputenv("XDG_RUNTIME_DIR", (m_dir.path() + "/none").toUtf8());
    }

    void lessWork()
    {
        // A few files out of a zip, the short way and, for an odd one, the long way: the same
        const QByteArray big(300000, 'a'), z = zip({ { "a/one.txt", "1" }, { "big.txt", big }, { "x/b.class", "b" }, { "empty", "" } });
        const QString file = m_dir.path() + "/pick.zip";
        const QStringList names{ "a/one.txt", "big.txt", "empty", "not there" };
        for (const QByteArray &d : { z, QByteArray("something in front ") + z }) {
            Util::writeFile(file, d);
            const auto got = Util::readZip(file, names);
            QCOMPARE(got.value("a/one.txt"), QByteArray("1"));
            QVERIFY(got.value("big.txt") == big);
            QVERIFY(got.contains("empty") && got.size() == 3);
        }
        for (const QByteArray &d : { QByteArray(), QByteArray("PK\5\6"), z.left(z.size() / 2), QByteArray(z).replace("PK\1\2", "PK\1\3") }) {
            Util::writeFile(file, d);
            Util::readZip(file, names); // whatever it finds, without falling over
        }

        // Files Modrinth doesn't know are asked about once, not at every start
        const QString id = "to-share", mods = m_core->instances()->find(id)->gameDir() + "/mods/";
        int times = 0;
        m_net.handlers["/api.modrinth.com/v2/version_files"] = [&](const QByteArray &, const QByteArray &) { ++times; return StandIn::Answer{ 200, "{}" }; };
        QFile::remove(Util::path("instances/" + id + "/asked.json"));
        auto open = [&] {
            QNetworkAccessManager net;
            Content c(&net, m_core->instances());
            c.setInstance(id);
            const bool there = QTest::qWaitFor([&] { return c.count() > 0; });
            QTest::qWait(400);
            return there;
        };
        QVERIFY(open());
        QCOMPARE(times, 1);
        QVERIFY(open());
        QCOMPARE(times, 1);
        Util::writeFile(mods + "own.jar", jar("another"));
        QVERIFY(open());
        QCOMPARE(times, 2);
        m_net.handlers.remove("/api.modrinth.com/v2/version_files");

        // How big worlds are is only added up once someone looks
        Worlds *w = m_core->worlds();
        w->setSizes(false);
        w->setInstance({});
        w->setInstance(id);
        QTRY_VERIFY(w->count() > 0);
        QTest::qWait(100);
        const int size = Qt::UserRole + 6;
        QCOMPARE(w->data(w->index(0), size).toString(), QString());
        w->setSizes(true);
        QTRY_VERIFY(!w->data(w->index(0), size).toString().isEmpty());
        w->refresh();
        QVERIFY(QTest::qWaitFor([&] { return !w->busy(); }));
        QVERIFY(!w->data(w->index(0), size).toString().isEmpty());
        w->setSizes(false);
    }

    void ownJava()
    {
        // As in the Nix store: the program is a link to where the release file is. The last one has none, and is asked.
        const QString d = m_dir.path() + "/jdks/";
        QByteArray all;
        for (const auto &[name, version] : { std::pair("a", "1.8.0_472"), { "b", "17.0.17" }, { "c", "25.0.1" } }) {
            Util::writeFile(d + name + "/lib/openjdk/release", QByteArray("IMPLEMENTOR=\"N/A\"\nJAVA_VERSION=\"") + version + "\"\n");
            Util::writeFile(d + name + "/lib/openjdk/bin/java", script());
            QFile::setPermissions(d + name + "/lib/openjdk/bin/java", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QVERIFY(QFile::link(d + name + "/lib/openjdk/bin", d + name + "/bin"));
            all += (d + name + "/bin/java:").toUtf8();
        }
        Util::writeFile(d + "d/java", "#!/bin/sh\necho 'openjdk version \"21.0.9\" 2025-10-21' >&2\n");
        QFile::setPermissions(d + "d/java", QFile::ReadOwner | QFile::ExeOwner);
        qputenv("LOUHOS_JAVA_PATHS", all + (d + "d/java:/nowhere/java").toUtf8());
        QCOMPARE(Java::pick(8), d + "a/bin/java");
        QCOMPARE(Java::pick(16), d + "b/bin/java");
        QCOMPARE(Java::pick(21), d + "d/java");
        QCOMPARE(Java::pick(25), d + "c/bin/java");
        QCOMPARE(Java::pick(26), QString());

        // Used for the game, which gets the libraries. Louhos itself doesn't.
        qputenv("LOUHOS_LIBRARY_PATH", "/given/lib");
        qputenv("LD_LIBRARY_PATH", "/mine");
        const QString w = d + "wrap";
        Util::writeFile(w, "#!/bin/sh\necho \"libs:$LD_LIBRARY_PATH java:$1\"\nexec \"$@\"\n");
        QFile::setPermissions(w, QFile::ReadOwner | QFile::ExeOwner);
        m_core->instances()->update("survival-world", { { "wrapper", w } });
        playToEnd("survival-world");
        QVERIFY(lines("survival-world").contains("libs:/given/lib:/mine java:" + d + "c/bin/java"));
        qunsetenv("LOUHOS_LIBRARY_PATH");
        qunsetenv("LD_LIBRARY_PATH");
        qunsetenv("LOUHOS_JAVA_PATHS");
        QCOMPARE(Java::environment().value("LD_LIBRARY_PATH"), QString());
        m_core->instances()->update("survival-world", { { "wrapper", "" } });

        const QString root = m_dir.path() + "/root";
        QVERIFY(Java::othersStart(root));
        Util::writeFile(root + "/etc/NIXOS", "");
        QVERIFY(!Java::othersStart(root));
        Util::writeFile(root + "/run/current-system/sw/share/nix-ld/lib/ld.so", "");
        QVERIFY(Java::othersStart(root));
    }

    // What's left has to be enough for withoutNetwork, right after this
    void cleaningUp()
    {
        auto put = [](const QString &f) { Util::writeFile(Util::path(f), QByteArray(20000, 'x')); return Util::path(f); };
        const QStringList spare{ put("versions/1.0/1.0.jar"), put("loaders/fabric/1.0-0.1/version.json"), put("java/jre-gone/bin/java"), put("java/jre-gone.json"), put("libraries/gone/1/gone-1.jar"),
                                 put("assets/objects/ab/abcdef0123456789abcdef0123456789abcdef01"), put("assets/indexes/gone.json"), put("assets/virtual/gone/x.ogg") };
        const QString own = put("instances/survival-world/minecraft/logs/latest.log"), log = put("instances/survival-world/minecraft/logs/2026-01-01-1.log.gz"),
                      world = put("instances/survival-world/minecraft/saves/Mine/level.dat");
        QVERIFY(QDir(Util::path("instances/twice/.history")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() > 0);
        const QStringList before = tree(Util::path("instances"));
        Storage *s = m_core->storage();
        s->scan();
        QTRY_VERIFY(!s->busy());
        QVERIFY(s->total() > 0 && s->free() > 0 && s->instances().size() == m_core->instances()->count());
        QVERIFY2(s->spare().value("downloads").toDouble() >= 160000 && s->spare().value("logs").toDouble() >= 20000, qPrintable(QString::number(s->spare().value("downloads").toDouble())));
        QCOMPARE(s->instances().first().toMap().value("name").toString().isEmpty(), false);

        QSignalSpy msg(m_core, &Core::message);
        s->clean({ "downloads" });
        QVERIFY(s->cleaning());
        m_core->play("survival-world"); // not now
        QCOMPARE(msg.size(), 1);
        QTRY_VERIFY(!s->busy());
        for (const QString &f : spare) QVERIFY2(!QFileInfo::exists(f), qPrintable(f));
        QVERIFY(!QFileInfo::exists(Util::path("libraries/gone")) && QFileInfo::exists(Util::path("versions/list.json")));
        QCOMPARE(tree(Util::path("instances")), before); // nobody's own files
        QCOMPARE(s->spare().value("downloads").toDouble(), 0.0);

        s->clean({ "logs", "undo" });
        QTRY_VERIFY(!s->busy());
        QVERIFY(!QFileInfo::exists(log) && QFileInfo::exists(own) && QFileInfo::exists(world));
        QVERIFY(!QFileInfo::exists(Util::path("instances/twice/.history")));
        // A version file that can't be read: nothing it may need is touched
        put("libraries/gone/1/gone-1.jar");
        Util::writeFile(Util::path("versions/broken/broken.json"), "{");
        QVERIFY(Storage::unusedDownloads({ { "26.3", "", "" } }).contains(Util::path("libraries/gone/1/gone-1.jar")));
        QVERIFY(!Storage::unusedDownloads({ { "26.3", "", "" }, { "broken", "", "" } }).contains(Util::path("libraries/gone/1/gone-1.jar")));
    }

    void withoutNetwork()
    {
        m_net.close();
        for (QTcpSocket *s : m_net.findChildren<QTcpSocket *>()) s->abort();
        Core fresh(nullptr); // a new start of the app
        m_core = &fresh;
        QCOMPARE(fresh.versions()->count(), 2); // from the copy on disk
        QVERIFY(fresh.instances()->find("survival-world"));
        QSignalSpy msg(&fresh, &Core::message);
        playToEnd("survival-world");
        QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        QVERIFY(lines("survival-world").contains("arg:--demo"));
        for (const char *id : { "pack-title", "modded", "neo", "old-forge" }) { // mod loaders too
            playToEnd(id);
            QVERIFY2(msg.isEmpty(), msg.isEmpty() ? "" : qPrintable(msg.first().first().toString()));
        }
    }
};

QTEST_MAIN(Tst)
#include "tst_louhos.moc"
