#include "core.h"
#include "pictures.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QNetworkDiskCache>
#include <QPalette>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickStyle>
#include <QStandardPaths>
#include <cstdio>
#include <cstring>
#include <unistd.h>

// Project pictures: kept on disk, and asked for with Louhos' name on it.
class Pictures : public QQmlNetworkAccessManagerFactory
{
    class Manager : public QNetworkAccessManager
    {
        using QNetworkAccessManager::QNetworkAccessManager;
        QNetworkReply *createRequest(Operation op, const QNetworkRequest &r, QIODevice *d) override
        {
            if (r.url().scheme() == QLatin1String("data")) return QNetworkAccessManager::createRequest(op, r, d); // it is the picture
            QNetworkRequest q = Util::request(r.url());
            q.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
            return QNetworkAccessManager::createRequest(op, q, d);
        }
    };
    QNetworkAccessManager *create(QObject *parent) override
    {
        auto *m = new Manager(parent);
        auto *cache = new QNetworkDiskCache(m);
        cache->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/pictures"));
        cache->setMaximumCacheSize(60 * 1024 * 1024);
        m->setCache(cache);
        return m;
    }
};

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--version") || !std::strcmp(argv[i], "-v")) { std::printf("louhos %s\n", LOUHOS_VERSION); return 0; }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::puts("Usage: louhos                      open Louhos\n"
                      "       louhos --launch INSTANCE    play an instance, by the name of its folder\n"
                      "       louhos --show INSTANCE      open an instance's page\n"
                      "       louhos --version");
            return 0;
        }
    }
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("louhos"));
    QGuiApplication::setApplicationName(QStringLiteral("louhos"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Louhos"));
    QGuiApplication::setDesktopFileName(QStringLiteral("louhos"));
    // Closing the window while a game runs only hides it, so the playtime is still counted. See Main.qml.
    QGuiApplication::setQuitOnLastWindowClosed(false);
    QPalette colours = app.palette(); // for links in changelogs, which don't listen to anything else
    colours.setColor(QPalette::Link, QColor(0x7a, 0xa2, 0xf7));
    app.setPalette(colours);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("louhos"), QIcon(QStringLiteral(":/qt/qml/Louhos/data/icons/louhos.png"))));

    // Fonts that came with the package, for systems without a common folder of them
    for (const QString &f : qEnvironmentVariable("LOUHOS_FONTS").split(u':', Qt::SkipEmptyParts)) QFontDatabase::addApplicationFont(f);

    // One Louhos for each data folder: a second start brings the first one forward.
    const QString name = QStringLiteral("louhos-%1-%2").arg(getuid()).arg(qHash(Util::dataDir(), 0), 0, 16);
    QLocalSocket other;
    other.connectToServer(name);
    const QStringList args = app.arguments().mid(1);
    if (other.waitForConnected(300)) {
        // The token lets the first one come forward on Wayland, where a window can't do that by itself.
        QStringList say = args.mid(0, 2);
        while (say.size() < 2) say << QString();
        say << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
        other.write(QJsonDocument(QJsonArray::fromStringList(say)).toJson(QJsonDocument::Compact) + '\n');
        other.waitForBytesWritten(1000);
        other.disconnectFromServer();
        return 0;
    }
    QLocalServer::removeServer(name);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(name);

    Core core(nullptr);
    core.expect(args);
    QObject::connect(&server, &QLocalServer::newConnection, &core, [&] {
        while (QLocalSocket *s = server.nextPendingConnection()) {
            QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            auto read = [s, &core] {
                if (!s->canReadLine()) return;
                QStringList said;
                for (const QJsonValue &v : QJsonDocument::fromJson(s->readLine(65536)).array()) said << v.toString();
                if (!said.value(2).isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", said.value(2).toUtf8());
                core.command(said.mid(0, said.value(0).isEmpty() ? 0 : 2), false);
            };
            QObject::connect(s, &QLocalSocket::readyRead, &core, read);
            read(); // may have come already
        }
    });

    Pictures pictures;
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&pictures);
    engine.addImageProvider(QStringLiteral("rounded"), new RoundedPictures);
    engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Louhos/Main.qml")));
    // Used up by the first window; a game started from here mustn't inherit it.
    core.command(args, true);
    return app.exec();
}
