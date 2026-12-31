#pragma once
#include "accounts.h"
#include <QAbstractListModel>
#include <QNetworkReply>
#include <QVariantMap>
#include <qqmlregistration.h>

class QHttpMultiPart;

// The skins kept on this computer, and the skin and cape the account wears.
class Skins : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.skins")
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool known READ known NOTIFY changed)          // what the account wears has been loaded
    Q_PROPERTY(QString worn READ worn NOTIFY changed)         // file of the skin that's on
    Q_PROPERTY(bool wornSlim READ wornSlim NOTIFY changed)
    Q_PROPERTY(QVariantList capes READ capes NOTIFY changed)  // { id, name, file, on }: only what the account owns
    Q_PROPERTY(QString cape READ cape NOTIFY changed)         // file of the one that's on
public:
    Skins(QNetworkAccessManager *net, Accounts *accounts, QObject *parent = nullptr);
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_list.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { Qt::UserRole, "file" }, { Qt::UserRole + 1, "name" }, { Qt::UserRole + 2, "slim" }, { Qt::UserRole + 3, "on" } }; }
    int count() const { return int(m_list.size()); }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    bool known() const { return m_known; }
    QString worn() const { return m_worn; }
    bool wornSlim() const { return m_wornSlim; }
    QVariantList capes() const { return m_capes; }
    QString cape() const;

    Q_INVOKABLE void look(bool again = false); // asks Minecraft what the account wears
    Q_INVOKABLE void pickFile();
    Q_INVOKABLE void add(const QList<QUrl> &files);
    Q_INVOKABLE void rename(const QString &file, const QString &name);
    Q_INVOKABLE void setSlim(const QString &file, bool slim);
    Q_INVOKABLE void remove(const QString &file);
    Q_INVOKABLE void wear(const QString &file);
    Q_INVOKABLE void wearCape(const QString &id); // empty: none

signals:
    void changed();
    void added(const QString &file);
    void message(const QString &text, bool error);

private:
    struct Skin { QString file, name; bool slim = false; QString texture; }; // texture: its address at Minecraft, once worn
    QString keep(const QByteArray &png, const QString &name, int slim); // slim -1: see for itself. Returns the file
    void saveList();
    int find(const QString &file) const;
    void tell();
    using Ask = std::function<QNetworkReply *(QNetworkRequest)>;
    void ask(const QString &path, const Ask &how, const QString &done);
    void profile(const QJsonObject &o);
    void fetch(const QString &url, const std::function<void(const QByteArray &)> &then);
    void setError(const QString &e) { m_error = e; m_busy = false; m_wearing.clear(); tell(); }

    QNetworkAccessManager *m_net;
    Accounts *m_accounts;
    QList<Skin> m_list;
    QVariantList m_capes;
    QString m_worn, m_error, m_wearing, m_for; // m_for: the account all this is about
    bool m_wornSlim = false, m_busy = false, m_known = false;
    int m_gen = 0;
};
