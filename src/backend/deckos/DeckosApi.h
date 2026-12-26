// DeckOS
// The `deckos` object themes see: editing a game's name/description and the scraper.

#pragma once

#include <QObject>
#include <QVariantMap>

namespace model { class ApiObject; class GameFile; }


namespace deckos {

class Scraper;
class RomLibrary;
class RaMatcher;
class InGame;
class Underclock;
class MediaLibrary;
class UserCollections;
class ImageCache;
class Feeds;
class LibraryStats;
class Updates;
class Web;
class DeviceDownloads;
class Goldberg;
class Trophies;
class Permissions;
class Community;
class Recomps;
class StorageUsage;

class DeckosApi : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* scraper READ scraperObj CONSTANT)
    Q_PROPERTY(QObject* library READ libraryObj CONSTANT)
    /// RetroAchievements game matching by ROM hash (RaMatcher.h)
    Q_PROPERTY(QObject* ra READ raObj CONSTANT)
    /// Android in-game layer settings: performance overlay level, notification, overlay permission
    Q_PROPERTY(QObject* ingame READ ingameObj CONSTANT)
    /// underclocking: ClusterTune built in (Settings > Underclocking; Underclock.h)
    Q_PROPERTY(QObject* underclock READ underclockObj CONSTANT)
    /// the DeckOS folder (media, keys.txt, logs) and the user's own artwork (MediaLibrary.h)
    Q_PROPERTY(QObject* media READ mediaObj CONSTANT)
    /// the user's collections: Add to collection... on the game page (UserCollections.h)
    Q_PROPERTY(QObject* collections READ collectionsObj CONSTANT)
    /// artwork thumbnails for grids and rows: image://deckthumb/ (ImageCache.h)
    Q_PROPERTY(QObject* images READ imagesObj CONSTANT)
    /// What's New and Friends from the web: news, videos, RetroAchievements, Discord (Feeds.h)
    Q_PROPERTY(QObject* feeds READ feedsObj CONSTANT)
    /// the library's shelves: recently / most played, the week's best, unplayed (LibraryStats.h)
    Q_PROPERTY(QObject* stats READ statsObj CONSTANT)
    /// DeckOS and emulator updates, the Store (Updates.h)
    Q_PROPERTY(QObject* updates READ updatesObj CONSTANT)
    /// videos played in DeckOS, YouTube links (Web.h)
    Q_PROPERTY(QObject* web READ webObj CONSTANT)
    /// other apps' downloads for the Downloads page (DeviceDownloads.h)
    Q_PROPERTY(QObject* deviceDownloads READ deviceDownloadsObj CONSTANT)
    /// offline Steam achievements: GoldBerg in Windows games' folders (Goldberg.h)
    Q_PROPERTY(QObject* goldberg READ goldbergObj CONSTANT)
    /// PlayStation trophies the emulators keep (Trophies.h)
    Q_PROPERTY(QObject* trophies READ trophiesObj CONSTANT)
    /// Settings › Permissions and Access (Permissions.h)
    Q_PROPERTY(QObject* permissions READ permissionsObj CONSTANT)
    /// the game page's Community tab and trailers (Community.h)
    Q_PROPERTY(QObject* community READ communityObj CONSTANT)
    /// the Store's native ports (Recomps.h)
    Q_PROPERTY(QObject* recomps READ recompsObj CONSTANT)
    /// Settings › Storage, Library › Other (StorageUsage.h)
    Q_PROPERTY(QObject* storage READ storageObj CONSTANT)
    /// PC test hook: DECKOS_OPEN_GAME=<title>[|achievements] opens that game's page at start ("" on Android)
    Q_PROPERTY(QString testOpenGame READ testOpenGame CONSTANT)

public:
    explicit DeckosApi(model::ApiObject* api, QObject* parent = nullptr);

    /// New name / description for a game (empty = back to what the game's metadata says).
    /// Saved at once and shown everywhere; kept across library reloads and restarts.
    Q_INVOKABLE void setGameTitle(QObject* game, const QString& title);
    Q_INVOKABLE void setGameDescription(QObject* game, const QString& text);
    /// the name the scraper searches SteamGridDB with (Properties › Customization); empty: the game's name
    Q_INVOKABLE void setGameSteamGridTitle(QObject* game, const QString& title);
    /// Forgets every DeckOS change to this game (edits and scraped info/artwork).
    Q_INVOKABLE void resetGame(QObject* game);
    /// { edited: bool, titleEdited, descriptionEdited, scraped: ISO date or "", sources: "TheGamesDB, ..." }
    Q_INVOKABLE QVariantMap gameChanges(QObject* game) const;

    /// The command a game launches with, a hand-written one for it (empty = back to its system's),
    /// and "Launch with...": the emulators known for its system, or one of them for this game only.
    Q_INVOKABLE QString gameLaunchCommand(QObject* game) const;
    Q_INVOKABLE void setGameLaunchCommand(QObject* game, const QString& command);
    Q_INVOKABLE QVariantList gameEmulators(QObject* game) const;
    Q_INVOKABLE void setGameEmulator(QObject* game, const QString& emulatorId);
    /// The app a game starts in, from its launch command: { package, name }. {} for an Android app (it is the
    /// game itself) or when the command doesn't name one
    Q_INVOKABLE QVariantMap gameEmulatorApp(QObject* game) const;
    /// "Open Game Settings": opens that app without the game, to change its settings. "" or what went wrong
    Q_INVOKABLE QString openGameEmulator(QObject* game);

    /// Reloads the library: from the game index cache if no game folder or metadata file changed
    /// (seconds), otherwise a full scan. Settings > Library > "Reload all games" forces a full scan.
    Q_INVOKABLE void refreshLibrary();
    /// PC test hook: true the first time only (the theme is rebuilt at every library reload)
    Q_INVOKABLE bool testHookTake();

    /// DECKOS: Properties › Delete / Hide. What deleting the game means: { kind: "app" (an Android app:
    /// uninstalled), "files" (its ROM files / game folder are deleted) or "none", package, paths: [...] }
    Q_INVOKABLE QVariantMap gameDeleteInfo(QObject* game) const;
    /// uninstalls the app (Android's own dialog; the library reloads when DeckOS is back) or deletes the
    /// game's files and rescans its system. "" when done / asked, else what went wrong
    Q_INVOKABLE QString deleteGame(QObject* game);

    /// The game's own screenshots, newest first: RetroArch's (named after the ROM, next to it or in
    /// RetroArch's screenshots folder) and DeckOS's (<config>/deckos/screenshots/<rom name>/).
    /// Each entry: { url, time (ms since epoch) }. At most `limit`.
    Q_INVOKABLE QVariantList gameScreenshots(QObject* game, int limit = 12) const;

    Scraper* scraper() const { return m_scraper; }
    QObject* scraperObj() const;
    QObject* libraryObj() const;
    QObject* raObj() const;
    QObject* ingameObj() const;
    QObject* underclockObj() const;
    QObject* mediaObj() const;
    QObject* collectionsObj() const;
    QObject* imagesObj() const;
    QObject* feedsObj() const;
    QObject* statsObj() const;
    QObject* updatesObj() const;
    QObject* webObj() const;
    QObject* deviceDownloadsObj() const;
    QObject* goldbergObj() const;
    QObject* trophiesObj() const;
    QObject* permissionsObj() const;
    QObject* communityObj() const;
    QObject* recompsObj() const;
    QObject* storageObj() const;
    QString testOpenGame() const;
    Updates* updates() const { return m_updates; }
    InGame* ingame() const { return m_ingame; }
    UserCollections* collections() const { return m_collections; }

    void onLibraryReady();
    /// DECKOS: play time of library games that ran outside DeckOS
    void takeOutsideSessions();
    /// a game is about to start (before the launcher): hands it to the in-game layer
    void onGameLaunching(const model::GameFile* file);

signals:
    void libraryRefreshRequested();

private:
    /// Delete never removes these folders or one holding them
    QStringList deleteProtectedDirs() const;

    model::ApiObject* const m_api;
    Scraper* const m_scraper;
    RomLibrary* const m_library;
    RaMatcher* const m_ra;
    InGame* const m_ingame;
    Underclock* const m_underclock;
    MediaLibrary* const m_media;
    UserCollections* const m_collections;
    ImageCache* const m_images;
    Feeds* const m_feeds;
    LibraryStats* const m_stats;
    Updates* const m_updates;
    Web* const m_web;
    DeviceDownloads* const m_device_downloads;
    Goldberg* const m_goldberg;
    Trophies* const m_trophies;
    Permissions* const m_permissions;
    Community* const m_community;
    Recomps* const m_recomps;
    StorageUsage* const m_storage;
    bool m_started = false;
    bool m_refresh_on_return = false; // an app is being uninstalled: reload the library when DeckOS is back
};

} // namespace deckos
