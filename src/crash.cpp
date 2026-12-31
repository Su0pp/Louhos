#include "crash.h"
#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

static QString t(const char *s) { return QCoreApplication::translate("Crash", s); }
static QRegularExpression re(const char *p) { return QRegularExpression(QString::fromLatin1(p), QRegularExpression::MultilineOption); }

QVector<Crash::Finding> Crash::explain(const QString &log)
{
    QVector<Finding> out;
    QSet<QString> said;
    auto add = [&](const QString &title, const QString &text, const QString &action = {}) {
        if (said.contains(title) || out.size() >= 6) return;
        said.insert(title);
        out << Finding{ title, text, action };
    };

    // ---- Mods that need something. Fabric and Quilt first, then Forge and NeoForge.
    static const QRegularExpression fabric = re("^\\s*-? ?Mod '([^'\\n]+)' \\(([^)\\s]+)\\) \\S+ requires (.+?) of (?:mod )?(?:'([^'\\n]+)' \\(([^)\\s]+)\\)|(\\S+?)),? (?:which is missing|but only the wrong version is present)(?:: ([^!\\n]+))?");
    for (auto it = fabric.globalMatch(log); it.hasNext();) {
        const auto m = it.next();
        const QString id = m.captured(5).isEmpty() ? m.captured(6) : m.captured(5), name = m.captured(4).isEmpty() ? id : m.captured(4);
        if (id == QLatin1String("minecraft") || id == QLatin1String("java") || id == QLatin1String("fabricloader")) {
            add(t("%1 doesn't fit this instance").arg(m.captured(1)), t("It needs %1 of %2%3. Update the mod, or switch it off.")
                .arg(m.captured(3), id == QLatin1String("fabricloader") ? QStringLiteral("Fabric Loader") : id == QLatin1String("java") ? QStringLiteral("Java") : QStringLiteral("Minecraft"),
                     m.captured(7).isEmpty() ? QString() : t(", and you have %1").arg(m.captured(7))), QStringLiteral("disable:") + m.captured(2));
        } else if (m.captured(7).isEmpty()) {
            add(t("%1 is missing").arg(name), t("%1 needs it: %2.").arg(m.captured(1), m.captured(3)), QStringLiteral("search:") + name);
        } else {
            add(t("%1 is the wrong version").arg(name), t("%1 needs %2, and you have %3. See if there are updates in the Mods tab.").arg(m.captured(1), m.captured(3), m.captured(7)));
        }
    }
    static const QRegularExpression forge = re("Mod ID: '([^']+)', Requested by: '([^']+)', Expected range: '([^']+)', Actual version: '([^']+)'");
    for (auto it = forge.globalMatch(log); it.hasNext();) {
        const auto m = it.next();
        if (m.captured(4) == QLatin1String("[MISSING]")) add(t("%1 is missing").arg(m.captured(1)), t("%1 needs it, version %2.").arg(m.captured(2), m.captured(3)), QStringLiteral("search:") + m.captured(1));
        else if (m.captured(1) == QLatin1String("minecraft") || m.captured(1) == QLatin1String("neoforge") || m.captured(1) == QLatin1String("forge"))
            add(t("%1 doesn't fit this instance").arg(m.captured(2)), t("It needs %1 %2, and you have %3. Update the mod, or switch it off.").arg(m.captured(1), m.captured(3), m.captured(4)), QStringLiteral("disable:") + m.captured(2));
        else add(t("%1 is the wrong version").arg(m.captured(1)), t("%1 needs %2, and you have %3. See if there are updates in the Mods tab.").arg(m.captured(2), m.captured(3), m.captured(4)));
    }
    if (log.contains(QLatin1String("DuplicateModsFoundException")) || log.contains(QLatin1String("Found duplicate mods")) || log.contains(QLatin1String("Duplicate versions for mod ID")))
        add(t("A mod is there twice"), t("Look for two files of the same mod in the Mods tab, and remove the older one."));

    // ---- The computer
    if (log.contains(QLatin1String("java.lang.OutOfMemoryError")) || log.contains(QLatin1String("There is insufficient memory for the Java Runtime")))
        add(t("It ran out of memory"), t("Give this instance more. Around 4 GB is enough for a few mods, and 6 to 8 GB for a big modpack."), QStringLiteral("memory"));
    if (log.contains(QLatin1String("Could not reserve enough space for")) || log.contains(QLatin1String("Invalid maximum heap size")))
        add(t("It was given more memory than there is"), t("Lower the memory in this instance's settings."), QStringLiteral("memory"));
    if (log.contains(QLatin1String("LinuxDisplay.getAvailableDisplayModes")))
        add(t("xrandr isn't installed"), t("Minecraft 1.12 and older need it to list screens. On Arch: sudo pacman -S xorg-xrandr. Louhos' Nix package brings its own."));
    static const QRegularExpression so = re("(?:error while loading shared libraries: |UnsatisfiedLinkError: .*?)(lib[\\w.+-]+\\.so[.\\d]*): cannot open shared object file");
    if (const auto m = so.match(log); m.hasMatch())
        add(t("%1 isn't installed").arg(m.captured(1)), t("Something Minecraft or a mod uses needs this library from your system's packages. On NixOS, add it to the libraries of Louhos' package."));
    if (log.contains(QLatin1String("NixOS cannot run dynamically linked executables")) || log.contains(QLatin1String("Could not start dynamically linked executable")))
        add(t("This program isn't made for NixOS"), t("If you picked a Java yourself, use one from nixpkgs, or clear that setting so Louhos uses its own."), QStringLiteral("java"));
    if (log.contains(QLatin1String("GLFW error 65542")) || log.contains(QLatin1String("GLFW error 65543")) || log.contains(QLatin1String("Pixel format not accelerated"))
        || log.contains(QLatin1String("Failed to create the GLFW window")))
        add(t("The graphics driver couldn't open a window"), t("Restart if the driver was updated just now. On NVIDIA, the driver and the running kernel have to match."));
    static const QRegularExpression cls = re("UnsupportedClassVersionError: (\\S+).*?class file version (\\d+)");
    if (const auto m = cls.match(log); m.hasMatch())
        add(t("It needs a newer Java"), t("Something in it is made for Java %1. If you picked a Java for this instance yourself, clear that so Louhos uses the right one.").arg(m.captured(2).toInt() - 44), QStringLiteral("java"));
    if (log.contains(QLatin1String("zip END header not found")) || log.contains(QLatin1String("Invalid or corrupt jarfile")) || log.contains(QLatin1String("ZipException")))
        add(t("A file is damaged"), t("Check and repair fixes Minecraft's own files. If it's a mod, remove it and install it again."), QStringLiteral("repair"));
    if (log.contains(QLatin1String("No space left on device"))) add(t("The disk is full"), t("Make some room and start it again."));

    // ---- A mod that broke. Less certain, so it comes last.
    static const QStringList innocent{ QStringLiteral("minecraft"), QStringLiteral("java"), QStringLiteral("fabricloader"), QStringLiteral("forge"), QStringLiteral("neoforge"), QStringLiteral("quilt_loader") };
    static const QList<QRegularExpression> blames{ re("due to errors, provided by '([^']+)'"), re("Mixin apply for mod (\\S+) failed"), re("from mod (\\S+) failed injection check"),
                                                   re("mixins?\\.json(?::\\S+)? from mod (\\S+)\\S* .*(?:failed|FAILED)"), re("^\\s*Failure message: .*?\\(([a-z0-9_]+)\\) (?:encountered an error|has failed)") };
    for (const QRegularExpression &r : blames) {
        const auto m = r.match(log);
        if (m.hasMatch() && !innocent.contains(m.captured(1)))
            add(t("%1 may be the cause").arg(m.captured(1)), t("The error came up in this mod. Look for an update, or start once with it switched off to be sure."), QStringLiteral("disable:") + m.captured(1));
    }
    if (out.isEmpty()) {
        static const QRegularExpression desc = re("^Description: (.+)$"), cause = re("^Caused by: (.+)$");
        QString last;
        for (auto it = cause.globalMatch(log); it.hasNext();) last = it.next().captured(1);
        const QString what = desc.match(log).captured(1).trimmed();
        if (!what.isEmpty() || !last.isEmpty())
            add(t("Louhos doesn't know this one"), t("Minecraft says: %1").arg((what.isEmpty() || last.isEmpty() ? what + last : what + QStringLiteral(". ") + last).left(300)));
    }
    return out;
}
