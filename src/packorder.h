#pragma once
#include <QString>
#include <QStringList>

// Which resource packs an instance has on, and in what order, as in Minecraft's own menu. Kept in its options.txt.
namespace PackOrder {
bool can(const QString &version);                    // since 1.6. Before that there was one texture pack at a time
QStringList on(const QString &gameDir);              // file names, the one on top first
bool set(const QString &gameDir, const QString &version, const QString &file, bool on); // goes on top
bool move(const QString &gameDir, const QString &file, bool up);
void rename(const QString &gameDir, const QString &file, const QString &to); // an update has another file name
int format(const QString &version);                  // what this Minecraft version asks of packs. 0: can't tell
// Minecraft switches off a pack made for another version, unless it was told that's fine.
void settle(const QString &gameDir, const QString &version);
}
