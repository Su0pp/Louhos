#pragma once
#include <functional>
#include <QAbstractListModel>
#include <QDateTime>
#include <QVariantMap>
#include <QVector>
#include <qqmlregistration.h>

struct Instance {
    QString id, name, version, type, loader, loaderVersion, colour = QStringLiteral("blue");
    int icon = 0;
    QDateTime created, lastPlayed;
    qint64 playSeconds = 0;
    int backupKeep = 0;  // automatic backups to keep of each world, 0 = none
    QString picture;     // file in its folder; empty: the glyph
    bool pictureSet = false; // decided, so a modpack's own isn't fetched (again)
    QString picturePath() const;
    QString pack, packVersion; // Modrinth modpack it was made from
    int memoryMb = 0, width = 0, height = 0; // 0 = the default
    QString window; // auto (Minecraft decides), windowed, fullscreen; empty: as in Settings
    QString group;       // in the library
    QString share;       // game settings in common with others: controls,video,servers
    QString javaPath, javaArgs, wrapper;
    QString graphics;           // game (as it's set there), opengl, vulkan; empty: as in Settings
    QString gameMode, mangoHud; // on, off; empty: as in Settings
    QString gpu;                // auto, or a card's slot; empty: as in Settings
    // Not saved
    bool hunting = false; // looking for the mod that breaks it, see ModHunt
    QString state = QStringLiteral("idle"); // idle, preparing, running
    double progress = -1;
    QString status;
    QString gameDir() const;
};

// Every instance is a folder: instances/<id>/instance.json and the game's own folder, minecraft/.
class InstanceStore : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Core.instances")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit InstanceStore(QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : int(m_list.size()); }
    QVariant data(const QModelIndex &i, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QStringList ids() const;
    Q_INVOKABLE QStringList list() const { return ids(); }
    int count() const { return int(m_list.size()); }

    const Instance *find(const QString &id) const;
    Q_INVOKABLE QVariantMap get(const QString &id) const;
    // Returns the new id, or nothing when the folder couldn't be made (see failed).
    Q_INVOKABLE QString create(const QString &name, const QString &version, const QString &type, int icon, const QString &colour,
                               const QString &loader = {}, const QString &loaderVersion = {});
    // For modpacks and imports: shown while it's being filled, and gone again if that doesn't work out.
    QString begin(const Instance &i);
    void finish(const QString &id);
    // Any format Qt can read. False if it can't.
    bool setPicture(const QString &id, const QByteArray &data);
    Q_INVOKABLE void pickPicture(const QString &id);
    Q_INVOKABLE void choosePicture(); // for an instance that isn't made yet, see pictureChosen
    Q_INVOKABLE bool usePicture(const QString &id, const QString &path);
    void discard(const QString &id);
    void set(const Instance &i); // everything but its state
    Q_INVOKABLE void update(const QString &id, const QVariantMap &values);
    Q_INVOKABLE bool trash(const QString &id);
    Q_INVOKABLE void openFolder(const QString &id);

    void setState(const QString &id, const QString &state, double progress = -1, const QString &status = {});
    void setHunting(const QString &id, bool on);
    void started(const QString &id);
    void addPlaytime(const QString &id, qint64 seconds);
    static QString slug(const QString &name);

signals:
    void countChanged();
    void instanceChanged(const QString &id);
    void failed(const QString &message);
    void pictureChosen(const QString &path);

private:
    void askPicture(const std::function<void(const QString &path)> &then);
    int index(const QString &id) const;
    QVariantMap map(const Instance &i) const;
    bool save(const Instance &i);
    void touch(int row);
    QVector<Instance> m_list;
};
