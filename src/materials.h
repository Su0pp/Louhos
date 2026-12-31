#pragma once
#include <QMap>
#include <QObject>
#include <QVariantList>
#include <qqmlregistration.h>

class InstanceStore;

// What a schematic takes to build. What's been gathered is remembered for its contents, so also in a copy
// of the file: materials.json.
class Materials : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.materials")
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed) // { id, name, count, stack, done }, the most first
    Q_PROPERTY(int gathered READ gathered NOTIFY changed)
public:
    explicit Materials(InstanceStore *store, QObject *parent = nullptr) : QObject(parent), m_store(store) {}
    QString name() const { return m_name; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QVariantList rows() const { return m_rows; }
    int gathered() const;

    Q_INVOKABLE void look(const QString &instance, const QString &file);
    Q_INVOKABLE void close(); // forgets the list
    Q_INVOKABLE void setDone(const QString &id, bool done);
    Q_INVOKABLE void clear(); // nothing gathered
    Q_INVOKABLE QString text() const;

    using Counts = QMap<QString, qint64>;
    static Counts read(const QString &path, QString *error); // any thread
    static void item(const QString &block, const QMap<QString, QString> &state, qint64 times, Counts &into); // what to have for these blocks
    static int stack(const QString &item);
    static QString amount(qint64 count, int stack); // "2 boxes, 3 stacks and 5"

signals:
    void changed();

private:
    void keep();
    InstanceStore *m_store;
    QString m_name, m_error, m_key;
    QVariantList m_rows;
    bool m_busy = false;
    int m_gen = 0;
};
