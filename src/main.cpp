#include "core.h"

#include <QGuiApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <cstdio>
#include <cstring>
#include <unistd.h>

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--version") || !std::strcmp(argv[i], "-v")) { std::printf("louhos %s\n", LOUHOS_VERSION); return 0; }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) { std::puts("Usage: louhos [--version]"); return 0; }
    }
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("louhos"));
    QGuiApplication::setApplicationName(QStringLiteral("louhos"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Louhos"));
    QGuiApplication::setDesktopFileName(QStringLiteral("louhos"));
    // Closing the window while a game runs only hides it, so the playtime is still counted. See Main.qml.
    QGuiApplication::setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("louhos"), QIcon(QStringLiteral(":/qt/qml/Louhos/data/icons/louhos.png"))));

    // One Louhos for each data folder: a second start brings the first one forward.
    const QString name = QStringLiteral("louhos-%1-%2").arg(getuid()).arg(qHash(Util::dataDir(), 0), 0, 16);
    QLocalSocket other;
    other.connectToServer(name);
    if (other.waitForConnected(300)) return 0;
    QLocalServer::removeServer(name);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(name);

    Core core;
    QObject::connect(&server, &QLocalServer::newConnection, &core, [&] {
        while (QLocalSocket *s = server.nextPendingConnection()) s->deleteLater();
        emit core.showWindow();
    });

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Louhos/Main.qml")));
    return app.exec();
}
