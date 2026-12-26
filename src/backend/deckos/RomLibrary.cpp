// DeckOS
// See RomLibrary.h

#include "RomLibrary.h"

#include "Catalog.h"
#include "RaMatcher.h"
#include "Storage.h"
#include "Log.h"
#include "Paths.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"
#include "utils/PathTools.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>

#ifdef Q_OS_ANDROID
#include <QtAndroidExtras/QAndroidJniEnvironment>
#include <QtAndroidExtras/QAndroidJniObject>
#endif


namespace {
const QString LOGTAG = QStringLiteral("ROM folders");

QString settings_path()
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/rom_library.json");
}

// folders inside system folders that hold artwork etc., not games
bool is_skipped_dir(const QString& name)
{
    static const QSet<QString> names {
        QStringLiteral("media"), QStringLiteral("images"), QStringLiteral("imgs"), QStringLiteral("videos"),
        QStringLiteral("manuals"), QStringLiteral("snaps"), QStringLiteral("snap"), QStringLiteral("screenshots"),
        QStringLiteral("boxart"), QStringLiteral("covers"), QStringLiteral("wheel"), QStringLiteral("marquees"),
        QStringLiteral("titles"), QStringLiteral("downloaded_images"), QStringLiteral("downloaded_media"),
        QStringLiteral("bios"), QStringLiteral("saves"), QStringLiteral("states"), QStringLiteral("cheats"),
    };
    return name.startsWith(QLatin1Char('.')) || names.contains(name.toLower());
}

// DECKOS: a game folder holds one of the system's marker paths ("PS3_GAME/USRDIR/EBOOT.BIN"); SD cards
// ignore case, Android's own storage doesn't, so the usual spellings are tried
bool is_game_folder(const QString& dir, const QStringList& markers)
{
    for (const QString& marker : markers) {
        if (QFileInfo::exists(dir + QLatin1Char('/') + marker)
            || QFileInfo::exists(dir + QLatin1Char('/') + marker.toLower())
            || QFileInfo::exists(dir + QLatin1Char('/') + marker.toUpper()))
            return true;
    }
    return false;
}

// `depth` 1 = the system's folder; its sub-folders are looked through down to `max_depth`
void collect_files(const QString& dir, const QSet<QString>& extensions, int depth, int max_depth, QStringList& out,
                   deckos::ScanProgress* progress, const QStringList& markers = {}, QSet<QString>* folder_games = nullptr)
{
    if (progress && progress->cancel.load())
        return;
    const QFileInfoList entries = QDir(dir).entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& entry : entries) {
        if (entry.isDir()) {
            if (!markers.isEmpty() && folder_games && is_game_folder(entry.absoluteFilePath(), markers)) {
                const QString path = ::clean_abs_path(entry);
                out << path;
                folder_games->insert(path);
                if (progress)
                    progress->files++;
                continue; // its insides are the game's own files
            }
            if (depth < max_depth && !is_skipped_dir(entry.fileName()))
                collect_files(entry.absoluteFilePath(), extensions, depth + 1, max_depth, out, progress, markers, folder_games);
            continue;
        }
        if (entry.fileName().startsWith(QLatin1Char('.')))
            continue;
        if (extensions.contains(entry.suffix().toLower())) {
            out << ::clean_abs_path(entry);
            if (progress)
                progress->files++;
        }
    }
}

// files listed by playlists / cue sheets are parts of another game, not games of their own
QSet<QString> referenced_files(const QStringList& files)
{
    static const QRegularExpression cue_file(QStringLiteral("^\\s*FILE\\s+\"?([^\"]+?)\"?\\s+\\w+\\s*$"),
                                             QRegularExpression::CaseInsensitiveOption);
    QSet<QString> hidden;
    for (const QString& path : files) {
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix != QLatin1String("m3u") && suffix != QLatin1String("cue") && suffix != QLatin1String("gdi"))
            continue;
        QFile file(path);
        if (file.size() > 1024 * 1024 || !file.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        const QDir base = QFileInfo(path).dir();
        QTextStream stream(&file);
        QString line;
        while (stream.readLineInto(&line)) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                continue;
            QString ref;
            if (suffix == QLatin1String("m3u")) {
                ref = line;
            } else if (suffix == QLatin1String("cue")) {
                const QRegularExpressionMatch m = cue_file.match(line);
                if (m.hasMatch())
                    ref = m.captured(1);
            } else { // gdi: "1 0 4 2352 track01.bin 0"
                const QStringList parts = line.split(QRegularExpression(QStringLiteral("\\s+")));
                if (parts.size() >= 5)
                    ref = parts.at(4);
            }
            if (!ref.isEmpty())
                hidden.insert(::clean_abs_path(QFileInfo(base, ref)));
        }
    }
    return hidden;
}

QString metadata_escape(QString value)
{
    // one line per value; Pegasus treats leading spaces as continuation lines
    value.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return value.trimmed();
}
} // namespace


namespace deckos {

std::vector<ScannedSystem> scan_rom_folders(const QStringList& rom_roots, const QSet<QString>& only_systems)
{
    return scan_rom_folders(Catalog::instance(), rom_roots, only_systems);
}

std::vector<ScannedSystem> scan_rom_folders(const Catalog& catalog, const QStringList& rom_roots, const QSet<QString>& only_systems)
{
    return scan_rom_folders(catalog, rom_roots, only_systems, {});
}

std::vector<ScannedSystem> scan_rom_folders(const Catalog& catalog, const QStringList& rom_roots, const QSet<QString>& only_systems,
                                            const std::map<QString, QStringList>& links, ScanProgress* progress,
                                            const std::map<QString, int>& depths)
{

    // system id -> folders holding its games
    std::map<QString, QStringList> targets;
    auto add_target = [&](const CatalogSystem* sys, const QString& dir) {
        if (!sys)
            return;
        if (!only_systems.isEmpty() && !only_systems.contains(sys->id))
            return;
        QStringList& dirs = targets[sys->id];
        if (!dirs.contains(dir))
            dirs << dir;
    };

    for (const QString& root : rom_roots) {
        const QFileInfo root_info(root);
        if (!root_info.isDir())
            continue;
        // the picked folder may itself be a system folder (".../ROMs/snes")
        if (const CatalogSystem* sys = catalog.byFolderName(root_info.fileName())) {
            add_target(sys, ::clean_abs_path(root_info));
            continue;
        }
        const QFileInfoList subdirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
        for (const QFileInfo& sub : subdirs)
            add_target(catalog.byFolderName(sub.fileName()), ::clean_abs_path(sub));
    }

    // DECKOS: folders picked for a system (Settings › Systems / Collections) replace the ones found by name
    for (const auto& link : links) {
        const CatalogSystem* sys = catalog.byId(link.first);
        if (!sys || link.second.isEmpty() || (!only_systems.isEmpty() && !only_systems.contains(sys->id)))
            continue;
        QStringList dirs;
        for (const QString& dir : link.second)
            dirs << ::clean_abs_path(QFileInfo(dir));
        targets[sys->id] = dirs;
    }

    if (progress)
        progress->systemsTotal = static_cast<int>(targets.size());

    std::vector<ScannedSystem> out;
    for (const auto& target : targets) {
        const CatalogSystem* sys = catalog.byId(target.first);
        const QSet<QString> extensions(sys->extensions.cbegin(), sys->extensions.cend());
        if (progress) {
            if (progress->cancel.load())
                return {};
            QMutexLocker locker(&progress->lock);
            progress->currentSystem = sys->name;
        }

        ScannedSystem result;
        result.id = sys->id;
        result.folders = target.second;
        // DECKOS: how many sub-folder levels (Settings › Systems; Peanuts' .nup files sit in title-id folders)
        const auto depth = depths.find(sys->id);
        const int levels = depth != depths.cend() && depth->second >= 0 ? std::min(depth->second, MAX_SCAN_DEPTH)
                                                                         : DEFAULT_SCAN_DEPTH;
        QStringList files;
        for (const QString& dir : target.second)
            collect_files(dir, extensions, 1, 1 + levels, files, progress, sys->gameFolders, &result.folderGames);
        if (progress) {
            if (progress->cancel.load())
                return {};
            progress->systemsDone++;
        }

        const QSet<QString> hidden = referenced_files(files);
        for (const QString& file : files) {
            if (!hidden.contains(file))
                result.files << file;
        }
        result.files.removeDuplicates();
        result.files.sort(Qt::CaseInsensitive);
        out.push_back(std::move(result));
    }
    return out;
}

QStringList game_titles(const QStringList& files, const QSet<QString>& folder_games)
{
    static const QRegularExpression tags(QStringLiteral("\\s*[\\(\\[][^\\)\\]]*[\\)\\]]"));
    static const QRegularExpression article(QStringLiteral("^(.+?), (The|A|An)( - |: |$)"));
    // DECKOS: a file named after its title id ("0100F2C0115B6000.nup" - Peanuts keeps them in per-game
    // folders) or "main" / "eboot"... takes its folder's name, when that one is a real name
    static const QRegularExpression id_like(QStringLiteral("^([0-9a-f]{16}|[a-z]{4}\\d{5}|main|game|eboot|default|index|launch)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    const auto base_name = [&folder_games](const QString& file) {
        if (folder_games.contains(file))
            return QFileInfo(file).fileName();
        const QFileInfo info(file);
        const QString base = info.completeBaseName();
        if (id_like.match(base).hasMatch()) {
            const QString parent = info.dir().dirName();
            if (!parent.isEmpty() && !id_like.match(parent).hasMatch() && !Catalog::instance().byFolderName(parent))
                return parent;
        }
        return base;
    };

    QStringList titles;
    QHash<QString, int> counts;
    for (const QString& file : files) {
        QString title = base_name(file);
        title.remove(tags);
        title = title.trimmed();
        const QRegularExpressionMatch m = article.match(title);
        if (m.hasMatch())
            title = m.captured(2) + QLatin1Char(' ') + m.captured(1) + m.captured(3) + title.mid(m.capturedEnd());
        title = title.trimmed();
        if (title.isEmpty())
            title = base_name(file);
        titles << title;
        counts[title.toLower()]++;
    }
    // two files, same clean name (USA + Europe...): those keep their full names
    for (int i = 0; i < titles.size(); i++) {
        if (counts.value(titles.at(i).toLower()) > 1)
            titles[i] = base_name(files.at(i));
    }
    return titles;
}


RomLibrary::RomLibrary(QObject* parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcher<std::vector<ScannedSystem>>::finished, this, &RomLibrary::onScanDone);
    m_progress_timer.setInterval(120);
    connect(&m_progress_timer, &QTimer::timeout, this, &RomLibrary::pollProgress);
    m_storage_timer.setInterval(3000);
    connect(&m_storage_timer, &QTimer::timeout, this, &RomLibrary::checkStorage);
    load();
    watchStorage();
}

void RomLibrary::watchStorage()
{
    // only folders that gave games: one that never did has nothing to lose
    QStringList known;
    for (const auto& entry : m_systems) {
        if (entry.second.games > 0)
            known << entry.second.folders << entry.second.links;
    }
    QStringList watched;
    for (const QString& root : m_rom_folders) {
        if (std::any_of(known.cbegin(), known.cend(), [&root](const QString& dir) { return storage::is_inside(dir, { root }); }))
            watched << root;
    }
    for (const auto& entry : m_systems) {
        if (entry.second.games > 0)
            watched << entry.second.links;
    }
    watched.removeAll(QStringLiteral("-")); // "no folder picked"
    storage::set_library_folders(watched);
    checkStorage();
}

void RomLibrary::checkStorage()
{
    const QStringList missing = storage::missing_library_folders();
    const bool back = std::any_of(m_storage_missing.cbegin(), m_storage_missing.cend(),
        [&missing](const QString& dir) { return !missing.contains(dir) && QFileInfo(dir).isDir(); });
    if (missing != m_storage_missing) {
        if (!missing.isEmpty())
            Log::warning(LOGTAG, LOGMSG("ROM folders not available right now (SD card?), their games are kept: %1")
                .arg(missing.join(QStringLiteral(", "))));
        m_storage_missing = missing;
    }
    if (missing.isEmpty())
        m_storage_timer.stop();
    else if (!m_storage_timer.isActive())
        m_storage_timer.start();
    if (back) {
        Log::info(LOGTAG, LOGMSG("A ROM folder is back"));
        emit storageReady();
    }
}

void RomLibrary::pollProgress()
{
    if (!m_scan_progress)
        return;
    ScanProgress& p = *m_scan_progress;
    const int total = p.systemsTotal.load();
    const qreal value = total > 0 ? qreal(p.systemsDone.load()) / total : 0.0;
    QString system;
    {
        QMutexLocker locker(&p.lock);
        system = p.currentSystem;
    }
    const int found = p.files.load();
    if (found == m_found && qFuzzyCompare(1.0 + value, 1.0 + m_progress_value) && system == m_scan_system)
        return;
    m_found = found;
    m_progress_value = value;
    m_scan_system = system;
    emit scanProgressChanged();
}

void RomLibrary::cancelScan()
{
    if (!m_scanning || !m_scan_progress)
        return;
    Log::info(LOGTAG, LOGMSG("Scan cancelled"));
    m_scan_progress->cancel = true;
    m_pending = false;
    m_pending_scope.clear();
    setStatus(tr("Cancelling…"));
}

RomLibrary::~RomLibrary()
{
    m_watcher.waitForFinished();
}

QString RomLibrary::libraryDir()
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/library");
}

void RomLibrary::setStatus(const QString& text)
{
    m_status = text;
    emit scanStateChanged();
}


// --- settings ---------------------------------------------------------------------------------------

void RomLibrary::load()
{
    QFile file(settings_path());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& v : root.value(QStringLiteral("romFolders")).toArray())
        m_rom_folders << v.toString();
    m_scan_on_start = root.value(QStringLiteral("scanOnStart")).toBool(true);
    const QJsonObject systems = root.value(QStringLiteral("systems")).toObject();
    for (auto it = systems.begin(); it != systems.end(); ++it) {
        const QJsonObject obj = it.value().toObject();
        SystemState& st = m_systems[it.key()];
        st.emulator = obj.value(QStringLiteral("emulator")).toString();
        st.command = obj.value(QStringLiteral("command")).toString();
        st.games = obj.value(QStringLiteral("games")).toInt();
        for (const QJsonValue& l : obj.value(QStringLiteral("links")).toArray())
            st.links << l.toString();
        if (st.links.isEmpty() && !obj.value(QStringLiteral("link")).toString().isEmpty()) // before 0.1.95
            st.links << obj.value(QStringLiteral("link")).toString();
        for (const QJsonValue& f : obj.value(QStringLiteral("folders")).toArray())
            st.folders << f.toString();
        st.name = obj.value(QStringLiteral("name")).toString();
        st.icon = obj.value(QStringLiteral("icon")).toString();
        st.achievements = obj.value(QStringLiteral("achievements")).toString();
        st.depth = obj.value(QStringLiteral("depth")).toInt(-1);
        st.trophyFolder = obj.value(QStringLiteral("trophyFolder")).toString();
        st.added = obj.value(QStringLiteral("added")).toBool();
    }
    m_custom_systems = root.value(QStringLiteral("customSystems")).toArray();
    applyCustomSystems();
}

void RomLibrary::save() const
{
    QJsonObject systems;
    for (const auto& entry : m_systems) {
        const SystemState& st = entry.second;
        QJsonObject obj;
        if (!st.emulator.isEmpty()) obj.insert(QStringLiteral("emulator"), st.emulator);
        if (!st.command.isEmpty()) obj.insert(QStringLiteral("command"), st.command);
        if (!st.links.isEmpty()) obj.insert(QStringLiteral("links"), QJsonArray::fromStringList(st.links));
        if (!st.name.isEmpty()) obj.insert(QStringLiteral("name"), st.name);
        if (!st.icon.isEmpty()) obj.insert(QStringLiteral("icon"), st.icon);
        if (!st.achievements.isEmpty()) obj.insert(QStringLiteral("achievements"), st.achievements);
        if (st.depth >= 0) obj.insert(QStringLiteral("depth"), st.depth);
        if (!st.trophyFolder.isEmpty()) obj.insert(QStringLiteral("trophyFolder"), st.trophyFolder);
        if (st.added) obj.insert(QStringLiteral("added"), true);
        obj.insert(QStringLiteral("games"), st.games);
        obj.insert(QStringLiteral("folders"), QJsonArray::fromStringList(st.folders));
        systems.insert(entry.first, obj);
    }
    const QJsonObject root {
        { QStringLiteral("romFolders"), QJsonArray::fromStringList(m_rom_folders) },
        { QStringLiteral("scanOnStart"), m_scan_on_start },
        { QStringLiteral("systems"), systems },
        { QStringLiteral("customSystems"), m_custom_systems },
    };
    QDir().mkpath(QFileInfo(settings_path()).absolutePath());
    QSaveFile file(settings_path());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        file.commit();
    }
}

void RomLibrary::setScanOnStart(bool val)
{
    if (m_scan_on_start == val)
        return;
    m_scan_on_start = val;
    save();
    emit settingsChanged();
}

void RomLibrary::addRomFolder(const QString& path)
{
    const QString clean = ::clean_abs_path(QFileInfo(path));
    if (clean.isEmpty() || m_rom_folders.contains(clean))
        return;
    m_rom_folders << clean;
    save();
    watchStorage();
    emit romFoldersChanged();
    scan();
}

void RomLibrary::removeRomFolder(const QString& path)
{
    if (!m_rom_folders.removeAll(path))
        return;
    save();
    watchStorage();
    emit romFoldersChanged();
    scan(); // drops the systems that were only in that folder
}


// --- emulators --------------------------------------------------------------------------------------

void RomLibrary::refreshInstalled()
{
#ifdef Q_OS_ANDROID
    m_installed.clear();
    QAndroidJniEnvironment jni_env;
    const auto list_raw = QAndroidJniObject::callStaticObjectMethod(
        "org/pegasus_frontend/android/MainActivity", "appList", "()[Lorg/pegasus_frontend/android/App;");
    const auto list = list_raw.object<jobjectArray>();
    if (!list)
        return;
    const jsize count = jni_env->GetArrayLength(list);
    for (jsize i = 0; i < count; i++) {
        const QAndroidJniObject app = jni_env->GetObjectArrayElement(list, i);
        m_installed.insert(app.callObjectMethod<jstring>("packageName").toString());
    }
#endif
}

QString RomLibrary::chosenEmulator(const CatalogSystem& sys, const QString& extension) const
{
    const auto it = m_systems.find(sys.id);
    if (it != m_systems.cend() && !it->second.emulator.isEmpty()) {
        const CatalogEmulator* picked = sys.emulator(it->second.emulator);
        if (picked && picked->takes(extension))
            return picked->id;
    }

    // automatic: an installed default (RetroArch's recommended core; 64-bit RetroArch before the others)
    // > the installed emulator marked recommended > another installed one that's still developed and
    // not a spoofed build > any installed > the recommended / default one (shown as "Not installed").
    // With a file type, only the emulators that take it (a .steam id: GameNative, not Winlator).
    const auto installed = [this](const CatalogEmulator& e) { return m_installed.contains(e.package); };
    // those made for the type (it's in their list) before those that take everything
    QVector<const CatalogEmulator*> fit;
    for (const CatalogEmulator& emu : sys.emulators)
        if (!extension.isEmpty() && emu.extensions.contains(extension)) fit << &emu;
    for (const CatalogEmulator& emu : sys.emulators)
        if (emu.takes(extension) && !fit.contains(&emu)) fit << &emu;
    for (const CatalogEmulator* emu : fit)
        if (emu->isDefault && installed(*emu) && emu->package == QLatin1String("com.retroarch.aarch64")) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (emu->isDefault && installed(*emu) && !emu->variant) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (emu->recommended && installed(*emu)) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (installed(*emu) && !emu->deprecated && !emu->variant) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (installed(*emu)) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (emu->recommended) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (emu->isDefault && emu->package == QLatin1String("com.retroarch.aarch64")) return emu->id;
    for (const CatalogEmulator* emu : fit)
        if (emu->isDefault && !emu->variant) return emu->id;
    return fit.isEmpty() ? QString() : fit.first()->id;
}

QString RomLibrary::commandFor(const CatalogSystem& sys) const
{
    const auto it = m_systems.find(sys.id);
    if (it != m_systems.cend() && !it->second.command.isEmpty())
        return it->second.command;
    const CatalogEmulator* emu = sys.emulator(chosenEmulator(sys));
    return emu ? launch_command(*emu) : QString();
}

QVariantList RomLibrary::emulatorsFor(const QString& system_id) const
{
    const CatalogSystem* sys = Catalog::instance().byId(system_id);
    if (!sys)
        return {};
    // installed first (recommended, then still developed), then the rest the same way; variants (spoofed
    // builds, 32-bit RetroArch) marked so the page can hide them while they aren't installed
    QVariantList out;
    for (const CatalogEmulator& emu : sys->emulators) {
        out << QVariantMap {
            { QStringLiteral("id"), emu.id },
            { QStringLiteral("name"), emu.name },
            { QStringLiteral("package"), emu.package },
            { QStringLiteral("installed"), m_installed.contains(emu.package) },
            { QStringLiteral("isDefault"), emu.isDefault },
            { QStringLiteral("achievements"), emu.achievements },
            { QStringLiteral("retroArch"), emu.retroArch },
            { QStringLiteral("recommended"), emu.recommended },
            { QStringLiteral("deprecated"), emu.deprecated },
            { QStringLiteral("variant"), emu.variant },
            { QStringLiteral("note"), emu.note },
            { QStringLiteral("extensions"), emu.extensions },
        };
    }
    const auto rank = [](const QVariant& v) {
        const QVariantMap m = v.toMap();
        return (m.value(QStringLiteral("installed")).toBool() ? 0 : 8)
             + (m.value(QStringLiteral("recommended")).toBool() ? 0 : 2)
             + (m.value(QStringLiteral("deprecated")).toBool() || m.value(QStringLiteral("variant")).toBool() ? 4 : 0)
             + (m.value(QStringLiteral("retroArch")).toBool() ? 1 : 0);
    };
    std::stable_sort(out.begin(), out.end(), [&rank](const QVariant& a, const QVariant& b) { return rank(a) < rank(b); });
    return out;
}

void RomLibrary::setEmulator(const QString& system_id, const QString& emulator_id)
{
    m_systems[system_id].emulator = emulator_id;
    save();
    emit systemsChanged();
    scan({ system_id }); // rewrites that system's file with the new command
}

void RomLibrary::setCustomCommand(const QString& system_id, const QString& command)
{
    m_systems[system_id].command = command.trimmed();
    save();
    emit systemsChanged();
    scan({ system_id });
}

QVariantList RomLibrary::systemsList() const
{
    const Catalog& catalog = Catalog::instance();
    QVariantList out;
    for (const auto& entry : m_systems) {
        const SystemState& st = entry.second;
        const CatalogSystem* sys = catalog.byId(entry.first);
        if (!sys || (st.games == 0 && !st.added))
            continue;
        const CatalogEmulator* emu = sys->emulator(chosenEmulator(*sys));
        out << QVariantMap {
            { QStringLiteral("id"), sys->id },
            { QStringLiteral("name"), displayName(*sys) },
            { QStringLiteral("shortName"), sys->shortName },
            { QStringLiteral("games"), st.games },
            { QStringLiteral("folders"), st.folders },
            { QStringLiteral("emulatorId"), emu ? emu->id : QString() },
            { QStringLiteral("emulatorName"), emu ? emu->name : QString() },
            { QStringLiteral("installed"), emu && m_installed.contains(emu->package) },
            { QStringLiteral("automatic"), st.emulator.isEmpty() },
            { QStringLiteral("command"), commandFor(*sys) },
            { QStringLiteral("customCommand"), st.command },
            { QStringLiteral("link"), st.links.value(0) },
            { QStringLiteral("links"), st.links },
            // DECKOS: Settings › Systems
            { QStringLiteral("icon"), st.icon },
            { QStringLiteral("added"), st.added },
            { QStringLiteral("custom"), customIndex(sys->id) >= 0 },
            { QStringLiteral("parent"), parentOf(sys->id) },
            { QStringLiteral("achievementType"), achievementType(sys->id) },
        };
    }
    return out;
}

QString RomLibrary::displayName(const CatalogSystem& sys) const
{
    const auto it = m_systems.find(sys.id);
    return it != m_systems.cend() && !it->second.name.isEmpty() ? it->second.name : sys.name;
}


// --- DECKOS: Settings › Systems -------------------------------------------------------------------------

namespace {
const QStringList& achievement_types()
{
    static const QStringList types { QStringLiteral("auto"), QStringLiteral("ra"), QStringLiteral("off"), QStringLiteral("goldberg"),
                                     QStringLiteral("ps3"), QStringLiteral("vita"), QStringLiteral("ps4") };
    return types;
}

QString achievement_type_name(const QString& type)
{
    if (type == QLatin1String("ra")) return QObject::tr("RetroAchievements");
    if (type == QLatin1String("off")) return QObject::tr("Off");
    if (type == QLatin1String("goldberg")) return QObject::tr("Steam (GoldBerg, offline)");
    if (type == QLatin1String("ps3")) return QObject::tr("PS3 trophies (ARMSX3 / RPCS3)");
    if (type == QLatin1String("vita")) return QObject::tr("PS Vita trophies (Vita3K)");
    if (type == QLatin1String("ps4")) return QObject::tr("PS4 trophies (shadPS4 / Bachata)");
    return QObject::tr("Automatic");
}

QString slug(const QString& name)
{
    QString out;
    for (const QChar ch : name.toLower()) {
        if (ch.isLetterOrNumber() && ch.unicode() < 128)
            out += ch;
        else if (!out.endsWith(QLatin1Char('-')) && !out.isEmpty())
            out += QLatin1Char('-');
    }
    while (out.endsWith(QLatin1Char('-')))
        out.chop(1);
    return out.isEmpty() ? QStringLiteral("system") : out;
}
} // namespace

int RomLibrary::customIndex(const QString& system_id) const
{
    for (int i = 0; i < m_custom_systems.size(); i++) {
        if (m_custom_systems.at(i).toObject().value(QStringLiteral("id")).toString() == system_id)
            return i;
    }
    return -1;
}

void RomLibrary::applyCustomSystems()
{
    Catalog::setUserSystems(m_custom_systems);
}

QVariantList RomLibrary::presets() const
{
    QVariantList out;
    for (const CatalogSystem& sys : Catalog::builtIn().systems()) {
        const auto st = m_systems.find(sys.id);
        out << QVariantMap {
            { QStringLiteral("id"), sys.id },
            { QStringLiteral("name"), sys.name },
            { QStringLiteral("shortName"), sys.shortName },
            { QStringLiteral("extensions"), sys.extensions },
            { QStringLiteral("added"), st != m_systems.cend() && (st->second.added || st->second.games > 0) },
            { QStringLiteral("games"), st != m_systems.cend() ? st->second.games : 0 },
        };
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("name")).toString(),
                                           b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

QString RomLibrary::addSystem(const QString& preset_id)
{
    if (!Catalog::instance().byId(preset_id))
        return QString();
    m_systems[preset_id].added = true;
    save();
    emit systemsChanged();
    return preset_id;
}

QString RomLibrary::addCustomSystem(const QString& name)
{
    const QString clean = name.trimmed().isEmpty() ? tr("My system") : name.trimmed();
    QString id = QStringLiteral("custom-") + slug(clean);
    for (int n = 2; Catalog::instance().byId(id); n++)
        id = QStringLiteral("custom-") + slug(clean) + QLatin1Char('-') + QString::number(n);
    m_custom_systems.append(QJsonObject {
        { QStringLiteral("id"), id },
        { QStringLiteral("name"), clean },
        { QStringLiteral("shortName"), clean },
        { QStringLiteral("folders"), QJsonArray { clean } },
        { QStringLiteral("extensions"), QJsonArray() },
        { QStringLiteral("emulators"), QJsonArray() },
    });
    applyCustomSystems();
    m_systems[id].added = true;
    save();
    Log::info(LOGTAG, LOGMSG("Custom system `%1` added").arg(id));
    emit systemsChanged();
    return id;
}

QString RomLibrary::parentOf(const QString& system_id) const
{
    const int index = customIndex(system_id);
    return index < 0 ? QString() : m_custom_systems.at(index).toObject().value(QStringLiteral("parent")).toString();
}

QString RomLibrary::addChildSystem(const QString& parent_id, const QString& name)
{
    const CatalogSystem* parent = Catalog::instance().byId(parent_id);
    if (!parent || !parentOf(parent_id).isEmpty()) // no grandchildren: a child's games join its parent
        return QString();
    const QString clean = name.trimmed().isEmpty() ? displayName(*parent) + tr(" (more)") : name.trimmed();
    const QString base = QStringLiteral("child-") + parent_id + QLatin1Char('-') + slug(clean);
    QString id = base;
    for (int n = 2; Catalog::instance().byId(id); n++)
        id = base + QLatin1Char('-') + QString::number(n);
    QJsonArray extensions;
    for (const QString& ext : parent->extensions)
        extensions.append(ext);
    QJsonArray emulators; // the parent's, so one of them can be picked; a custom one can be added
    for (const CatalogEmulator& e : parent->emulators) {
        QJsonArray emu_ext;
        for (const QString& ext : e.extensions)
            emu_ext.append(ext);
        emulators.append(QJsonObject {
            { QStringLiteral("id"), e.id }, { QStringLiteral("name"), e.name },
            { QStringLiteral("package"), e.package }, { QStringLiteral("args"), e.args },
            { QStringLiteral("isDefault"), e.isDefault }, { QStringLiteral("retroArch"), e.retroArch },
            { QStringLiteral("achievements"), e.achievements }, { QStringLiteral("recommended"), e.recommended },
            { QStringLiteral("deprecated"), e.deprecated }, { QStringLiteral("variant"), e.variant },
            { QStringLiteral("note"), e.note }, { QStringLiteral("extensions"), emu_ext },
        });
    }
    m_custom_systems.append(QJsonObject {
        { QStringLiteral("id"), id },
        { QStringLiteral("name"), clean },
        { QStringLiteral("shortName"), clean },
        { QStringLiteral("parent"), parent_id },
        { QStringLiteral("folders"), QJsonArray() }, // its games come from the folders picked for it only
        { QStringLiteral("extensions"), extensions },
        { QStringLiteral("emulators"), emulators },
        { QStringLiteral("raConsoleId"), parent->raConsoleId },
    });
    applyCustomSystems();
    SystemState& st = m_systems[id];
    st.added = true;
    st.links = QStringList { QStringLiteral("-") }; // no folder until one is picked
    const auto pst = m_systems.find(parent_id);
    if (pst != m_systems.cend())
        st.achievements = pst->second.achievements;
    save();
    Log::info(LOGTAG, LOGMSG("Child system `%1` added to `%2`").arg(id, parent_id));
    emit systemsChanged();
    return id;
}

void RomLibrary::removeSystem(const QString& system_id)
{
    // DECKOS: a system's children go with it
    QStringList children;
    for (const QJsonValue& v : m_custom_systems)
        if (v.toObject().value(QStringLiteral("parent")).toString() == system_id)
            children << v.toObject().value(QStringLiteral("id")).toString();
    for (const QString& child : children)
        removeSystem(child);

    const int custom = customIndex(system_id);
    if (custom >= 0) {
        m_custom_systems.removeAt(custom);
        applyCustomSystems();
        m_systems.erase(system_id);
        QFile::remove(libraryDir() + QLatin1Char('/') + system_id + QStringLiteral(".metadata.pegasus.txt"));
        save();
        emit systemsChanged();
        emit scanFinished(0, 1); // its games are gone: the library reloads
        return;
    }
    auto it = m_systems.find(system_id);
    if (it == m_systems.end())
        return;
    it->second.added = false;
    save();
    emit systemsChanged();
}

QVariantMap RomLibrary::systemInfo(const QString& system_id) const
{
    QVariantMap out;
    const CatalogSystem* sys = Catalog::instance().byId(system_id);
    if (!sys)
        return out;
    const auto it = m_systems.find(system_id);
    const SystemState st = it != m_systems.cend() ? it->second : SystemState();
    const CatalogEmulator* emu = sys->emulator(chosenEmulator(*sys));
    const int custom = customIndex(system_id);
    QVariantList choices;
    for (const QString& type : achievement_types())
        choices << QVariantMap { { QStringLiteral("id"), type }, { QStringLiteral("name"), achievement_type_name(type) } };
    out.insert(QStringLiteral("id"), sys->id);
    out.insert(QStringLiteral("name"), displayName(*sys));
    out.insert(QStringLiteral("catalogName"), sys->name);
    out.insert(QStringLiteral("shortName"), sys->shortName);
    out.insert(QStringLiteral("custom"), custom >= 0);
    out.insert(QStringLiteral("parent"), parentOf(system_id));
    {
        const CatalogSystem* p = Catalog::instance().byId(parentOf(system_id));
        out.insert(QStringLiteral("parentName"), p ? displayName(*p) : QString());
    }
    out.insert(QStringLiteral("added"), st.added);
    out.insert(QStringLiteral("games"), st.games);
    out.insert(QStringLiteral("folders"), st.folders);
    out.insert(QStringLiteral("link"), st.links.value(0));
    out.insert(QStringLiteral("links"), st.links);
    out.insert(QStringLiteral("extensions"), sys->extensions);
    out.insert(QStringLiteral("emulatorId"), emu ? emu->id : QString());
    out.insert(QStringLiteral("emulatorName"), emu ? emu->name : QString());
    out.insert(QStringLiteral("emulatorPackage"), emu ? emu->package : QString());
    out.insert(QStringLiteral("emulatorArgs"), emu ? emu->args : QString());
    out.insert(QStringLiteral("installed"), emu && m_installed.contains(emu->package));
    out.insert(QStringLiteral("automatic"), st.emulator.isEmpty());
    out.insert(QStringLiteral("command"), commandFor(*sys));
    out.insert(QStringLiteral("customCommand"), st.command);
    out.insert(QStringLiteral("icon"), st.icon);
    out.insert(QStringLiteral("achievements"), st.achievements.isEmpty() ? QStringLiteral("auto") : st.achievements);
    out.insert(QStringLiteral("achievementType"), achievementType(system_id));
    out.insert(QStringLiteral("achievementName"), achievement_type_name(st.achievements.isEmpty() ? QStringLiteral("auto") : st.achievements));
    out.insert(QStringLiteral("achievementTypeName"), achievement_type_name(achievementType(system_id)));
    out.insert(QStringLiteral("achievementChoices"), choices);
    out.insert(QStringLiteral("depth"), st.depth >= 0 ? st.depth : DEFAULT_SCAN_DEPTH);
    out.insert(QStringLiteral("maxDepth"), MAX_SCAN_DEPTH);
    out.insert(QStringLiteral("trophyFolder"), st.trophyFolder);
    out.insert(QStringLiteral("raConsoleId"), sys->raConsoleId > 0 ? sys->raConsoleId : ra_console_for(sys->id, sys->name));
    return out;
}

void RomLibrary::setSystemName(const QString& system_id, const QString& name)
{
    if (!Catalog::instance().byId(system_id))
        return;
    m_systems[system_id].name = name.trimmed();
    save();
    emit systemsChanged();
    scan({ system_id }); // the collection's name is in its metadata file
}

void RomLibrary::setSystemIcon(const QString& system_id, const QString& path)
{
    m_systems[system_id].icon = path.trimmed();
    save();
    emit systemsChanged();
}

void RomLibrary::setAchievements(const QString& system_id, const QString& type)
{
    if (!achievement_types().contains(type))
        return;
    m_systems[system_id].achievements = type == QLatin1String("auto") ? QString() : type;
    save();
    emit systemsChanged();
}

void RomLibrary::setScanDepth(const QString& system_id, int depth)
{
    m_systems[system_id].depth = std::max(0, std::min(depth, MAX_SCAN_DEPTH));
    save();
    emit systemsChanged();
    scan({ system_id });
}

void RomLibrary::setTrophyFolder(const QString& system_id, const QString& folder)
{
    m_systems[system_id].trophyFolder = folder.trimmed();
    save();
    emit systemsChanged();
}

void RomLibrary::setCustomExtensions(const QString& system_id, const QString& extensions)
{
    const int index = customIndex(system_id);
    if (index < 0)
        return;
    QJsonArray list;
    for (QString ext : extensions.split(QRegularExpression(QStringLiteral("[\\s,;]+")), Qt::SkipEmptyParts)) {
        while (ext.startsWith(QLatin1Char('.')) || ext.startsWith(QLatin1Char('*')))
            ext.remove(0, 1);
        ext = ext.toLower();
        if (!ext.isEmpty() && !list.contains(ext))
            list.append(ext);
    }
    QJsonObject obj = m_custom_systems.at(index).toObject();
    obj.insert(QStringLiteral("extensions"), list);
    m_custom_systems.replace(index, obj);
    applyCustomSystems();
    save();
    emit systemsChanged();
    scan({ system_id });
}

void RomLibrary::setCustomEmulator(const QString& system_id, const QString& name, const QString& args)
{
    const int index = customIndex(system_id);
    if (index < 0)
        return;
    QString clean = args.trimmed();
    if (clean.startsWith(QLatin1String("am start ")))
        clean = clean.mid(9).trimmed();
    static const QRegularExpression component(QStringLiteral("-n\\s+([A-Za-z0-9_.]+)/"));
    const QRegularExpressionMatch m = component.match(clean);
    QJsonArray emulators;
    if (!clean.isEmpty()) {
        emulators.append(QJsonObject {
            { QStringLiteral("id"), system_id + QStringLiteral(".custom") },
            { QStringLiteral("name"), name.trimmed().isEmpty() ? tr("My emulator") : name.trimmed() },
            { QStringLiteral("package"), m.hasMatch() ? m.captured(1) : QString() },
            { QStringLiteral("args"), clean },
            { QStringLiteral("isDefault"), true },
        });
    }
    QJsonObject obj = m_custom_systems.at(index).toObject();
    const bool child = !obj.value(QStringLiteral("parent")).toString().isEmpty();
    if (child) { // the parent's emulators stay; the custom one is added (and picked)
        QJsonArray kept;
        for (const QJsonValue& v : obj.value(QStringLiteral("emulators")).toArray())
            if (v.toObject().value(QStringLiteral("id")).toString() != system_id + QStringLiteral(".custom"))
                kept.append(v);
        for (const QJsonValue& v : emulators)
            kept.append(v);
        emulators = kept;
    }
    obj.insert(QStringLiteral("emulators"), emulators);
    m_custom_systems.replace(index, obj);
    applyCustomSystems();
    m_systems[system_id].emulator = child && !clean.isEmpty() ? system_id + QStringLiteral(".custom") : QString();
    save();
    emit systemsChanged();
    scan({ system_id });
}

QString RomLibrary::achievementType(const QString& system_id) const
{
    const auto it = m_systems.find(system_id);
    const QString set = it != m_systems.cend() ? it->second.achievements : QString();
    if (!set.isEmpty() && set != QLatin1String("auto"))
        return set;
    // automatic: Steam games through GoldBerg, PlayStation 3 / Vita / 4 through the emulators' trophies,
    // the rest through RetroAchievements
    if (system_id == QLatin1String("windows")) return QStringLiteral("goldberg");
    if (system_id == QLatin1String("ps3")) return QStringLiteral("ps3");
    if (system_id == QLatin1String("vita")) return QStringLiteral("vita");
    if (system_id == QLatin1String("ps4")) return QStringLiteral("ps4");
    return QStringLiteral("ra");
}

QString RomLibrary::systemIdForGame(QObject* game_obj) const
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return QString();
    // DeckOS's own metadata files name the collection by the system's id ("shortname: windows");
    // others (Pegasus / ES-DE metadata) by a folder-like short name
    for (const model::Collection* c : game->collectionsModel()->entries()) {
        if (Catalog::instance().byId(c->shortName()))
            return c->shortName();
    }
    for (const model::Collection* c : game->collectionsModel()->entries()) {
        if (const CatalogSystem* sys = Catalog::instance().byFolderName(c->shortName()))
            return sys->id;
        if (const CatalogSystem* sys = Catalog::instance().byFolderName(c->name()))
            return sys->id;
    }
    return QString();
}

QString RomLibrary::achievementTypeForGame(QObject* game) const
{
    const QString id = systemIdForGame(game);
    return id.isEmpty() ? QStringLiteral("ra") : achievementType(id);
}

QString RomLibrary::trophyFolderForGame(QObject* game) const
{
    const auto it = m_systems.find(systemIdForGame(game));
    return it != m_systems.cend() ? it->second.trophyFolder : QString();
}


// --- scanning ---------------------------------------------------------------------------------------

void RomLibrary::scan(const QStringList& system_ids)
{
    startScan(system_ids, true);
}

void RomLibrary::scanInBackground()
{
    startScan({}, false);
}

void RomLibrary::startScan(const QStringList& system_ids, bool foreground)
{
    const QSet<QString> scope(system_ids.cbegin(), system_ids.cend());
    if (m_scanning) {
        // run again afterwards; an empty scope means everything
        if (scope.isEmpty() || (m_pending && m_pending_scope.isEmpty()))
            m_pending_scope.clear();
        else
            m_pending_scope.unite(scope);
        m_pending = true;
        m_pending_foreground = m_pending_foreground || foreground;
        if (foreground && !m_foreground) { // the user is waiting for it now: show the loading screen
            m_foreground = true;
            emit scanStateChanged();
        }
        return;
    }
    if (m_rom_folders.isEmpty() && m_systems.empty())
        return;

    refreshInstalled();
    m_running_scope = scope;
    m_scanning = true;
    m_foreground = foreground;
    m_found = 0;
    m_progress_value = 0.0;
    m_scan_system.clear();
    m_scan_progress = std::make_shared<ScanProgress>();
    m_progress_timer.start();
    emit scanProgressChanged();
    setStatus(scope.isEmpty() ? tr("Scanning your ROM folders…") : tr("Rescanning…"));

    const QStringList roots = m_rom_folders;
    std::map<QString, QStringList> links;
    std::map<QString, int> depths;
    for (const auto& entry : m_systems) {
        if (!entry.second.links.isEmpty())
            links.emplace(entry.first, entry.second.links);
        if (entry.second.depth >= 0)
            depths.emplace(entry.first, entry.second.depth);
    }
    std::shared_ptr<ScanProgress> progress = m_scan_progress;
    const Catalog* catalog = &Catalog::instance(); // (kept alive while the user edits systems)
    m_watcher.setFuture(QtConcurrent::run([catalog, roots, scope, links, progress, depths]() {
        // DECKOS: before and after, a card can come or go in the middle of it
        QStringList missing = storage::missing_library_folders();
        auto found = scan_rom_folders(*catalog, roots, scope, links, progress.get(), depths);
        missing << storage::missing_library_folders();
        QMutexLocker locker(&progress->lock);
        progress->missing = missing;
        return found;
    }));
}

QVariantList RomLibrary::installedEmulators()
{
    refreshInstalled();
    struct Found {
        QString name;
        QStringList systems;
    };
    std::map<QString, Found> by_package;
    for (const CatalogSystem& sys : Catalog::instance().systems()) {
        for (const CatalogEmulator& emu : sys.emulators) {
            if (!m_installed.contains(emu.package))
                continue;
            Found& found = by_package[emu.package];
            if (found.name.isEmpty())
                found.name = emu.retroArch ? QStringLiteral("RetroArch") : emu.name;
            if (!found.systems.contains(sys.name))
                found.systems << sys.name;
        }
    }
    QVariantList out;
    for (const auto& entry : by_package) {
        out << QVariantMap {
            { QStringLiteral("name"), entry.second.name },
            { QStringLiteral("package"), entry.first },
            { QStringLiteral("systems"), entry.second.systems },
        };
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("name")).toString(),
                                           b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    Log::info(LOGTAG, LOGMSG("%1 emulators installed").arg(out.size()));
    emit systemsChanged(); // "Not installed" marks may have changed too
    return out;
}

void RomLibrary::linkFolder(const QString& system_id, const QString& folder)
{
    if (!Catalog::instance().byId(system_id))
        return;
    SystemState& st = m_systems[system_id];
    const QString clean = folder.isEmpty() ? QString() : ::clean_abs_path(QFileInfo(folder));
    const QStringList next = clean.isEmpty() ? QStringList() : QStringList { clean };
    if (st.links == next)
        return;
    st.links = next;
    Log::info(LOGTAG, clean.isEmpty() ? LOGMSG("`%1` uses the folders found by name again").arg(system_id)
                                      : LOGMSG("`%1` linked to `%2`").arg(system_id, clean));
    save();
    emit systemsChanged();
    scan({ system_id });
}

void RomLibrary::addFolder(const QString& system_id, const QString& folder)
{
    if (!Catalog::instance().byId(system_id) || folder.isEmpty())
        return;
    SystemState& st = m_systems[system_id];
    const QString clean = ::clean_abs_path(QFileInfo(folder));
    if (st.links.contains(clean))
        return;
    // the first folder picked by hand: the ones found by name stay in (as picked folders)
    if (st.links.isEmpty()) {
        for (const QString& f : st.folders)
            if (!st.links.contains(f)) st.links << f;
    }
    st.links.removeAll(QStringLiteral("-")); // "no folder" until now
    st.links << clean;
    Log::info(LOGTAG, LOGMSG("`%1` also reads `%2`").arg(system_id, clean));
    save();
    emit systemsChanged();
    scan({ system_id });
}

void RomLibrary::removeFolder(const QString& system_id, const QString& folder)
{
    auto it = m_systems.find(system_id);
    if (it == m_systems.end())
        return;
    SystemState& st = it->second;
    if (st.links.isEmpty())
        st.links = st.folders; // folders found by name become picked ones, minus this one
    if (!st.links.removeAll(folder))
        return;
    if (st.links.isEmpty())
        st.links << QStringLiteral("-"); // nothing picked any more: no folder (not "found by name" again)
    save();
    emit systemsChanged();
    scan({ system_id });
}

bool RomLibrary::writeSystemFile(const CatalogSystem& sys, const ScannedSystem& scanned) const
{
    const QString path = libraryDir() + QLatin1Char('/') + sys.id + QStringLiteral(".metadata.pegasus.txt");

    if (scanned.files.isEmpty())
        return QFile::exists(path) && QFile::remove(path);

    QString text;
    QTextStream out(&text);
    // DECKOS: a child system's games join its parent's collection (Pegasus merges collections of the same
    // name), each with the child's own launch command
    const CatalogSystem* parent = Catalog::instance().byId(parentOf(sys.id));
    const QString command = commandFor(sys);
    out << "# Generated by DeckOS from your ROM folders - rewritten on every scan, do not edit.\n"
        << "# Change the emulator or its command in DeckOS: Settings > Emulators.\n"
        << "collection: " << metadata_escape(displayName(parent ? *parent : sys)) << '\n';
    if (!parent) {
        out << "shortname: " << sys.id << '\n';
        if (!command.isEmpty())
            out << "launch: " << metadata_escape(command) << '\n';
    }
    out << "x-deckos-emulator: " << chosenEmulator(sys) << '\n';
    if (sys.raConsoleId > 0)
        out << "x-ra-console: " << sys.raConsoleId << '\n';

    // DECKOS: a file the system's emulator doesn't take (a .steam app id in a Windows folder run by
    // Winlator) gets its own command: the best emulator for its type. A custom command is for every game.
    const auto st = m_systems.find(sys.id);
    const bool custom = st != m_systems.cend() && !st->second.command.isEmpty();
    const CatalogEmulator* main_emu = sys.emulator(chosenEmulator(sys));
    QHash<QString, QString> by_type; // extension -> command ("" = the system's)
    const auto command_for_type = [&](const QString& ext) -> QString {
        if (custom || !main_emu || main_emu->takes(ext))
            return QString();
        const auto known = by_type.constFind(ext);
        if (known != by_type.cend())
            return known.value();
        const CatalogEmulator* emu = sys.emulator(chosenEmulator(sys, ext));
        const QString cmd = emu && emu != main_emu && emu->takes(ext) ? launch_command(*emu) : QString();
        by_type.insert(ext, cmd);
        return cmd;
    };

    const QStringList titles = game_titles(scanned.files, scanned.folderGames);
    for (int i = 0; i < scanned.files.size(); i++) {
        const QString& file = scanned.files.at(i);
        out << '\n'
            << "game: " << metadata_escape(titles.at(i)) << '\n'
            << "file: " << file << '\n';
        const QString own = command_for_type(scanned.folderGames.contains(file) ? QString() : QFileInfo(file).suffix().toLower());
        if (!own.isEmpty())
            out << "launch: " << metadata_escape(own) << '\n';
        else if (parent && !command.isEmpty())
            out << "launch: " << metadata_escape(command) << '\n';
    }
    out.flush();

    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && QString::fromUtf8(current.readAll()) == text)
        return false; // unchanged: keep the file (and the game index cache) as it is
    current.close();

    QDir().mkpath(libraryDir());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit()) {
        Log::warning(LOGTAG, LOGMSG("Could not write `%1`").arg(path));
        return false;
    }
    return true;
}

void RomLibrary::onScanDone()
{
    const Catalog& catalog = Catalog::instance();
    const std::vector<ScannedSystem> results = m_watcher.result();

    m_progress_timer.stop();
    pollProgress();
    const bool cancelled = m_scan_progress && m_scan_progress->cancel.load();
    QStringList missing;
    if (m_scan_progress) {
        QMutexLocker locker(&m_scan_progress->lock);
        missing = m_scan_progress->missing;
    }
    // DECKOS: a system with games on a card that isn't there keeps its file and its games. It used to be
    // removed from the library, and its collection was gone until a later start found the card in time.
    const auto held = [&missing, this](const QString& id) {
        const auto it = m_systems.find(id);
        if (missing.isEmpty() || it == m_systems.cend())
            return false;
        const QStringList folders = it->second.folders + it->second.links;
        return std::any_of(folders.cbegin(), folders.cend(), [&missing](const QString& dir) { return storage::is_inside(dir, missing); });
    };
    m_scan_progress.reset();
    if (cancelled) { // nothing it found is used: every system file stays as it was
        m_scanning = false;
        m_foreground = false;
        m_pending = false;
        m_pending_foreground = false;
        m_pending_scope.clear();
        setStatus(tr("Scan cancelled - nothing was changed"));
        return;
    }

    QSet<QString> seen;
    int games = 0;
    int changed = 0;
    for (const ScannedSystem& result : results) {
        const CatalogSystem* sys = catalog.byId(result.id);
        if (!sys)
            continue;
        seen.insert(result.id);
        if (held(result.id)) {
            games += m_systems[result.id].games;
            continue;
        }
        SystemState& st = m_systems[result.id];
        st.games = result.files.size();
        st.folders = result.folders;
        games += st.games;
        if (writeSystemFile(*sys, result))
            changed++;
    }

    // systems in scope that were not found any more (folder removed or emptied)
    for (auto& entry : m_systems) {
        if (seen.contains(entry.first))
            continue;
        if (!m_running_scope.isEmpty() && !m_running_scope.contains(entry.first))
            continue;
        if (held(entry.first)) {
            games += entry.second.games;
            continue;
        }
        entry.second.games = 0;
        entry.second.folders.clear();
        const CatalogSystem* sys = catalog.byId(entry.first);
        if (sys && writeSystemFile(*sys, ScannedSystem { entry.first, {}, {}, {} }))
            changed++;
    }

    save();
    watchStorage();
    m_scanning = false;
    const bool foreground = m_foreground;
    m_foreground = false;
    int total = 0;
    int system_count = 0;
    for (const auto& entry : m_systems) {
        total += entry.second.games;
        if (entry.second.games > 0)
            system_count++;
    }
    setStatus(tr("%1 games in %2 systems").arg(total).arg(system_count));
    Log::info(LOGTAG, LOGMSG("%1 games in %2 systems, %3 system files updated").arg(total).arg(system_count).arg(changed));
    emit systemsChanged();
    emit scanFinished(games, changed);

    if (m_pending) {
        m_pending = false;
        const QStringList scope(m_pending_scope.cbegin(), m_pending_scope.cend());
        m_pending_scope.clear();
        const bool next_foreground = m_pending_foreground || foreground;
        m_pending_foreground = false;
        startScan(scope, next_foreground);
    }
}

} // namespace deckos
