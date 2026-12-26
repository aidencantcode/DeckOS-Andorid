// DeckOS
// ROM folders without any metadata files: the user picks a folder (e.g. /sdcard/ROMs), DeckOS recognises
// its system folders (snes, "Super Nintendo", psx...) with the catalog, lists the games in them and writes
// one Pegasus metadata file per system into <config>/deckos/library/, with a launch command for the
// emulator chosen for that system (auto-picked from the installed ones, changeable, editable).
// Pegasus then loads those files like any other metadata - nothing is written into the ROM folders.
//
// Scans run in the background. Only systems whose game list or command changed get their file rewritten,
// so the game index cache stays valid when nothing changed. Scanning some systems only ("Rescan SNES")
// leaves the other systems' files untouched.

#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>

#include <QMutex>
#include <QTimer>

#include <atomic>
#include <map>
#include <memory>
#include <vector>


namespace deckos {

class Catalog;
struct CatalogSystem;

struct ScannedSystem {
    QString id;
    QStringList folders;   // where its games were found
    QStringList files;     // absolute paths, sorted
    QSet<QString> folderGames; // DECKOS: those of `files` that are game folders (CatalogSystem::gameFolders)
};

/// DECKOS: how far a running scan got, written by the scan's thread and read by the UI thread
/// (the loading screen); `cancel` stops it, and nothing it found is used then
struct ScanProgress {
    std::atomic<int> systemsTotal { 0 };
    std::atomic<int> systemsDone { 0 };
    std::atomic<int> files { 0 };
    std::atomic<bool> cancel { false };
    QMutex lock;
    QString currentSystem; // a system's name, under `lock`
    QStringList missing;   // ROM folders that weren't there during the scan (SD card), under `lock`
};

/// The scan itself (no Qt event loop needed): exposed for tests.
std::vector<ScannedSystem> scan_rom_folders(const QStringList& rom_roots, const QSet<QString>& only_systems);
std::vector<ScannedSystem> scan_rom_folders(const Catalog&, const QStringList& rom_roots, const QSet<QString>& only_systems);
/// DECKOS: `links` (system id -> folder) replace the folders found by name for those systems; `depths`
/// (system id -> sub-folder levels, 0 = only the system's folder) limit how deep each is looked through
/// (default: DEFAULT_SCAN_DEPTH levels)
std::vector<ScannedSystem> scan_rom_folders(const Catalog&, const QStringList& rom_roots, const QSet<QString>& only_systems,
                                            const std::map<QString, QStringList>& links, ScanProgress* progress = nullptr,
                                            const std::map<QString, int>& depths = std::map<QString, int>());
constexpr int DEFAULT_SCAN_DEPTH = 3;
constexpr int MAX_SCAN_DEPTH = 6;
/// "Chrono Trigger (USA) [!].sfc" -> "Chrono Trigger"; keeps the tags when two games would get the same name.
/// Game folders ("Demon's Souls [BLUS30443]") keep their whole folder name before the clean-up (no extension).
QStringList game_titles(const QStringList& files, const QSet<QString>& folder_games = {});


class RomLibrary : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList romFolders READ romFolders NOTIFY romFoldersChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanStateChanged)
    Q_PROPERTY(QString status READ status NOTIFY scanStateChanged)
    /// systems found by the last scans: [{ id, name, games, folders, emulatorId, emulatorName, installed,
    ///  command, customCommand, link }]
    Q_PROPERTY(QVariantList systems READ systemsList NOTIFY systemsChanged)
    Q_PROPERTY(bool scanOnStart READ scanOnStart WRITE setScanOnStart NOTIFY settingsChanged)
    /// DECKOS: the running scan was asked for by the user (a folder added, "Scan ROM folders"...), so the
    /// interface shows the loading screen; the quick check after start-up runs unseen
    Q_PROPERTY(bool scanForeground READ scanForeground NOTIFY scanStateChanged)
    /// games found so far, how far along (0..1) and the system being read, while scanning
    Q_PROPERTY(int scanFound READ scanFound NOTIFY scanProgressChanged)
    Q_PROPERTY(qreal scanProgress READ scanProgress NOTIFY scanProgressChanged)
    Q_PROPERTY(QString scanSystem READ scanSystem NOTIFY scanProgressChanged)

public:
    explicit RomLibrary(QObject* parent = nullptr);
    ~RomLibrary() override;

    Q_INVOKABLE void addRomFolder(const QString& path);
    Q_INVOKABLE void removeRomFolder(const QString& path);
    /// Scans all systems (empty list) or only the given system ids.
    Q_INVOKABLE void scan(const QStringList& systemIds = {});
    /// the quick look for new ROMs after start-up: no loading screen
    void scanInBackground();
    /// stops the running scan; nothing changes (no system file is written)
    Q_INVOKABLE void cancelScan();

    /// [{ id, name, installed, isDefault, achievements }] for a system, installed emulators first
    Q_INVOKABLE QVariantList emulatorsFor(const QString& systemId) const;
    Q_INVOKABLE void setEmulator(const QString& systemId, const QString& emulatorId);
    /// a hand-written launch command for the whole system; empty = back to the emulator's
    Q_INVOKABLE void setCustomCommand(const QString& systemId, const QString& command);
    /// Settings > Collections: the system's games come from this folder only (empty = the folders found
    /// by name in the ROM folders again). Rescans that system.
    Q_INVOKABLE void linkFolder(const QString& systemId, const QString& folder);
    /// DECKOS: more than one folder per system (Settings › Systems); the first one picked keeps the
    /// folders found by name. Rescans that system.
    Q_INVOKABLE void addFolder(const QString& systemId, const QString& folder);
    Q_INVOKABLE void removeFolder(const QString& systemId, const QString& folder);
    /// Settings > Emulators > Scan installed emulators: the catalog's emulators installed on the device,
    /// found without any ROM folder: [{ name, package, systems: [system names] }], by name
    Q_INVOKABLE QVariantList installedEmulators();

    // --- DECKOS: Settings › Systems ---------------------------------------------------------------------
    /// every system DeckOS knows (the presets), by name: [{ id, name, shortName, extensions, added, games }]
    Q_INVOKABLE QVariantList presets() const;
    /// lists a preset in Settings › Systems even before it has games; returns its id
    Q_INVOKABLE QString addSystem(const QString& presetId);
    /// a new system of the user's own (no file types or emulator yet); returns its id
    Q_INVOKABLE QString addCustomSystem(const QString& name);
    /// DECKOS: a child of a system: its games join the parent's collection, from their own folders with
    /// their own emulator (e.g. Peanuts Native for a Switch folder of .nup games); returns its id
    Q_INVOKABLE QString addChildSystem(const QString& parentId, const QString& name);
    /// takes a system out of Settings › Systems (a custom one is deleted; its games go with it)
    Q_INVOKABLE void removeSystem(const QString& systemId);
    /// everything Settings › Systems shows and edits for one system (see systemsList() for the basics):
    /// + catalogName, custom, added, extensions, icon, achievements (as set), achievementType (what it
    /// means now), achievementChoices [{ id, name }], depth, trophyFolder, trophyDefaults, emulatorPackage
    Q_INVOKABLE QVariantMap systemInfo(const QString& systemId) const;
    /// "" = the catalog's name
    Q_INVOKABLE void setSystemName(const QString& systemId, const QString& name);
    /// an image shown for the system in Settings › Systems only ("" = none)
    Q_INVOKABLE void setSystemIcon(const QString& systemId, const QString& path);
    /// "auto", "ra", "off", "goldberg", "ps3", "vita", "ps4"
    Q_INVOKABLE void setAchievements(const QString& systemId, const QString& type);
    /// sub-folder levels looked through (0..MAX_SCAN_DEPTH); rescans that system
    Q_INVOKABLE void setScanDepth(const QString& systemId, int depth);
    /// the emulator's data folder its trophies are read from ("" = the usual places)
    Q_INVOKABLE void setTrophyFolder(const QString& systemId, const QString& folder);
    /// a custom system's file types ("iso, chd, .bin")
    Q_INVOKABLE void setCustomExtensions(const QString& systemId, const QString& extensions);
    /// a custom system's emulator: a name and its `am start` arguments (with {file.path}...); the
    /// package is read from "-n <package>/<activity>"
    Q_INVOKABLE void setCustomEmulator(const QString& systemId, const QString& name, const QString& args);
    /// the achievement type in force for a system / a game's system ("ra", "off", "goldberg", "ps3",
    /// "vita", "ps4")
    Q_INVOKABLE QString achievementType(const QString& systemId) const;
    Q_INVOKABLE QString achievementTypeForGame(QObject* game) const;
    /// the trophy folder set for a game's system ("" = the usual places)
    Q_INVOKABLE QString trophyFolderForGame(QObject* game) const;
    /// the catalog system id a game belongs to ("" if none)
    Q_INVOKABLE QString systemIdForGame(QObject* game) const;

    QStringList romFolders() const { return m_rom_folders; }
    bool scanning() const { return m_scanning; }
    const QString& status() const { return m_status; }
    QVariantList systemsList() const;
    bool scanOnStart() const { return m_scan_on_start; }
    void setScanOnStart(bool);
    bool scanForeground() const { return m_scanning && m_foreground; }
    int scanFound() const { return m_found; }
    qreal scanProgress() const { return m_progress_value; }
    const QString& scanSystem() const { return m_scan_system; }

    /// re-reads which emulator apps are installed (Android)
    void refreshEmulators() { refreshInstalled(); emit systemsChanged(); }

    /// <config>/deckos/library - added to the game folders Pegasus reads
    static QString libraryDir();

signals:
    void romFoldersChanged();
    void scanStateChanged();
    void scanProgressChanged();
    void systemsChanged();
    void settingsChanged();
    /// emitted after a scan; `changed` = number of system files written or removed
    void scanFinished(int games, int changed);
    /// DECKOS: a ROM folder that was missing (SD card not ready) is there again
    void storageReady();

private:
    struct SystemState {
        QString emulator;   // chosen emulator id, empty = automatic
        QString command;    // custom command, empty = the emulator's
        int games = 0;
        QStringList folders;
        QStringList links;  // the folders picked for it (Settings › Systems), empty = found by name
        // DECKOS: Settings › Systems
        QString name;         // shown name, empty = the catalog's
        QString icon;         // an image for Settings › Systems
        QString achievements; // "auto" (empty), "ra", "off", "goldberg", "ps3", "vita", "ps4"
        int depth = -1;       // sub-folder levels, -1 = DEFAULT_SCAN_DEPTH
        QString trophyFolder; // the emulator's data folder for trophies, empty = the usual places
        bool added = false;   // added in Settings › Systems: listed even without games
    };

    QStringList m_rom_folders;
    std::map<QString, SystemState> m_systems;
    QJsonArray m_custom_systems; // DECKOS: the user's own systems, in the catalog's format
    QSet<QString> m_installed;
    bool m_scan_on_start = true;
    bool m_scanning = false;
    QString m_status;
    QSet<QString> m_pending_scope; // scan requested while one was running
    bool m_pending = false;
    QFutureWatcher<std::vector<ScannedSystem>> m_watcher;
    QSet<QString> m_running_scope;
    bool m_foreground = false;
    bool m_pending_foreground = false;
    std::shared_ptr<ScanProgress> m_scan_progress; // shared with the scan's thread
    QTimer m_progress_timer;
    QTimer m_storage_timer; // DECKOS: runs while a ROM folder is missing
    QStringList m_storage_missing;
    int m_found = 0;
    qreal m_progress_value = 0.0;
    QString m_scan_system;

    void startScan(const QStringList& systemIds, bool foreground);
    void pollProgress();
    /// DECKOS: tells storage:: which folders the library is made of, and watches for missing ones
    void watchStorage();
    void checkStorage();
    void load();
    void save() const;
    void refreshInstalled();
    /// the system's emulator; with a file type, the best one that takes it (CatalogEmulator::extensions)
    QString chosenEmulator(const CatalogSystem&, const QString& extension = QString()) const;
    QString commandFor(const CatalogSystem&) const;
    bool writeSystemFile(const CatalogSystem&, const ScannedSystem&) const;
    void onScanDone();
    void setStatus(const QString&);
    /// DECKOS: the shown name of a system (the user's, else the catalog's)
    QString displayName(const CatalogSystem&) const;
    /// DECKOS: a custom system's entry in m_custom_systems (-1 if not custom)
    int customIndex(const QString& systemId) const;
    /// DECKOS: a child system's parent id ("" if it isn't one)
    QString parentOf(const QString& systemId) const;
    void applyCustomSystems();
};

} // namespace deckos
