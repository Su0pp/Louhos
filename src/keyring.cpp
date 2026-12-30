#ifdef LOUHOS_HAVE_SECRET
#include <libsecret/secret.h> // before Qt: both use the word "signals"
#endif
#include "keyring.h"
#include "util.h"
#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QThreadPool>

namespace {
QThreadPool *pool() // one thread: writes happen in the order they were asked for
{
    static QThreadPool *p = [] { auto *t = new QThreadPool(qApp); t->setMaxThreadCount(1); return t; }();
    return p;
}

QString filePath(const QString &key) { return Util::path(QStringLiteral("accounts/") + key + QStringLiteral(".secret")); }

#ifdef LOUHOS_HAVE_SECRET
const SecretSchema *schema()
{
    static const SecretSchema s = { "io.github.su0pp.louhos", SECRET_SCHEMA_NONE,
                                    { { "account", SECRET_SCHEMA_ATTRIBUTE_STRING }, { nullptr, SecretSchemaAttributeType(0) } },
                                    0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
    return &s;
}
bool useKeyring() { return qEnvironmentVariableIsEmpty("LOUHOS_NO_KEYRING"); }
#endif

}

void Keyring::save(const QString &key, const QString &secret)
{
    pool()->start([key, secret] {
#ifdef LOUHOS_HAVE_SECRET
        if (useKeyring()) {
            GError *e = nullptr;
            const bool ok = secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, "Louhos: Minecraft sign-in",
                                                       secret.toUtf8().constData(), nullptr, &e,
                                                       "account", key.toUtf8().constData(), nullptr);
            if (e) g_error_free(e);
            if (ok) { QFile::remove(filePath(key)); return; }
        }
#endif
        const QString path = filePath(key);
        Util::writeFile(path, {});
        QFile f(path); // closed to others before anything is in it
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        if (f.open(QIODevice::WriteOnly)) f.write(secret.toUtf8());
    });
}

void Keyring::load(const QString &key, QObject *context, const std::function<void(const QString &)> &then)
{
    QPointer<QObject> c(context);
    pool()->start([key, c, then] {
        QString out;
        QFile f(filePath(key));
        if (f.open(QIODevice::ReadOnly)) out = QString::fromUtf8(f.readAll());
#ifdef LOUHOS_HAVE_SECRET
        if (out.isEmpty() && useKeyring()) {
            GError *e = nullptr;
            gchar *s = secret_password_lookup_sync(schema(), nullptr, &e, "account", key.toUtf8().constData(), nullptr);
            if (s) { out = QString::fromUtf8(s); secret_password_free(s); }
            if (e) g_error_free(e);
        }
#endif
        QMetaObject::invokeMethod(qApp, [c, then, out] { if (c) then(out); }, Qt::QueuedConnection);
    });
}

void Keyring::remove(const QString &key)
{
    pool()->start([key] {
        QFile::remove(filePath(key));
#ifdef LOUHOS_HAVE_SECRET
        if (useKeyring()) secret_password_clear_sync(schema(), nullptr, nullptr, "account", key.toUtf8().constData(), nullptr);
#endif
    });
}
