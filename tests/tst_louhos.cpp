#include "core.h"
#include "standin.h"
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
        return "#!/bin/sh\npwd\nfor a in \"$@\"; do echo \"arg:$a\"; done\n"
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
    }
};

QTEST_MAIN(Tst)
#include "tst_louhos.moc"
