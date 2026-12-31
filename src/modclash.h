#pragma once
#include "content.h"
#include <QString>
#include <QVector>

// Mods that say they don't work with another one that's there too.
namespace ModClash {
struct Clash { int one = 0, other = 0; bool hard = true; }; // one says it about the other. hard: the loader won't start
// Fabric's way (">=1.0 <2.0", "1.2.x", "~1.2", "^1") or Maven's ("[1.0,2.0)").
bool matches(const QString &range, const QString &version, bool maven);
QVector<Clash> find(const QVector<Content::Item> &mods); // only among those that are on
QVector<Content::Item> read(const QString &modsDir);     // any thread
}
