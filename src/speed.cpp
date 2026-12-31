#include "speed.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>

static QString word(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.read(64)).trimmed() : QString();
}

// "Navi 31 [Radeon RX 7900 XTX]" from the list of names every system has. Empty without one.
static QString nameOf(const QString &vendor, const QString &device, const QStringList &lists)
{
    for (const QString &l : lists) {
        QFile f(l);
        if (l.isEmpty() || !f.open(QIODevice::ReadOnly)) continue;
        bool here = false;
        while (!f.atEnd()) {
            const QByteArray line = f.readLine();
            if (line.startsWith('#') || line.trimmed().isEmpty()) continue;
            if (!line.startsWith('\t')) {
                if (here) break;
                here = line.startsWith(vendor.toLatin1() + ' ');
            } else if (here && line.startsWith('\t' + device.toLatin1() + ' ')) {
                const QString all = QString::fromUtf8(line.mid(5)).trimmed();
                const qsizetype a = all.indexOf(u'['), b = all.lastIndexOf(u']');
                return a >= 0 && b > a ? all.mid(a + 1, b - a - 1) : all;
            }
        }
    }
    return {};
}

QVector<Speed::Card> Speed::cards(const QString &sys, const QStringList &names)
{
    QStringList lists = names;
    if (lists.isEmpty()) lists = { qEnvironmentVariable("LOUHOS_PCI_IDS"), QStringLiteral("/usr/share/hwdata/pci.ids"), QStringLiteral("/usr/share/misc/pci.ids") };
    QVector<Card> out;
    const QString drm = sys + QStringLiteral("/class/drm/");
    for (const QString &n : QDir(drm).entryList({ QStringLiteral("card*") }, QDir::Dirs)) {
        if (n.contains(u'-')) continue; // a screen connected to one
        const QString dev = drm + n + QStringLiteral("/device"), slot = QFileInfo(QFileInfo(dev).canonicalFilePath()).fileName();
        if (slot.count(u':') != 2) continue; // not on the PCI bus
        const QString vendor = word(dev + QStringLiteral("/vendor")).mid(2), device = word(dev + QStringLiteral("/device")).mid(2);
        const QString maker = vendor == QLatin1String("10de") ? QStringLiteral("NVIDIA") : vendor == QLatin1String("1002") ? QStringLiteral("AMD") : vendor == QLatin1String("8086") ? QStringLiteral("Intel") : QString();
        const QString model = nameOf(vendor, device, lists);
        Card c{ slot, (maker + u' ' + (model.isEmpty() ? slot.section(u':', 1) : model)).trimmed(), QFileInfo(QFileInfo(dev + QStringLiteral("/driver")).canonicalFilePath()).fileName() };
        if (std::none_of(out.cbegin(), out.cend(), [&slot](const Card &x) { return x.slot == slot; })) out << c;
    }
    return out;
}

bool Speed::installed(const QString &program) { return !QStandardPaths::findExecutable(program).isEmpty(); }

QStringList Speed::wrap(const QStringList &own, bool gameMode, bool mangoHud)
{
    const auto has = [&own](const QString &p) { return std::any_of(own.cbegin(), own.cend(), [&p](const QString &a) { return QFileInfo(a).fileName() == p; }); };
    const QString gm = QStringLiteral("gamemoderun"), mh = QStringLiteral("mangohud");
    QStringList out;
    if (gameMode && !has(gm) && installed(gm)) out << gm;
    // Older versions only show up in OpenGL games like this one with --dlsym. Newer ones always do, and ignore it.
    if (mangoHud && !has(mh) && installed(mh)) out << mh << QStringLiteral("--dlsym");
    return out;
}

// Minecraft draws with OpenGL or Vulkan, on X11 or Wayland, so each of those has to be told.
void Speed::use(const Card &card, const QVector<Card> &all, QProcessEnvironment &e)
{
    const auto closed = [](const Card &c) { return c.driver == QLatin1String("nvidia"); }; // NVIDIA's own driver, not Mesa
    const bool nvidia = closed(card), mixed = std::any_of(all.cbegin(), all.cend(), [&](const Card &c) { return closed(c) != nvidia; });
    if (nvidia) {
        e.insert(QStringLiteral("__NV_PRIME_RENDER_OFFLOAD"), QStringLiteral("1"));
        e.insert(QStringLiteral("__VK_LAYER_NV_optimus"), QStringLiteral("NVIDIA_only"));
        e.insert(QStringLiteral("__GLX_VENDOR_LIBRARY_NAME"), QStringLiteral("nvidia"));
        e.remove(QStringLiteral("DRI_PRIME"));
    } else {
        QString tag = QStringLiteral("pci-") + card.slot;
        tag.replace(u':', u'_').replace(u'.', u'_');
        e.insert(QStringLiteral("DRI_PRIME"), tag + u'!'); // !: Vulkan sees only this one
        if (mixed) e.insert(QStringLiteral("__GLX_VENDOR_LIBRARY_NAME"), QStringLiteral("mesa"));
        e.remove(QStringLiteral("__NV_PRIME_RENDER_OFFLOAD"));
        e.remove(QStringLiteral("__VK_LAYER_NV_optimus"));
    }
    if (!mixed) return;
    const QString egl = nvidia ? QStringLiteral("10_nvidia.json") : QStringLiteral("50_mesa.json");
    for (const char *d : { "/usr/share/glvnd/egl_vendor.d/", "/run/opengl-driver/share/glvnd/egl_vendor.d/" })
        if (const QString f = QLatin1String(d) + egl; QFileInfo::exists(f)) { e.insert(QStringLiteral("__EGL_VENDOR_LIBRARY_FILENAMES"), f); break; }
}
