#pragma once
#include "accounts.h"
#include "content.h"
#include "discord.h"
#include "history.h"
#include "materials.h"
#include "modcheck.h"
#include "modhunt.h"
#include "modversions.h"
#include "modsets.h"
#include "gamelog.h"
#include "installer.h"
#include "instances.h"
#include "loaders.h"
#include "modrinth.h"
#include "packexport.h"
#include "packs.h"
#include "schematics.h"
#include "servers.h"
#include "stats.h"
#include "shots.h"
#include "skins.h"
#include "storage.h"
#include "worlds.h"
#include "versions.h"
#include <QElapsedTimer>
#include <QProcess>
#include <QSettings>
#include <qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

// Everything the interface talks to.
class Core : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(InstanceStore *instances READ instances CONSTANT)
    Q_PROPERTY(VersionList *versions READ versions CONSTANT)
    Q_PROPERTY(LoaderList *loaders READ loaders CONSTANT)
    Q_PROPERTY(Content *content READ content CONSTANT)
    Q_PROPERTY(History *history READ history CONSTANT)
    Q_PROPERTY(ModCheck *modCheck READ modCheck CONSTANT)
    Q_PROPERTY(ModVersions *modVersions READ modVersions CONSTANT)
    Q_PROPERTY(PackExport *packExport READ packExport CONSTANT)
    Q_PROPERTY(bool discordOn READ discordOn WRITE setDiscordOn NOTIFY settingsChanged)
    Q_PROPERTY(bool discordServer READ discordServer WRITE setDiscordServer NOTIFY settingsChanged) // also says which server
    Q_PROPERTY(QVariantMap sharedLog READ sharedLog NOTIFY sharedLogChanged) // { busy, url, error }
    Q_PROPERTY(ModHunt *hunt READ hunt CONSTANT)
    // For instances that don't say
    Q_PROPERTY(bool gameMode READ gameMode WRITE setGameMode NOTIFY settingsChanged)
    Q_PROPERTY(bool mangoHud READ mangoHud WRITE setMangoHud NOTIFY settingsChanged)
    Q_PROPERTY(QString gpu READ gpu WRITE setGpu NOTIFY settingsChanged) // auto, or a card's slot
    Q_PROPERTY(QVariantList cards READ cards CONSTANT) // { slot, name }
    Q_PROPERTY(ModSets *modSets READ modSets CONSTANT)
    Q_PROPERTY(Storage *storage READ storage CONSTANT)
    Q_PROPERTY(QString shareNew READ shareNew WRITE setShareNew NOTIFY settingsChanged) // what new instances share
    // { mode: auto, windowed or fullscreen, width, height }: for instances that don't say
    Q_PROPERTY(QVariantMap defaultWindow READ defaultWindow WRITE setDefaultWindow NOTIFY settingsChanged)
    Q_PROPERTY(QString whilePlaying READ whilePlaying WRITE setWhilePlaying NOTIFY settingsChanged) // keep, hide or close
    Q_PROPERTY(Modrinth *modrinth READ modrinth CONSTANT)
    Q_PROPERTY(Packs *packs READ packs CONSTANT)
    Q_PROPERTY(Worlds *worlds READ worlds CONSTANT)
    Q_PROPERTY(Shots *shots READ shots CONSTANT)
    Q_PROPERTY(Materials *materials READ materials CONSTANT)
    Q_PROPERTY(QString graphics READ graphics WRITE setGraphics NOTIFY settingsChanged) // game, opengl or vulkan, for instances that don't say
    Q_PROPERTY(Schematics *schematics READ schematics CONSTANT)
    Q_PROPERTY(Stats *stats READ stats CONSTANT)
    Q_PROPERTY(Servers *servers READ servers CONSTANT)
    Q_PROPERTY(Skins *skins READ skins CONSTANT)
    Q_PROPERTY(Accounts *accounts READ accounts CONSTANT)
    Q_PROPERTY(int running READ running NOTIFY runningChanged) // games open right now, and backups after them
    Q_PROPERTY(int systemMemoryMb READ systemMemoryMb CONSTANT)
    Q_PROPERTY(int defaultMemoryMb READ defaultMemoryMb WRITE setDefaultMemoryMb NOTIFY settingsChanged)
    Q_PROPERTY(QString colourMode READ colourMode WRITE setColourMode NOTIFY settingsChanged) // wallpaper or tokyonight
    Q_PROPERTY(bool quiet READ quiet CONSTANT) // started by another program to play: the window waits until it's needed
    Q_PROPERTY(QString dataDir READ dataDir CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
public:
    // No default for the parent: with one, QML would make a second Core instead of asking create().
    explicit Core(QObject *parent);
    ~Core() override;
    static Core *create(QQmlEngine *, QJSEngine *);
    static Core *self;

    InstanceStore *instances() { return &m_instances; }
    VersionList *versions() { return &m_versions; }
    LoaderList *loaders() { return &m_loaders; }
    History *history() { return &m_history; }
    ModCheck *modCheck() { return &m_modCheck; }
    ModVersions *modVersions() { return &m_modVersions; }
    PackExport *packExport() { return &m_packExport; }
    bool discordOn() const { return m_settings.value(QStringLiteral("discord/on"), true).toBool(); }
    void setDiscordOn(bool on);
    bool discordServer() const { return m_settings.value(QStringLiteral("discord/server"), false).toBool(); }
    void setDiscordServer(bool on);
    QVariantMap sharedLog() const { return m_sharedLog; }
    // Older ones on disk, newest first: { name, file, date }
    Q_INVOKABLE QVariantList logFiles(const QString &id) const;
    Q_INVOKABLE GameLog *openLog(const QString &id, const QString &file);
    Q_INVOKABLE void shareLog(GameLog *log); // puts it on mclo.gs
    Q_INVOKABLE void forgetSharedLog() { m_sharedLog.clear(); emit sharedLogChanged(); }
    Q_INVOKABLE void openUrl(const QString &url) const;
    ModHunt *hunt() { return &m_hunt; }
    // Looks for the mod behind a problem, after backing up the worlds if asked to
    Q_INVOKABLE void startHunt(const QString &id, bool backup);
    bool gameMode() const { return m_settings.value(QStringLiteral("speed/gameMode")).toBool(); }
    void setGameMode(bool on) { put(QStringLiteral("speed/gameMode"), on); }
    bool mangoHud() const { return m_settings.value(QStringLiteral("speed/mangoHud")).toBool(); }
    void setMangoHud(bool on) { put(QStringLiteral("speed/mangoHud"), on); }
    QString gpu() const { return m_settings.value(QStringLiteral("speed/gpu"), QStringLiteral("auto")).toString(); }
    void setGpu(const QString &slot) { put(QStringLiteral("speed/gpu"), slot); }
    QVariantList cards() const;
    Q_INVOKABLE bool installed(const QString &program) const;
    ModSets *modSets() { return &m_modSets; }
    Storage *storage() { return &m_storage; }
    QString shareNew() const { return m_settings.value(QStringLiteral("instances/share")).toString(); }
    void setShareNew(const QString &parts);
    // Which game settings an instance has in common with the others that do: controls,video,servers
    Q_INVOKABLE void share(const QString &id, const QString &parts);
    // How the library looks, from one start to the next
    Q_INVOKABLE QVariant remembered(const QString &key, const QVariant &otherwise) const { return m_settings.value(QStringLiteral("library/") + key, otherwise); }
    Q_INVOKABLE void remember(const QString &key, const QVariant &value) { m_settings.setValue(QStringLiteral("library/") + key, value); }
    QVariantMap defaultWindow() const;
    void setDefaultWindow(const QVariantMap &w);
    QString whilePlaying() const { return m_settings.value(QStringLiteral("look/whilePlaying"), QStringLiteral("keep")).toString(); }
    void setWhilePlaying(const QString &w);
    static void writeFullscreen(const QString &gameDir, bool on); // in Minecraft's own options
    Content *content() { return &m_content; }
    Modrinth *modrinth() { return &m_modrinth; }
    Packs *packs() { return &m_packs; }
    Worlds *worlds() { return &m_worlds; }
    Shots *shots() { return &m_shots; }
    Materials *materials() { return &m_materials; }
    QString graphics() const { return m_settings.value(QStringLiteral("speed/graphics"), QStringLiteral("game")).toString(); }
    void setGraphics(const QString &g) { put(QStringLiteral("speed/graphics"), g); }
    Q_INVOKABLE static bool hasVulkan(const QString &version); // since 26.2
    static void writeGraphics(const QString &gameDir, const QString &to); // opengl or vulkan, in Minecraft's own options
    // After clashFound, without looking again
    Q_INVOKABLE void playAnyway(const QString &id, const QString &world, const QString &server);
    Q_INVOKABLE void switchOff(const QString &id, const QString &file); // a mod
    Schematics *schematics() { return &m_schematics; }
    Stats *stats() { return &m_stats; }
    Servers *servers() { return &m_servers; }
    Skins *skins() { return &m_skins; }
    Accounts *accounts() { return &m_accounts; }
    int running() const;
    int systemMemoryMb() const;
    int defaultMemoryMb() const;
    void setDefaultMemoryMb(int mb);
    QString colourMode() const { return m_settings.value(QStringLiteral("look/colours"), QStringLiteral("wallpaper")).toString(); }
    void setColourMode(const QString &m);
    bool quiet() const { return m_quiet; }
    // What the command line asks for: "--launch <instance>", "--show <instance>", or nothing. Also from a second start.
    void command(const QStringList &args, bool first);
    void expect(const QStringList &args) { m_quiet = args.value(0) == QLatin1String("--launch") && m_instances.find(args.value(1)); } // before there's a window
    QString dataDir() const { return Util::dataDir(); }
    QString appVersion() const { return QStringLiteral(LOUHOS_VERSION); }

    Q_INVOKABLE void play(const QString &id, const QString &world = {});
    Q_INVOKABLE void join(const QString &id, const QString &server);
    // Changes version or mod loader, after backing up the worlds if asked to.
    // bring: its mods too, as modCheck found
    Q_INVOKABLE void change(const QString &id, const QVariantMap &values, bool backup, bool bring = false);
    // What probably went wrong last time: { title, text, action, value }
    Q_INVOKABLE QVariantList crash(const QString &id) const { return m_crashes.value(id); }
    Q_INVOKABLE void disableMod(const QString &id, const QString &modId);
    Q_INVOKABLE void repair(const QString &id);
    Q_INVOKABLE void stop(const QString &id); // cancels the preparing, or closes the game; again: forces it
    Q_INVOKABLE GameLog *log(const QString &id);
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE void openDataFolder() const;

signals:
    void runningChanged();
    void settingsChanged();
    void message(const QString &text, bool error, const QString &instanceId);
    void showWindow();
    void needWindow(); // only if it isn't there
    void openInstance(const QString &id);
    void sharedLogChanged();
    void gameShown(); // its window is about to be there
    void crashChanged(const QString &id);
    // Some of its mods don't go together, so it wasn't started: [{ one, oneFile, other, otherFile }]
    void clashFound(const QString &id, const QVariantList &pairs, const QString &world, const QString &server);

private:
    struct Run {
        Installer *installer = nullptr;
        QProcess *process = nullptr;
        QElapsedTimer clock;
        bool stopping = false, shown = false, sure = false; // sure: whether its mods go together or not
        QString world, server;
        QDateTime started;
        QString place = QStringLiteral("menu"); // see Discord::place
    };
    void put(const QString &key, const QVariant &value) { if (m_settings.value(key) != value) { m_settings.setValue(key, value); emit settingsChanged(); } }
    void tellDiscord();
    void explain(const QString &id, const QDateTime &since);
    void prepare(const QString &id, bool verify, const QString &world = {}, const QString &server = {}, bool sure = false);
    void signIn(const QString &id, const Installed &in);
    void launch(const QString &id, const Installed &in);
    void spawn(const QString &id, const Installed &in, const Accounts::Session &s);
    void ended(const QString &id, int code, bool crashed);
    void shown(const QString &id);
    void drop(const QString &id, const QString &error = {});

    QNetworkAccessManager m_net;
    QSettings m_settings;
    InstanceStore m_instances;
    VersionList m_versions;
    LoaderList m_loaders;
    History m_history;
    ModCheck m_modCheck;
    ModVersions m_modVersions;
    PackExport m_packExport;
    Discord m_discord;
    QHash<QString, std::pair<QString, QString>> m_packLooks; // modpack -> name and picture
    QVariantMap m_sharedLog;
    QHash<QString, GameLog *> m_oldLogs;
    ModSets m_modSets;
    ModHunt m_hunt;
    Storage m_storage;
    Content m_content;
    Modrinth m_modrinth;
    Worlds m_worlds;
    Shots m_shots;
    Packs m_packs;
    QHash<QString, QVariantList> m_crashes;
    bool m_quiet = false;
    Accounts m_accounts;
    Servers m_servers;
    Skins m_skins;
    Materials m_materials;
    Schematics m_schematics;
    Stats m_stats;
    QHash<QString, Run> m_runs;
    QHash<QString, GameLog *> m_logs;
};
static_assert(!std::is_default_constructible_v<Core>);
