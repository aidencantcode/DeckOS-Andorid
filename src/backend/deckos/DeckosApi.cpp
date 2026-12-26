// DeckOS
// See DeckosApi.h

#include "DeckosApi.h"

#include "GameOverrides.h"
#include "ImageCache.h"
#include "Feeds.h"
#include "LibraryStats.h"
#include "Updates.h"
#include "Web.h"
#include "DeviceDownloads.h"
#include "Goldberg.h"
#include "Permissions.h"
#include "Community.h"
#include "KeyPacer.h"
#include "Recomps.h"
#include "StorageUsage.h"
#include "Trophies.h"
#include "InGame.h"
#include "MediaLibrary.h"
#include "Underclock.h"
#include "UserCollections.h"
#include "GameFiles.h"
#include "providers/GameDataCache.h"
#include "RaMatcher.h"
#include "RomLibrary.h"
#include "Storage.h"
#include "Scraper.h"
#include "Catalog.h"
#include "model/gaming/Game.h"
#include "model/gaming/Collection.h"
#include "model/gaming/GameFile.h"
#include "Paths.h"
#include "model/Api.h"
#include "Log.h"
#include "AppSettings.h"
#include "providers/pegasus_playtime/PlaytimeStats.h"
#include "utils/PathTools.h"

#ifdef Q_OS_ANDROID
#include <QtAndroidExtras/QtAndroid>
#include <QtAndroidExtras/QAndroidJniObject>
#endif
#include <algorithm>

#include <QDateTime>
#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QUrl>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>


namespace deckos {

DeckosApi::DeckosApi(model::ApiObject* api, QObject* parent)
    : QObject(parent)
    , m_api(api)
    , m_scraper(new Scraper(api, this))
    , m_library(new RomLibrary(this))
    , m_ra(new RaMatcher(this))
    , m_ingame(new InGame(api, m_ra, this))
    , m_underclock(new Underclock(this))
    , m_media(new MediaLibrary(api, this))
    , m_collections(new UserCollections(api, this))
    , m_images(new ImageCache(api, this))
    , m_feeds(new Feeds(api, this))
    , m_stats(new LibraryStats(api, this))
    , m_updates(new Updates(this))
    , m_web(new Web(this))
    , m_device_downloads(new DeviceDownloads(this))
    , m_goldberg(new Goldberg(this))
    , m_trophies(new Trophies(this))
    , m_permissions(new Permissions(this))
    , m_community(new Community(m_goldberg, m_scraper, this))
    , m_recomps(new Recomps(m_updates, this))
    , m_storage(new StorageUsage(api, m_library, m_goldberg, this))
{
    new KeyPacer(this);
    // the in-game popup for GoldBerg achievements needs the running game's unlock files
    m_ingame->setGoldberg(m_goldberg);
    // a scan that changed system files reloads the library (from the cache for everything else)
    // DECKOS: the SD card turned up after the library was read: read it again, then look for changes
    connect(m_library, &RomLibrary::storageReady, this, [this]() {
        if (storage::library_incomplete())
            emit libraryRefreshRequested();
        if (m_library->scanOnStart())
            m_library->scanInBackground();
    });
    connect(m_library, &RomLibrary::scanFinished, this, [this](int, int changed) {
        if (changed > 0)
            emit libraryRefreshRequested();
    });
    // DECKOS: a game hidden or shown again (Properties âº Delete / Hide, Settings âº Library âº Hidden apps)
    connect(m_collections, &UserCollections::hiddenGamesChanged, this, &DeckosApi::libraryRefreshRequested);
    // Home's shelves: a session's play time is in once it has ended
    connect(m_ingame, &InGame::sessionEnded, m_stats, &LibraryStats::invalidate);
    // Updates: an installer that just finished, or "Install unknown apps" just allowed
    connect(qApp, &QGuiApplication::applicationStateChanged, m_updates, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive)
            m_updates->onAppActive();
        if (s == Qt::ApplicationActive) {
            takeOutsideSessions();
            m_storage->onAppActive();
        }
        // DECKOS: back from Android's uninstall dialog (Properties › Delete / Hide)
        if (s == Qt::ApplicationActive && m_refresh_on_return) {
            m_refresh_on_return = false;
            emit libraryRefreshRequested();
        }
    });
}

QObject* DeckosApi::communityObj() const { return m_community; }
QObject* DeckosApi::recompsObj() const { return m_recomps; }
QObject* DeckosApi::storageObj() const { return m_storage; }

QObject* DeckosApi::mediaObj() const
{
    return m_media;
}

QObject* DeckosApi::feedsObj() const
{
    return m_feeds;
}

QObject* DeckosApi::updatesObj() const
{
    return m_updates;
}

QObject* DeckosApi::webObj() const
{
    return m_web;
}

QObject* DeckosApi::goldbergObj() const
{
    return m_goldberg;
}

QObject* DeckosApi::trophiesObj() const
{
    return m_trophies;
}

QObject* DeckosApi::permissionsObj() const
{
    return m_permissions;
}

QString DeckosApi::testOpenGame() const
{
#ifdef Q_OS_ANDROID
    return QString();
#else
    return qEnvironmentVariable("DECKOS_OPEN_GAME");
#endif
}

QObject* DeckosApi::deviceDownloadsObj() const
{
    return m_device_downloads;
}

QObject* DeckosApi::statsObj() const
{
    return m_stats;
}

QObject* DeckosApi::imagesObj() const
{
    return m_images;
}

QObject* DeckosApi::collectionsObj() const
{
    return m_collections;
}

QObject* DeckosApi::libraryObj() const
{
    return m_library;
}

QObject* DeckosApi::raObj() const
{
    return m_ra;
}

QObject* DeckosApi::ingameObj() const
{
    return m_ingame;
}

QObject* DeckosApi::underclockObj() const
{
    return m_underclock;
}

QVariantList DeckosApi::gameScreenshots(QObject* obj, int limit) const
{
    QVariantList out;
    auto game = qobject_cast<model::Game*>(obj);
    if (!game || limit <= 0)
        return out;
    const auto& files = game->filesModel()->entries();
    if (files.empty())
        return out;
    const QFileInfo rom = files.front()->fileinfo();
    const QString base = rom.completeBaseName();
    if (base.isEmpty())
        return out;

    // RetroArch names screenshots "<content name>-YYMMDD-HHMMSS.png" and saves them next to the content
    // by default, or in its screenshots folder (checked 2026-11-25 against RetroArch's task_screenshot.c)
    const QStringList filters {
        base + QStringLiteral("-*.png"), base + QStringLiteral("-*.jpg"),
    };
    QStringList dirs { rom.absolutePath() };
#ifdef Q_OS_ANDROID
    dirs << QStringLiteral("/storage/emulated/0/RetroArch/screenshots");
#endif
    QVector<QFileInfo> found;
    for (const QString& path : qAsConst(dirs)) {
        const QDir dir(path);
        if (dir.exists())
            found += dir.entryInfoList(filters, QDir::Files | QDir::Readable).toVector();
    }
    const QDir own(paths::writableConfigDir() + QStringLiteral("/deckos/screenshots/") + base);
    if (own.exists())
        found += own.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg") }, QDir::Files | QDir::Readable).toVector();

    std::sort(found.begin(), found.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() > b.lastModified();
    });
    for (const QFileInfo& fi : qAsConst(found)) {
        if (out.size() >= limit)
            break;
        QVariantMap entry;
        entry.insert(QStringLiteral("url"), QUrl::fromLocalFile(fi.absoluteFilePath()).toString());
        entry.insert(QStringLiteral("time"), fi.lastModified().toMSecsSinceEpoch());
        out.append(entry);
    }
    return out;
}

void DeckosApi::onGameLaunching(const model::GameFile* file)
{
    m_ingame->onGameLaunching(file);
}

QObject* DeckosApi::scraperObj() const
{
    return m_scraper;
}

void DeckosApi::refreshLibrary()
{
    emit libraryRefreshRequested();
}

bool DeckosApi::testHookTake()
{
    static bool taken = false;
    const bool first = !taken;
    taken = true;
    return first;
}

void DeckosApi::takeOutsideSessions()
{
    if (m_api->allGames()->entries().empty())
        return; // being loaded: they wait in Java until onLibraryReady
    const QVariantList sessions = m_ingame->takeOutsideSessions();
    if (sessions.isEmpty())
        return;
    providers::playtime::PlaytimeStats* stats = nullptr;
    for (const auto& provider : AppSettings::providers()) {
        if (!stats)
            stats = qobject_cast<providers::playtime::PlaytimeStats*>(provider.get());
    }
    if (!stats)
        return;
    QHash<QString, model::GameFile*> files;
    for (model::Game* game : m_api->allGames()->entries()) {
        for (model::GameFile* file : game->filesModel()->entries())
            files.insert(file->hasUri() ? file->uri() : ::clean_abs_path(file->fileinfo()), file);
    }
    int added = 0;
    for (const QVariant& v : sessions) {
        const QVariantMap s = v.toMap();
        model::GameFile* const file = files.value(s.value(QStringLiteral("key")).toString());
        const qint64 seconds = s.value(QStringLiteral("seconds")).toLongLong();
        if (!file || seconds <= 0 || seconds > 48 * 3600)
            continue;
        stats->addSession(file, QDateTime::fromSecsSinceEpoch(s.value(QStringLiteral("start")).toLongLong()), seconds);
        added++;
    }
    Log::info(LOGMSG("Play time from outside DeckOS: %1 sessions").arg(added));
    m_stats->invalidate();
}

void DeckosApi::onLibraryReady()
{
    m_stats->invalidate();
    m_ingame->writeGameIndex();
    takeOutsideSessions();
    if (!m_started) {
        // first load of this run: look for new or removed ROMs in the background
        m_started = true;
        m_library->refreshEmulators();
        if (m_library->scanOnStart())
            m_library->scanInBackground(); // quiet: no loading screen
        // libraries scraped before 0.1.5: each game's record (game.txt) next to its artwork, once
        QtConcurrent::run([]() { GameOverrides::instance().writeAllRecords(); });
    }
    m_scraper->onLibraryReady();
    m_media->localizeWebPicks(nullptr); // SteamGridDB picks still kept as web addresses -> files
}

void DeckosApi::setGameTitle(QObject* obj, const QString& title)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return;
    const QString key = GameOverrides::keyFor(*game);
    const QString clean = title.trimmed();

    if (clean.isEmpty()) {
        // back to the original name; keep any other change
        GameOverrides::instance().update(key, { { QStringLiteral("title"), QJsonValue::Null } });
        const QString original = game->extraMap().value(QStringLiteral("deckos_original_title")).toString();
        if (!original.isEmpty()) {
            game->setTitle(original);
            game->setSortBy(game->extraMap().value(QStringLiteral("deckos_original_sortBy"), original).toString());
            emit game->metadataChanged();
        }
        return;
    }
    GameOverrides::instance().update(key, { { QStringLiteral("title"), clean } });
    GameOverrides::apply(*game, { { QStringLiteral("title"), clean } }, true);
}

void DeckosApi::setGameDescription(QObject* obj, const QString& text)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return;
    const QString key = GameOverrides::keyFor(*game);
    const QString clean = text.trimmed();

    if (clean.isEmpty()) {
        GameOverrides::instance().update(key, {
            { QStringLiteral("description"), QJsonValue::Null },
            { QStringLiteral("edited_description"), QJsonValue::Null },
        });
        const QVariantMap& extra = game->extraMap();
        if (extra.contains(QStringLiteral("deckos_original_description"))) {
            game->setDescription(extra.value(QStringLiteral("deckos_original_description")).toString());
            game->setSummary(extra.value(QStringLiteral("deckos_original_summary")).toString());
            emit game->metadataChanged();
        }
        return;
    }
    GameOverrides::instance().update(key, {
        { QStringLiteral("description"), clean },
        { QStringLiteral("edited_description"), true },
    });
    GameOverrides::apply(*game, { { QStringLiteral("description"), clean } }, true);
}

void DeckosApi::setGameSteamGridTitle(QObject* obj, const QString& title)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return;
    const QString key = GameOverrides::keyFor(*game);
    const QString clean = title.trimmed();
    const QString current = GameOverrides::instance().entry(key).value(QStringLiteral("sgdb_title")).toString();
    if (clean == current || (clean.isEmpty() && current.isEmpty()))
        return; // the page saves on every close: don't rewrite the file for nothing
    GameOverrides::instance().update(key, { { QStringLiteral("sgdb_title"),
                                              clean.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(clean) } });
}

void DeckosApi::resetGame(QObject* obj)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return;
    GameOverrides::instance().remove(GameOverrides::keyFor(*game));
    GameOverrides::restore(*game);
}

QVariantMap DeckosApi::gameChanges(QObject* obj) const
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return {};
    const QJsonObject entry = GameOverrides::instance().entry(GameOverrides::keyFor(*game));
    return {
        { QStringLiteral("edited"), !entry.isEmpty() },
        { QStringLiteral("titleEdited"), entry.contains(QStringLiteral("title")) },
        { QStringLiteral("descriptionEdited"), entry.value(QStringLiteral("edited_description")).toBool() },
        { QStringLiteral("launchEdited"), entry.contains(QStringLiteral("launch")) },
        { QStringLiteral("scraped"), entry.value(QStringLiteral("scraped")).toString() },
        { QStringLiteral("sources"), entry.value(QStringLiteral("sources")).toString() },
        { QStringLiteral("steamGridTitle"), entry.value(QStringLiteral("sgdb_title")).toString() },
    };
}

} // namespace deckos

namespace {
// the catalog system a game belongs to: its collection's short name (DeckOS ROM-folder collections use
// the catalog id), or any of its collections that matches a catalog folder alias
const deckos::CatalogSystem* system_of(const model::Game& game)
{
    const deckos::Catalog& catalog = deckos::Catalog::instance();
    for (const model::Collection* coll : game.collectionsModel()->entries()) {
        if (const deckos::CatalogSystem* sys = catalog.byId(coll->shortName()))
            return sys;
        if (const deckos::CatalogSystem* sys = catalog.byFolderName(coll->shortName()))
            return sys;
        if (const deckos::CatalogSystem* sys = catalog.byFolderName(coll->name()))
            return sys;
    }
    return nullptr;
}
} // namespace

namespace deckos {

QString DeckosApi::gameLaunchCommand(QObject* obj) const
{
    auto game = qobject_cast<model::Game*>(obj);
    return game ? game->launchCmd() : QString();
}

void DeckosApi::setGameLaunchCommand(QObject* obj, const QString& command)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return;
    const QString key = GameOverrides::keyFor(*game);
    const QString clean = command.trimmed();
    if (clean.isEmpty()) {
        GameOverrides::instance().update(key, { { QStringLiteral("launch"), QJsonValue::Null } });
        const QVariantMap& extra = game->extraMap();
        if (extra.contains(QStringLiteral("deckos_original_launch")))
            game->setLaunchCmd(extra.value(QStringLiteral("deckos_original_launch")).toString());
        return;
    }
    GameOverrides::instance().update(key, { { QStringLiteral("launch"), clean } });
    GameOverrides::apply(*game, { { QStringLiteral("launch"), clean } }, true);
}

QVariantList DeckosApi::gameEmulators(QObject* obj) const
{
    auto game = qobject_cast<model::Game*>(obj);
    const CatalogSystem* sys = game ? system_of(*game) : nullptr;
    return sys ? m_library->emulatorsFor(sys->id) : QVariantList();
}

void DeckosApi::setGameEmulator(QObject* obj, const QString& emulator_id)
{
    auto game = qobject_cast<model::Game*>(obj);
    const CatalogSystem* sys = game ? system_of(*game) : nullptr;
    const CatalogEmulator* emu = sys ? sys->emulator(emulator_id) : nullptr;
    if (emu)
        setGameLaunchCommand(game, launch_command(*emu));
}


// --- DECKOS: Properties > Delete / Hide -----------------------------------------------------------------

namespace {
QString app_package(const model::Game& game)
{
    for (const model::GameFile* f : game.filesModel()->entries())
        if (f->uri().startsWith(QLatin1String("android:")))
            return f->uri().mid(8);
    return QString();
}
} // namespace

QVariantMap DeckosApi::gameEmulatorApp(QObject* obj) const
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game || !app_package(*game).isEmpty())
        return {};
    const QString package = InGame::packageFromCommand(game->launchCmd());
    if (package.isEmpty())
        return {};
    // its name from the catalog: the game's own system first, else any that lists the app
    const auto name_in = [&package](const CatalogSystem& sys) {
        for (const CatalogEmulator& emu : sys.emulators)
            if (emu.package == package)
                return emu.retroArch ? QStringLiteral("RetroArch") : emu.name;
        return QString();
    };
    const CatalogSystem* own = system_of(*game);
    QString name = own ? name_in(*own) : QString();
    if (name.isEmpty()) {
        for (const CatalogSystem& sys : Catalog::instance().systems()) {
            name = name_in(sys);
            if (!name.isEmpty())
                break;
        }
    }
    return { { QStringLiteral("package"), package }, { QStringLiteral("name"), name.isEmpty() ? package : name } };
}

QString DeckosApi::openGameEmulator(QObject* obj)
{
    const QVariantMap emu = gameEmulatorApp(obj);
    const QString package = emu.value(QStringLiteral("package")).toString();
    if (package.isEmpty())
        return tr("This game's launch command doesn't name an app.");
#ifdef Q_OS_ANDROID
    const bool opened = QAndroidJniObject::callStaticMethod<jboolean>("com/deckos/ingame/AppLaunch", "open",
        "(Landroid/content/Context;Ljava/lang/String;)Z",
        QtAndroid::androidContext().object(), QAndroidJniObject::fromString(package).object<jstring>());
    return opened ? QString() : tr("%1 couldn't be opened. Is it installed?").arg(emu.value(QStringLiteral("name")).toString());
#else
    return tr("%1 is an Android app: this works on the handheld.").arg(emu.value(QStringLiteral("name")).toString());
#endif
}

QStringList DeckosApi::deleteProtectedDirs() const
{
    // never a ROM folder itself, or a folder that holds one (nor GoldBerg's games folder)
    QStringList dirs = m_library->romFolders();
    for (const QVariant& s : m_library->systemsList()) {
        dirs += s.toMap().value(QStringLiteral("links")).toStringList();
        dirs += s.toMap().value(QStringLiteral("folders")).toStringList();
    }
    dirs << m_goldberg->gamesFolder() << paths::writableConfigDir();
    return dirs;
}

QVariantMap DeckosApi::gameDeleteInfo(QObject* obj) const
{
    QVariantMap out { { QStringLiteral("kind"), QStringLiteral("none") } };
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return out;
    const QString package = app_package(*game);
    if (!package.isEmpty()) {
        out.insert(QStringLiteral("kind"), QStringLiteral("app"));
        out.insert(QStringLiteral("package"), package);
        return out;
    }
    // the game's files and what they need: a .cue's tracks, an .m3u's discs, a .gdi's tracks...
    QStringList files;
    for (const model::GameFile* f : game->filesModel()->entries()) {
        if (f->path().isEmpty() || !f->fileinfo().isFile())
            continue;
        for (const QString& p : gamefiles::related(f->fileinfo().absoluteFilePath()))
            if (!files.contains(p))
                files << p;
    }
    const QStringList protected_dirs = deleteProtectedDirs();
    QStringList folders;
    // a Steam / Windows game: its own folder (the one with the .exe), next to the shortcut DeckOS lists
    const QString steam_folder = m_goldberg->gameFolder(game);
    if (!steam_folder.isEmpty() && (gamefiles::is_protected(steam_folder, protected_dirs)
        || !gamefiles::is_titled_folder(steam_folder, game->title(), m_goldberg->otherGameFolders(game)))) {
        out.insert(QStringLiteral("keptFolder"), steam_folder); // not surely this game's alone: the page says so
    }
    else if (!steam_folder.isEmpty()) {
        folders << steam_folder;
        files.erase(std::remove_if(files.begin(), files.end(), [&steam_folder](const QString& f) {
            return f.startsWith(steam_folder + QLatin1Char('/'), Qt::CaseInsensitive);
        }), files.end());
    }
    // a ROM in a folder of its own (a multi-disc game, a PC game folder): the whole folder
    const QString own = gamefiles::own_folder(files, protected_dirs);
    if (!own.isEmpty()) {
        files.clear();
        if (!folders.contains(own))
            folders << own;
    }
    if (files.isEmpty() && folders.isEmpty())
        return out;
    out.insert(QStringLiteral("kind"), QStringLiteral("files"));
    out.insert(QStringLiteral("paths"), folders + files);
    out.insert(QStringLiteral("files"), files);
    out.insert(QStringLiteral("folders"), folders);
    return out;
}

QString DeckosApi::deleteGame(QObject* obj)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return tr("This game isn't there any more");
    const QVariantMap info = gameDeleteInfo(game);
    const QString kind = info.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("app")) {
#ifdef Q_OS_ANDROID
        QAndroidJniObject::callStaticMethod<void>("com/deckos/ingame/Permissions", "uninstall", "(Ljava/lang/String;)V",
            QAndroidJniObject::fromString(info.value(QStringLiteral("package")).toString()).object<jstring>());
        m_refresh_on_return = true;
        return QString();
#else
        return tr("Apps can only be uninstalled on Android");
#endif
    }
    if (kind != QLatin1String("files"))
        return tr("This game has no files DeckOS can delete");

    const QStringList protected_dirs = deleteProtectedDirs();
    const QString system = m_library->systemIdForGame(game);
    QStringList failed;
    int removed = 0;
    for (const QString& dir : info.value(QStringLiteral("folders")).toStringList()) {
        // checked again: never a ROM / system folder, or one that holds one
        if (gamefiles::is_protected(dir, protected_dirs) || !QDir(dir).removeRecursively()) {
            failed << QFileInfo(dir).fileName();
            continue;
        }
        removed++;
        Log::info(LOGMSG("DeckOS: deleted the folder `%1`").arg(dir));
    }
    for (const QString& path : info.value(QStringLiteral("files")).toStringList()) {
        QFile file(path);
        if (!file.exists())
            continue;
        if (!file.remove()) {
            // read-only (copied from a disc, or from Windows)
            file.setPermissions(file.permissions() | QFileDevice::WriteOwner | QFileDevice::WriteUser);
            if (!file.remove()) {
                failed << QFileInfo(path).fileName();
                continue;
            }
        }
        removed++;
    }
    Log::info(LOGMSG("DeckOS: deleted %1 file(s) / folder(s) of `%2`%3")
        .arg(QString::number(removed), game->title(), failed.isEmpty() ? QString() : QStringLiteral(" (not all)")));
    if (removed > 0) {
        // gone from the lists now, not after the reload; the cache would bring it back (a deleted file deep in
        // a folder doesn't change its fingerprint), so the next load reads the folders again
        m_api->removeGame(game);
        GameDataCache::clear();
        GameOverrides::instance().remove(GameOverrides::keyFor(*game));
        if (!system.isEmpty())
            m_library->scan({ system });
        emit libraryRefreshRequested();
    }
    return failed.isEmpty() ? QString() : tr("Couldn't delete: %1").arg(failed.join(QStringLiteral(", ")));
}

} // namespace deckos
