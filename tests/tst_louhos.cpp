#include "core.h"
#include "standin.h"
#include <QDirIterator>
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
            if (minecraftStatus != 200 || !b.contains("XBL3.0 x=hash;xbl")) return StandIn::Answer{ minecraftStatus == 200 ? 400 : minecraftStatus, "{}" };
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
        m_core->instances()->update(id, { { "width", 1280 }, { "height", 720 }, { "memoryMb", 3072 }, { "javaArgs", "-Dx='a b'" } });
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
        m_core->play(id); // not while it's being made
        QTRY_COMPARE(msg.size(), 1);
        QCOMPARE(msg.first().first().toString(), QString("Pack Title is ready to play."));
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
        Util::writeFile(one + "/instance.cfg", "[General]\nname=My \\\\ Modded\nOverrideMemory=true\nMaxMemAlloc=6144\nJvmArgs=-Dignored\nOverrideJavaArgs=false\ntotalTimePlayed=7200\nlastLaunchTime=1700000000000\n");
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
        QCOMPARE(tree(dir), QStringList({ "instance.json", "minecraft/mods/a.jar", "minecraft/saves/Big/level.dat" }));
        QVERIFY(!QFileInfo(dir + "/minecraft/saves/Big").isSymLink()); // its own copy of the world
        const QVariantMap got = m_core->instances()->get(id);
        QCOMPARE(got.value("memoryMb").toInt(), 6144);
        QCOMPARE(got.value("playSeconds").toInt(), 7200);
        QCOMPARE(got.value("javaArgs").toString(), QString());
        QVERIFY(p->found().at(0).toMap().value("imported").toBool());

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
        QTest::newRow("app not approved") << 403 << qint64(0) << "hasn't approved";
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

    void signOut()
    {
        m_core->accounts()->signOut("abc123");
        QCOMPARE(m_core->accounts()->count(), 0);
        QTRY_VERIFY(!QFileInfo::exists(Util::path("accounts/abc123.secret")));
    }

    // Last: from here on there's no network at all.
    void withoutNetwork()
    {
        m_net.close();
        for (QTcpSocket *s : m_net.findChildren<QTcpSocket *>()) s->abort();
        Core fresh; // a new start of the app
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
