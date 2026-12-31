#pragma once
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVector>

// Programs that help while playing, and the graphics card Minecraft uses.
namespace Speed {
struct Card {
    QString slot;   // 0000:01:00.0, which stays the same as long as the card does
    QString name, driver;
};
QVector<Card> cards(const QString &sys = qEnvironmentVariable("LOUHOS_TEST_SYS", QStringLiteral("/sys")), const QStringList &names = {}); // both for tests
bool installed(const QString &program);
// In front of Java. Leaves out what the instance's own wrapper command starts already.
QStringList wrap(const QStringList &own, bool gameMode, bool mangoHud);
void use(const Card &card, const QVector<Card> &all, QProcessEnvironment &e);
}
