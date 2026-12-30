#include "filepicker.h"
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRandomGenerator>
#include <QUrl>

struct PickRule { uint kind = 0; QString glob; };
struct PickFilter { QString name; QList<PickRule> rules; };
Q_DECLARE_METATYPE(PickRule)
Q_DECLARE_METATYPE(PickFilter)
QDBusArgument &operator<<(QDBusArgument &a, const PickRule &r) { a.beginStructure(); a << r.kind << r.glob; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, PickRule &r) { a.beginStructure(); a >> r.kind >> r.glob; a.endStructure(); return a; }
QDBusArgument &operator<<(QDBusArgument &a, const PickFilter &f) { a.beginStructure(); a << f.name << f.rules; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, PickFilter &f) { a.beginStructure(); a >> f.name >> f.rules; a.endStructure(); return a; }

void FilePicker::open(const QString &title, bool folder, const QString &filterName, const QStringList &globs,
                      const std::function<void(const QString &)> &then, const std::function<void()> &unavailable)
{
    qDBusRegisterMetaType<PickRule>();
    qDBusRegisterMetaType<QList<PickRule>>();
    qDBusRegisterMetaType<PickFilter>();
    qDBusRegisterMetaType<QList<PickFilter>>();
    QVariantMap options;
    if (folder) options.insert(QStringLiteral("directory"), true);
    if (!globs.isEmpty()) {
        PickFilter f{ filterName, {} };
        for (const QString &g : globs) f.rules << PickRule{ 0, g };
        options.insert(QStringLiteral("filters"), QVariant::fromValue(QList<PickFilter>{ f }));
    }
    ask("OpenFile", title, options, then, unavailable);
}

void FilePicker::save(const QString &title, const QString &name, const std::function<void(const QString &)> &then, const std::function<void()> &unavailable)
{
    ask("SaveFile", title, { { "current_name", name } }, then, unavailable);
}

void FilePicker::ask(const char *method, const QString &title, QVariantMap options, const std::function<void(const QString &)> &then, const std::function<void()> &unavailable)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) { unavailable(); return; }

    auto *p = new FilePicker(qApp);
    p->m_then = then;
    const QString token = QStringLiteral("louhos%1").arg(QRandomGenerator::global()->generate());
    const QString me = bus.baseService().mid(1).replace(u'.', u'_');
    const QString service = QStringLiteral("org.freedesktop.portal.Desktop");
    bus.connect(service, QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(me, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), p, SLOT(response(uint, QVariantMap)));
    options.insert(QStringLiteral("handle_token"), token);
    options.insert(QStringLiteral("modal"), true);
    QDBusMessage m = QDBusMessage::createMethodCall(service, QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QLatin1String(method));
    m << QString() << title << options;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), p);
    connect(w, &QDBusPendingCallWatcher::finished, p, [p, w, unavailable] {
        if (w->isError()) { unavailable(); p->deleteLater(); }
    });
}

void FilePicker::response(uint code, const QVariantMap &results)
{
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (code == 0 && !uris.isEmpty()) m_then(QUrl(uris.first()).toLocalFile());
    deleteLater();
}
