#pragma once
#include <QDateTime>
#include <QString>
#include <QStringList>

// Game settings several instances have in common: controls, video and sound, the server list. They're copied in
// before a game starts and back out after it. Links wouldn't do: Minecraft replaces some of these files, and
// different versions don't write the same options.
namespace Shared {
inline constexpr const char *Parts[] = { "controls", "video", "servers" };
QStringList parts(const QString &list); // "controls,servers"
void bring(const QString &instance, const QString &version, const QStringList &parts);
// Only what the game wrote since then.
void keep(const QString &instance, const QString &version, const QStringList &parts, const QDateTime &since);
// For a part nobody shared yet: starts with this instance's.
void seed(const QString &instance, const QString &version, const QString &part);
QString partOf(const QString &option); // empty: each instance has its own
bool oldKeys(const QString &version);  // up to 1.12.2 keys are numbers, afterwards names
}
