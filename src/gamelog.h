#pragma once
#include <QAbstractListModel>
#include <QStringList>
#include <QVector>
#include <qqmlregistration.h>

// What the game prints. Mojang's log setup writes XML events; those become ordinary lines.
class GameLog : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.log()")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_lines.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { Qt::UserRole, "line" }, { Qt::UserRole + 1, "level" } }; }
    int count() const { return int(m_lines.size()); }

    void setSecret(const QString &s) { m_secret = s; } // never shown
    void feed(const QByteArray &data);
    void finish(); // whatever is left without a line end
    void note(const QString &text, const QString &level = QStringLiteral("info"));
    void clear();
    Q_INVOKABLE void copyAll() const;
    QString text() const;

signals:
    void countChanged();
    void printed(const QStringList &lines);

private:
    struct Line { QString text, level; };
    void take(const QString &line, QVector<Line> &out);
    void event(const QString &xml, QVector<Line> &out);
    void append(QVector<Line> lines);
    QVector<Line> m_lines;
    QByteArray m_rest;
    QString m_event, m_secret, m_level = QStringLiteral("info");
};
