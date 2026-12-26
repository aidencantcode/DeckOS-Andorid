// DeckOS
// See StorageUsage.h

#include "StorageUsage.h"

#include "GameFiles.h"
#include "Goldberg.h"
#include "Log.h"
#include "Paths.h"
#include "RomLibrary.h"
#include "model/Api.h"
#include "model/gaming/Assets.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"
#include "model/gaming/GameFile.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStorageInfo>
#include <QTimer>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_ANDROID
#include <QtAndroidExtras/QtAndroid>
#include <QtAndroidExtras/QAndroidJniObject>
#endif


namespace {
struct Job {
    QVariantMap item;
    QStringList paths;
    QString folder;     // a game with a folder of its own
};
struct Result {
    QVariantList items, drives, apps;
    bool exact = false;
};

QVariantList read_apps(bool* exact)
{
    QVariantList out;
#ifdef Q_OS_ANDROID
    const QString json = QAndroidJniObject::callStaticObjectMethod("com/deckos/media/Packages", "apps",
        "(Landroid/content/Context;)Ljava/lang/String;", QtAndroid::androidContext().object()).toString();
    const QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    out = root.value(QStringLiteral("apps")).toArray().toVariantList();
    if (exact) *exact = root.value(QStringLiteral("exact")).toBool();
#else
    if (exact) *exact = true;
    // for looking at the pages on PC: [{ package, title, system, launchable, size, lastPlayed }]
    out = QJsonDocument::fromJson(qEnvironmentVariable("DECKOS_FAKE_APPS").toUtf8()).array().toVariantList();
#endif
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("title")).toString().compare(b.toMap().value(QStringLiteral("title")).toString(), Qt::CaseInsensitive) < 0;
    });
    return out;
}

qint64 folder_size(const QString& dir, int* files, const QAtomicInt& run, int mine)
{
    qint64 sum = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        sum += it.fileInfo().size();
        (*files)++;
        if (run.loadRelaxed() != mine)
            break;
    }
    return sum;
}

QString drive_name(const QString& root, bool first)
{
#ifdef Q_OS_ANDROID
    Q_UNUSED(root);
    return first ? QStringLiteral("Internal storage") : QStringLiteral("SD card");
#else
    Q_UNUSED(first);
    return QStringLiteral("Drive (%1)").arg(QString(root).remove(QLatin1Char('/')));
#endif
}

QString main_drive()
{
#ifdef Q_OS_ANDROID
    return QStringLiteral("/storage/emulated/0");
#else
    return deckos::StorageUsage::driveOf(paths::writableConfigDir());
#endif
}
} // namespace


namespace deckos {

StorageUsage::StorageUsage(model::ApiObject* api, RomLibrary* library, Goldberg* goldberg, QObject* parent)
    : QObject(parent)
    , m_api(api)
    , m_library(library)
    , m_goldberg(goldberg)
{}

StorageUsage::~StorageUsage() { m_run.ref(); }

QString StorageUsage::driveOf(const QString& path)
{
#ifdef Q_OS_ANDROID
    // /storage/emulated/0/..., /storage/1234-ABCD/..., and the same card under /mnt/media_rw
    const QStringList parts = path.split(QLatin1Char('/'), QString::SkipEmptyParts);
    if (parts.size() >= 2 && parts[0] == QLatin1String("storage") && parts[1] != QLatin1String("emulated") && parts[1] != QLatin1String("self"))
        return QStringLiteral("/storage/") + parts[1];
    if (parts.size() >= 3 && parts[0] == QLatin1String("mnt") && parts[1] == QLatin1String("media_rw"))
        return QStringLiteral("/storage/") + parts[2];
    return QStringLiteral("/storage/emulated/0");
#else
    return QStorageInfo(QFileInfo(path).absolutePath()).rootPath();
#endif
}

void StorageUsage::loadApps()
{
    auto* watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const QVariantList apps = watcher->result();
        if (apps == m_apps)
            return; // (the Library's list is built from it)
        m_apps = apps;
        emit appsChanged();
    });
    watcher->setFuture(QtConcurrent::run([]() { return read_apps(nullptr); }));
}

struct StorageUsage::Scan {
    QVector<QPointer<model::Game>> games;
    int next = 0;
    QList<Job> jobs;
    QHash<QString, QVariantMap> played; // Android apps in the library: their play time
    QHash<QString, QPointer<QObject>> by_key;
};

void StorageUsage::refreshIfNeeded()
{
    if (m_busy)
        return;
    bool same = m_measured > 0 && std::abs(QDateTime::currentMSecsSinceEpoch() - m_measured) < 2 * 60 * 1000
        && static_cast<int>(m_api->allGames()->entries().size()) == m_measured_games;
    for (auto it = m_games.cbegin(); same && it != m_games.cend(); ++it)
        same = !it.value().isNull(); // the library was read again: other game objects
    if (!same)
        refresh();
}

void StorageUsage::refresh()
{
    if (m_busy) {
        m_again = true;
        return;
    }
    m_busy = true;
    m_progress = 0;
    emit busyChanged();
    const auto scan = std::make_shared<Scan>();
    for (model::Game* game : m_api->allGames()->entries())
        scan->games << QPointer<model::Game>(game);
    collect(scan);
}

void StorageUsage::collect(const std::shared_ptr<Scan>& scan)
{
    QElapsedTimer time;
    time.start();
    while (scan->next < scan->games.size()) {
        if (time.elapsed() >= 4) { // the next frame first
            QTimer::singleShot(8, this, [this, scan]() { collect(scan); });
            return;
        }
        model::Game* const game = scan->games[scan->next++];
        if (!game) { // the library was read again meanwhile: once more after this
            m_again = true;
            continue;
        }
        Job job;
        QString key;
        for (const model::GameFile* f : game->filesModel()->entries()) {
            if (f->uri().startsWith(QLatin1String("android:"))) {
                scan->played.insert(f->uri().mid(8), { { QStringLiteral("playSeconds"), game->playTime() },
                    { QStringLiteral("lastPlayed"), game->lastPlayed().isValid() ? double(game->lastPlayed().toMSecsSinceEpoch()) : 0.0 } });
                continue;
            }
            if (f->hasUri() || f->path().isEmpty())
                continue;
            const QString path = f->fileinfo().absoluteFilePath();
            if (key.isEmpty()) key = path;
            job.paths << path;
        }
        if (job.paths.isEmpty())
            continue;
        if (m_goldberg->isSteamGame(game))
            job.folder = m_goldberg->gameFolder(game);
        const model::Assets& assets = game->assets();
        QString image;
        for (const QString& a : { assets.steam(), assets.background(), assets.screenshot(), assets.boxFront(), assets.poster() })
            if (image.isEmpty()) image = a;
        const auto& collections = game->collectionsModel()->entries();
        job.item = QVariantMap {
            { QStringLiteral("key"), key }, { QStringLiteral("kind"), QStringLiteral("game") }, { QStringLiteral("title"), game->title() },
            { QStringLiteral("system"), collections.empty() ? QString() : collections.front()->name() },
            { QStringLiteral("lastPlayed"), game->lastPlayed().isValid() ? double(game->lastPlayed().toMSecsSinceEpoch()) : 0.0 },
            { QStringLiteral("playSeconds"), game->playTime() }, { QStringLiteral("image"), image }, { QStringLiteral("icon"), QString() },
            { QStringLiteral("package"), QString() }, { QStringLiteral("drive"), driveOf(job.folder.isEmpty() ? key : job.folder) },
        };
        scan->by_key.insert(key, game);
        scan->jobs << job;
    }
    m_games = scan->by_key;
    m_measured_games = scan->games.size();
    measure(scan);
}

void StorageUsage::measure(const std::shared_ptr<Scan>& scan)
{
    const QList<Job> jobs = scan->jobs;
    const QHash<QString, QVariantMap> played = scan->played;
    const QStringList roms = m_library->romFolders();
    const int run = m_run.fetchAndAddRelaxed(1) + 1;

    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const Result r = watcher->result();
        m_items = r.items;
        m_drives = r.drives;
        const bool new_apps = m_apps != r.apps;
        m_apps = r.apps;
        m_exact = r.exact;
        m_measured = QDateTime::currentMSecsSinceEpoch();
        m_busy = false;
        m_progress = 1;
        emit busyChanged();
        emit changed();
        if (new_apps)
            emit appsChanged();
        if (m_again) {
            m_again = false;
            refresh();
        }
    });
    watcher->setFuture(QtConcurrent::run([this, jobs, roms, played, run]() {
        Result r;
        QHash<QString, qint64> games, apps;
        QStringList drives { main_drive() };
        for (const QString& dir : roms)
            if (!drives.contains(driveOf(dir)) && QFileInfo::exists(dir)) drives << driveOf(dir);
        QStringList counted; // two games can share a file (an .m3u and its discs)
        int n = 0;
        for (const Job& job : jobs) {
            if (m_run.loadRelaxed() != run)
                return r;
            qint64 size = 0;
            int files = 0;
            if (!job.folder.isEmpty())
                size += folder_size(job.folder, &files, m_run, run);
            QStringList all;
            for (const QString& path : job.paths) {
                if (QFileInfo(path).isDir())
                    size += folder_size(path, &files, m_run, run);
                else
                    for (const QString& f : gamefiles::related(path))
                        if (!all.contains(f)) all << f;
            }
            for (const QString& f : all) {
                size += QFileInfo(f).size();
                files++;
            }
            QVariantMap item = job.item;
            item.insert(QStringLiteral("size"), double(size));
            item.insert(QStringLiteral("files"), files);
            const QString drive = item.value(QStringLiteral("drive")).toString();
            if (!drives.contains(drive)) drives << drive;
            games[drive] += size;
            r.items << item;
            if (++n % 40 == 0) {
                const qreal part = qreal(n) / jobs.size();
                QMetaObject::invokeMethod(this, [this, part]() { m_progress = part; emit busyChanged(); }, Qt::QueuedConnection);
            }
        }
        r.apps = read_apps(&r.exact);
        for (const QVariant& v : qAsConst(r.apps)) {
            const QVariantMap a = v.toMap();
            if (a.value(QStringLiteral("system")).toBool())
                continue; // part of Android: can't go
            const QString package = a.value(QStringLiteral("package")).toString();
            const QVariantMap p = played.value(package);
            const qint64 size = a.value(QStringLiteral("size")).toLongLong();
            apps[main_drive()] += size;
            r.items << QVariantMap {
                { QStringLiteral("key"), QStringLiteral("app:") + package }, { QStringLiteral("kind"), QStringLiteral("app") },
                { QStringLiteral("title"), a.value(QStringLiteral("title")) }, { QStringLiteral("system"), QStringLiteral("Android app") },
                { QStringLiteral("size"), double(size) }, { QStringLiteral("files"), 0 },
                { QStringLiteral("lastPlayed"), std::max(p.value(QStringLiteral("lastPlayed")).toDouble(), a.value(QStringLiteral("lastPlayed")).toDouble()) },
                { QStringLiteral("playSeconds"), std::max(p.value(QStringLiteral("playSeconds")).toLongLong(), a.value(QStringLiteral("playSeconds")).toLongLong()) },
                { QStringLiteral("image"), QString() }, { QStringLiteral("icon"), QStringLiteral("image://androidicons/") + package },
                { QStringLiteral("package"), package }, { QStringLiteral("drive"), main_drive() },
            };
        }
        for (int i = 0; i < drives.size(); i++) {
            const QStorageInfo info(drives[i]);
            if (!info.isValid() || info.bytesTotal() <= 0)
                continue;
            const qint64 used = info.bytesTotal() - info.bytesAvailable();
            const qint64 g = std::min(games.value(drives[i]), used), a = std::min(apps.value(drives[i]), used - g);
            r.drives << QVariantMap {
                { QStringLiteral("path"), drives[i] }, { QStringLiteral("name"), drive_name(drives[i], i == 0) },
                { QStringLiteral("total"), double(info.bytesTotal()) }, { QStringLiteral("free"), double(info.bytesAvailable()) },
                { QStringLiteral("games"), double(g) }, { QStringLiteral("apps"), double(a) }, { QStringLiteral("other"), double(used - g - a) },
                { QStringLiteral("removable"), i > 0 },
            };
        }
        return r;
    }));
}

int StorageUsage::arrange(const QString& drive, int kind, int sort)
{
    struct Row { int index; double size, played, last; QString title; };
    QVector<Row> rows;
    rows.reserve(m_items.size());
    for (int i = 0; i < m_items.size(); i++) {
        const QVariantMap m = m_items[i].toMap();
        const bool app = m.value(QStringLiteral("kind")).toString() == QLatin1String("app");
        if ((kind == 1 && app) || (kind == 2 && !app))
            continue;
        if (!drive.isEmpty() && m.value(QStringLiteral("drive")).toString() != drive)
            continue;
        rows << Row { i, m.value(QStringLiteral("size")).toDouble(), m.value(QStringLiteral("playSeconds")).toDouble(),
                      m.value(QStringLiteral("lastPlayed")).toDouble(), m.value(QStringLiteral("title")).toString().toLower() };
    }
    std::stable_sort(rows.begin(), rows.end(), [sort](const Row& a, const Row& b) {
        if (sort == 1 && a.played != b.played) return a.played > b.played;
        if (sort == 2 && a.played != b.played) return a.played < b.played;
        if (sort == 2 && a.last != b.last) return a.last < b.last;
        if (sort == 3 && a.last != b.last) return a.last > b.last;
        if (sort != 4 && a.size != b.size) return a.size > b.size;
        return QString::localeAwareCompare(a.title, b.title) < 0;
    });
    m_order.clear();
    m_order.reserve(rows.size());
    for (const Row& r : qAsConst(rows))
        m_order << r.index;
    return m_order.size();
}

QVariantMap StorageUsage::row(int index) const
{
    if (index < 0 || index >= m_order.size() || m_order[index] >= m_items.size())
        return QVariantMap();
    return m_items[m_order[index]].toMap();
}

QObject* StorageUsage::game(const QString& key) const { return m_games.value(key).data(); }

QVariantList StorageUsage::foldersOf(QObject* obj) const
{
    QVariantList out;
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return out;
    QStringList seen;
    const bool pc_game = m_goldberg && m_goldberg->isSteamGame(game);
    const auto add = [&](const QString& dir, const char* kind) {
        if (dir.isEmpty() || seen.contains(dir) || !QFileInfo(dir).isDir())
            return;
        seen << dir;
        out << QVariantMap { { QStringLiteral("path"), dir }, { QStringLiteral("kind"), QString::fromLatin1(kind) } };
    };
    if (pc_game)
        add(m_goldberg->gameFolder(game), "install");
    for (const model::GameFile* f : game->filesModel()->entries()) {
        if (!f->hasUri() && !f->path().isEmpty())
            add(QDir::cleanPath(f->fileinfo().absolutePath()), pc_game ? "shortcut" : "rom");
    }
    return out;
}

QString StorageUsage::openFolder(const QString& path)
{
    if (!QFileInfo(path).isDir())
        return tr("This folder isn't there any more: %1").arg(path);
#ifdef Q_OS_ANDROID
    const bool opened = QAndroidJniObject::callStaticMethod<jboolean>("com/deckos/media/Packages", "openFolder",
        "(Landroid/content/Context;Ljava/lang/String;)Z",
        QtAndroid::androidContext().object(), QAndroidJniObject::fromString(path).object<jstring>());
#else
    const bool opened = QDesktopServices::openUrl(QUrl::fromLocalFile(path));
#endif
    return opened ? QString() : tr("No file manager here could open it. The folder is %1").arg(path);
}

void StorageUsage::forget(const QString& key)
{
    for (int i = 0; i < m_items.size(); i++) {
        const QVariantMap item = m_items[i].toMap();
        if (item.value(QStringLiteral("key")).toString() != key)
            continue;
        const QString part = item.value(QStringLiteral("kind")).toString() == QLatin1String("app") ? QStringLiteral("apps") : QStringLiteral("games");
        const double size = item.value(QStringLiteral("size")).toDouble();
        for (QVariant& d : m_drives) {
            QVariantMap m = d.toMap();
            if (m.value(QStringLiteral("path")) != item.value(QStringLiteral("drive")))
                continue;
            m.insert(part, std::max(0.0, m.value(part).toDouble() - size));
            m.insert(QStringLiteral("free"), m.value(QStringLiteral("free")).toDouble() + size);
            d = m;
        }
        m_items.removeAt(i);
        emit changed();
        return;
    }
}

void StorageUsage::openApp(const QString& package)
{
#ifdef Q_OS_ANDROID
    QAndroidJniObject::callStaticMethod<void>("com/deckos/media/Packages", "start", "(Landroid/content/Context;Ljava/lang/String;)V",
        QtAndroid::androidContext().object(), QAndroidJniObject::fromString(package).object<jstring>());
#else
    Q_UNUSED(package);
#endif
}

void StorageUsage::openAppInfo(const QString& package)
{
#ifdef Q_OS_ANDROID
    QAndroidJniObject::callStaticMethod<void>("com/deckos/media/Packages", "openInfo", "(Landroid/content/Context;Ljava/lang/String;)V",
        QtAndroid::androidContext().object(), QAndroidJniObject::fromString(package).object<jstring>());
    m_recheck = true;
#else
    Q_UNUSED(package);
#endif
}

void StorageUsage::uninstall(const QString& package)
{
#ifdef Q_OS_ANDROID
    QAndroidJniObject::callStaticMethod<void>("com/deckos/ingame/Permissions", "uninstall", "(Ljava/lang/String;)V",
        QAndroidJniObject::fromString(package).object<jstring>());
    m_recheck = true;
#else
    Q_UNUSED(package);
#endif
}

void StorageUsage::allowUsageAccess()
{
#ifdef Q_OS_ANDROID
    if (!QAndroidJniObject::callStaticMethod<jboolean>("com/deckos/ingame/Session", "allowUsageAccess", "()Z"))
        QAndroidJniObject::callStaticMethod<void>("com/deckos/ingame/Session", "openUsageAccessSettings", "()V");
    m_recheck = true;
    QTimer::singleShot(1500, this, &StorageUsage::onAppActive);
#endif
}

void StorageUsage::onAppActive()
{
    if (!m_recheck)
        return;
    m_recheck = false;
    if (!m_items.isEmpty())
        refresh();
    else
        loadApps();
}

} // namespace deckos
