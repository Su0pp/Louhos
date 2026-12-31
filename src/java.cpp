#include "java.h"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>

QStringList Java::given() { return qEnvironmentVariable("LOUHOS_JAVA_PATHS").split(u':', Qt::SkipEmptyParts); }

int Java::major(const QString &java)
{
    static QHash<QString, int> known;
    const QString real = QFileInfo(java).canonicalFilePath();
    if (real.isEmpty()) return 0;
    if (const auto it = known.constFind(real); it != known.cend()) return *it;
    static const QRegularExpression version(QStringLiteral("(?:JAVA_VERSION=|version )\"(?:1\\.)?(\\d+)"));
    int found = 0;
    // Written next to it: bin/java and release, or jre/bin/java in Java 8.
    for (const char *up : { "/../release", "/../../release" })
        if (QFile f(QFileInfo(real).path() + QLatin1String(up)); !found && f.open(QIODevice::ReadOnly))
            found = version.match(QString::fromUtf8(f.read(65536))).captured(1).toInt();
    if (!found) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(real, { QStringLiteral("-version") });
        if (p.waitForFinished(5000)) found = version.match(QString::fromUtf8(p.readAll())).captured(1).toInt();
        else p.kill();
    }
    known.insert(real, found);
    return found;
}

QString Java::pick(int wanted)
{
    QString best;
    int close = 0;
    for (const QString &j : given()) {
        const int m = major(j);
        if (m == wanted) return j;
        if (wanted > 8 && m > wanted && (!close || m < close)) { best = j; close = m; }
    }
    return best;
}

bool Java::othersStart(const QString &root)
{
    if (!QFileInfo::exists(root + QStringLiteral("/etc/NIXOS"))) return true;
    // nix-ld makes them start. Without it, there's only a program there that says they can't.
    return (root.isEmpty() && qEnvironmentVariableIsSet("NIX_LD")) || QFileInfo::exists(root + QStringLiteral("/run/current-system/sw/share/nix-ld/lib/ld.so"));
}

QProcessEnvironment Java::environment()
{
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    const QString libs = e.value(QStringLiteral("LOUHOS_LIBRARY_PATH")), have = e.value(QStringLiteral("LD_LIBRARY_PATH"));
    if (!libs.isEmpty()) e.insert(QStringLiteral("LD_LIBRARY_PATH"), have.isEmpty() ? libs : libs + u':' + have);
    return e;
}
