#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

// Reads a log the way a person who has seen many would, and says what to do about it.
namespace Crash {
struct Finding {
    QString title, text;
    QString action; // memory, search:<what>, disable:<mod id>, java, repair, or nothing
};
QVector<Finding> explain(const QString &log);
}
