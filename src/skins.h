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
    // Capes from OptiFine and the like. Only shown here; they're changed at those places. Off until asked for,
    // because those places learn the player's name or ID.
    Q_PROPERTY(bool elsewhere READ elsewhere WRITE setElsewhere NOTIFY changed)
    Q_PROPERTY(QVariantList others READ others NOTIFY changed) // { name, page, state: looking/none/failed/has, file }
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
    bool elsewhere() const { return m_elsewhere; }
    void setElsewhere(bool on);
    QVariantList others() const { return m_others; }
    static QImage capeSheet(const QByteArray &png); // any place's cape, laid out like Minecraft's. Null: not a cape

    Q_INVOKABLE void look(bool again = false); // asks Minecraft what the account wears
    Q_INVOKABLE void lookElsewhere(bool again = false);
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
    void download(const QUrl &url, const std::function<void(int status, const QByteArray &)> &then);
    void other(const QString &name, const QString &state, const QString &file = {});
    void setError(const QString &e) { m_error = e; m_busy = false; m_wearing.clear(); tell(); }

    QNetworkAccessManager *m_net;
    Accounts *m_accounts;
    QList<Skin> m_list;
    QVariantList m_capes, m_others;
    QString m_othersFor;
    bool m_elsewhere = false;
    int m_otherGen = 0;
    QString m_worn, m_error, m_wearing, m_for; // m_for: the account all this is about
    bool m_wornSlim = false, m_busy = false, m_known = false;
    int m_gen = 0;
};
