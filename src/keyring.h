#pragma once
#include <QString>
#include <functional>

class QObject;

// The desktop's keyring (KeePassXC, GNOME Keyring, KWallet) through libsecret. Without one, a file
// only the user can read.
namespace Keyring {
void save(const QString &key, const QString &secret);
void load(const QString &key, QObject *context, const std::function<void(const QString &)> &then);
void remove(const QString &key);
}
