#pragma once
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

// Java that came with the system's package of Louhos, as on NixOS, where programs made for other
// Linux systems don't start and Mojang's Java is one of them. The package sets:
//   LOUHOS_JAVA_PATHS    java programs, separated by colons
//   LOUHOS_LIBRARY_PATH  folders with the libraries Minecraft opens (graphics, sound, windows)
namespace Java {
QStringList given();
int major(const QString &java); // 21; 0 if it can't tell
// The one for a version that asks for this Java: the same, or else the closest newer one. Java 8 has no stand-in.
QString pick(int wanted);
// Whether Mojang's Java would start here. root: for tests.
bool othersStart(const QString &root = {});
QProcessEnvironment environment(); // for the game
}
