#pragma once
#include "util.h"
#include <QFile>
#include <QList>

// Minecraft's options.txt: a name and a value on each line.
struct Options {
    QList<std::pair<QString, QString>> lines;
    bool read(const QString &file)
    {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return false;
        for (const QString &l : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const qsizetype c = l.indexOf(u':');
            if (c > 0) lines << std::pair(l.left(c), l.mid(c + 1).remove(u'\r'));
        }
        return true;
    }
    bool has(const QString &key) const { for (const auto &l : lines) if (l.first == key) return true; return false; }
    QString value(const QString &key) const { for (const auto &l : lines) if (l.first == key) return l.second; return {}; }
    bool set(const QString &key, const QString &value, bool add)
    {
        for (auto &l : lines)
            if (l.first == key) { const bool other = l.second != value; l.second = value; return other; }
        if (add) lines << std::pair(key, value);
        return add;
    }
    bool write(const QString &file) const
    {
        QString out;
        for (const auto &l : lines) out += l.first + u':' + l.second + u'\n';
        return Util::writeFile(file, out.toUtf8());
    }
};
