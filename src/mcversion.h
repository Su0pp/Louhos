#pragma once
#include "util.h"
#include <QHash>
#include <QJsonArray>
#include <QStringList>

// Reading Mojang's version files: which libraries this machine needs, and the command line.
namespace McVersion {

using Features = QHash<QString, bool>;

// org.example:thing:1.0[:classifier][@ext] -> org/example/thing/1.0/thing-1.0[-classifier].jar
QString mavenPath(const QString &name);
// A mod loader's version file on top of the Minecraft version it's for.
QJsonObject merged(const QJsonObject &game, const QJsonObject &loader);

bool allowed(const QJsonArray &rules, const Features &features = {});

struct Native {
    QString jar;
    QStringList exclude;
};
struct Libraries {
    QVector<FileTask> files;
    QStringList classpath; // without the game itself
    QVector<Native> natives; // old versions: jars whose .so files are unpacked
    QString error;
};
Libraries libraries(const QJsonObject &version, const QString &root);

struct Launch {
    QString gameDir, assetsRoot, legacyAssets, nativesDir, librariesDir;
    QStringList classpath;
    QString playerName, uuid, accessToken, clientId, xuid, userType = QStringLiteral("msa");
    bool demo = false;
    QString world, quickPlayLog; // a world to open right away (1.20 and newer)
    QString server;              // or a server to join, as host or host:port
    int width = 0, height = 0; // 0 = the game's own
    int memoryMb = 2048;
    QStringList javaArgs; // the instance's own
    QString logArg;       // from the version's logging section, filled in
};
// Everything after the java binary.
QStringList arguments(const QJsonObject &version, const Launch &l);

// Splits like a shell does for quotes and backslashes, nothing else.
QStringList splitCommand(const QString &s, bool *ok = nullptr);
}
