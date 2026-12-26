// DeckOS
// See Goldberg.h

#include "Goldberg.h"
#include "GameFiles.h"

#include "Archive.h"
#include "GameOverrides.h"
#include "Log.h"
#include "MediaLibrary.h"
#include "Paths.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"
#include "model/gaming/GameFile.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>


namespace {
const QString LOGTAG = QStringLiteral("GoldBerg");
const QString MANIFEST = QStringLiteral("deckos_goldberg.json");
const QString BACKUP = QStringLiteral(".deckos-original");
const QString SAVES = QStringLiteral("steam_saves");
const QString FORK_RELEASES = QStringLiteral("https://api.github.com/repos/Detanup01/gbe_fork/releases/latest");
// the original's last build (GitLab job artifacts kept by the project; checked 2026-11-30)
const QString LEGACY_URL = QStringLiteral("https://gitlab.com/Mr_Goldberg/goldberg_emulator/-/jobs/4247811310/artifacts/download");
const QString LEGACY_VERSION = QStringLiteral("0.2.5 (2023-05-09 build)");

QString settings_path()
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/goldberg.json");
}

QByteArray read_all(const QString& path, qint64 max = 64 * 1024 * 1024)
{
    if (path.isEmpty())
        return QByteArray();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > max)
        return QByteArray();
    return file.readAll();
}

bool write_bytes(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (!data.isEmpty() && file.write(data) != data.size())
        return false;
    return file.commit();
}

QString rel(const QString& root, const QString& path)
{
    return QDir(root).relativeFilePath(path);
}

QString join(const QString& root, const QString& relative)
{
    return QDir::cleanPath(root + QLatin1Char('/') + relative);
}

bool skipped_dir(const QString& name)
{
    const QString n = name.toLower();
    return n.startsWith(QLatin1Char('.')) || n == SAVES || n == QLatin1String("steam_settings")
        || n == QLatin1String("_commonredist") || n == QLatin1String("gse saves")
        || n == QLatin1String("goldberg steamemu saves");
}

/// folders under `root` (itself first), breadth first, `depth` levels down
QStringList walk_dirs(const QString& root, int depth)
{
    QStringList out { root };
    QStringList level { root };
    for (int d = 0; d < depth && !level.isEmpty() && out.size() < 20000; d++) {
        QStringList next;
        for (const QString& dir : level) {
            for (const QFileInfo& sub : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name)) {
                if (skipped_dir(sub.fileName()))
                    continue;
                next << sub.absoluteFilePath();
            }
        }
        out << next;
        level = next;
    }
    return out;
}

/// a value from configs.user.ini's [user::saves] section (gbe_fork), "" if not set
QString ini_value(const QByteArray& ini, const QString& section, const QString& key)
{
    QString current;
    for (const QString& raw : QString::fromUtf8(ini).split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            current = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        if (current != section || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')))
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq > 0 && line.left(eq).trimmed() == key)
            return line.mid(eq + 1).trimmed();
    }
    return QString();
}

/// the ini with `key=value` set in `section` (added at the end of the section, or a new section)
QByteArray ini_with(const QByteArray& ini, const QString& section, const QString& key, const QString& value)
{
    QStringList lines = QString::fromUtf8(ini).split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    QString current;
    int insert_at = -1;
    for (int i = 0; i < lines.size(); i++) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            if (current == section && insert_at < 0)
                insert_at = i;
            current = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (current == section && eq > 0 && line.left(eq).trimmed() == key) {
            lines[i] = key + QLatin1Char('=') + value;
            return (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
        }
    }
    if (current == section && insert_at < 0)
        insert_at = lines.size();
    if (insert_at < 0) {
        if (!lines.isEmpty())
            lines << QString();
        lines << QLatin1Char('[') + section + QLatin1Char(']');
        insert_at = lines.size();
    }
    lines.insert(insert_at, key + QLatin1Char('=') + value);
    return (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
}

bool relative_windows_path(const QString& path)
{
    static const QRegularExpression absolute(QStringLiteral("^([A-Za-z]:|[\\\\/])"));
    return !path.isEmpty() && !absolute.match(path).hasMatch();
}

/// the original's local_save.txt: its name with what Settings::sanitize keeps
QString legacy_save_name(const QByteArray& content)
{
    QString name = QString::fromUtf8(content.left(32)).trimmed();
    name.remove(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1F]")));
    return name;
}

/// "displayName": "Text" or { "english": "Text", ... }
QString localized(const QJsonValue& v)
{
    if (v.isString())
        return v.toString();
    const QJsonObject o = v.toObject();
    if (o.contains(QStringLiteral("english")))
        return o.value(QStringLiteral("english")).toString();
    return o.isEmpty() ? QString() : o.begin().value().toString();
}

bool json_true(const QJsonValue& v)
{
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toInt() != 0;
    const QString s = v.toString().trimmed().toLower();
    return s == QLatin1String("1") || s == QLatin1String("true");
}

QString url_file_name(const QString& url)
{
    const QString name = QUrl(url).fileName();
    return name.isEmpty() ? QString() : name;
}

/// the file a .steam / .desktop / .exe game starts: first file of the game
QString first_file(const model::Game& game)
{
    const auto& files = game.filesModel()->entries();
    return files.empty() ? QString() : files.front()->fileinfo().absoluteFilePath();
}

QString normalized(const QString& text)
{
    QString out;
    for (const QChar ch : text.toLower()) {
        if (ch.isLetterOrNumber())
            out += ch;
    }
    return out;
}

QNetworkRequest make_request(const QString& url, int timeout_ms)
{
    QNetworkRequest request { QUrl(url) };
    request.setRawHeader("User-Agent", QByteArrayLiteral("DeckOS"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(timeout_ms);
    return request;
}
} // namespace


namespace deckos {
namespace goldberg {

QString dll_kind(const QString& path)
{
    const QByteArray data = read_all(path);
    if (data.isEmpty())
        return QStringLiteral("other");
    // the fork: its save folder name and its ini files; the original (and builds based on it): the
    // steam_settings folder with its .txt switches (its "Goldberg SteamEmu Saves" isn't stored as one
    // string in the 0.2.5 build - checked 2026-11-30)
    if (data.contains("GSE Saves") || data.contains("configs.user.ini"))
        return QStringLiteral("fork");
    if (data.contains("Goldberg SteamEmu Saves")
        || (data.contains("steam_settings") && (data.contains("local_save.txt") || data.contains("force_account_name"))))
        return QStringLiteral("legacy");
    static const QByteArray valve16("V\0a\0l\0v\0e\0 \0C\0o\0r\0p\0", 20);
    if (data.contains("Valve Corp") || data.contains(valve16))
        return QStringLiteral("steam");
    return QStringLiteral("other");
}

QVector<Dll> find_dlls(const QString& root)
{
    QVector<Dll> out;
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return out;
    for (const QString& dir : walk_dirs(root, 7)) {
        const QFileInfoList dlls = QDir(dir).entryInfoList({ QStringLiteral("steam_api.dll"), QStringLiteral("steam_api64.dll") },
                                                           QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& info : dlls) {
            Dll dll;
            dll.path = info.absoluteFilePath();
            dll.x64 = info.fileName().contains(QLatin1String("64"));
            dll.kind = dll_kind(dll.path);
            out << dll;
        }
    }
    return out;
}

bool has_goldberg(const QString& root, const QVector<Dll>& dlls)
{
    for (const Dll& d : dlls) {
        if (d.kind == QLatin1String("fork") || d.kind == QLatin1String("legacy"))
            return true;
    }
    // DeckOS's own install whose dlls are Valve's again (the game was updated): it may be installed anew
    if (!manifest(root).isEmpty())
        return false;
    // a build dll_kind doesn't know, or the launcher that leaves the game's dll in place
    QStringList dirs { root };
    for (const Dll& d : dlls) {
        const QString dir = QFileInfo(d.path).absolutePath();
        if (!dirs.contains(dir))
            dirs << dir;
    }
    for (const QString& dir : dirs) {
        if (QFileInfo(dir + QStringLiteral("/steam_settings")).isDir()
            || QFileInfo(dir + QStringLiteral("/ColdClientLoader.ini")).isFile())
            return true;
    }
    return false;
}

quint32 find_appid(const QString& root)
{
    if (root.isEmpty())
        return 0;
    static const QRegularExpression number(QStringLiteral("(\\d+)"));
    QStringList dirs { root };
    for (const QString& dir : walk_dirs(root, 7)) {
        dirs << dir << dir + QStringLiteral("/steam_settings");
    }
    for (const QString& dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList({ QStringLiteral("steam_appid.txt") }, QDir::Files);
        for (const QFileInfo& f : files) {
            const QRegularExpressionMatch m = number.match(QString::fromUtf8(read_all(f.absoluteFilePath(), 4096)));
            if (m.hasMatch() && m.captured(1).toUInt() > 0)
                return m.captured(1).toUInt();
        }
    }
    return 0;
}

QString find_definitions(const QString& root)
{
    if (root.isEmpty())
        return QString();
    for (const QString& dir : walk_dirs(root, 7)) {
        const QString path = dir + QStringLiteral("/steam_settings/achievements.json");
        if (QFileInfo(path).isFile())
            return path;
    }
    return QString();
}

QVariantMap manifest(const QString& root)
{
    if (root.isEmpty())
        return QVariantMap();
    return QJsonDocument::fromJson(read_all(root + QLatin1Char('/') + MANIFEST, 4 * 1024 * 1024)).object().toVariantMap();
}

bool remove(const QString& root, QString* error)
{
    const QVariantMap m = manifest(root);
    if (m.isEmpty()) {
        if (error) *error = QStringLiteral("DeckOS didn't install GoldBerg in this folder");
        return false;
    }
    bool ok = true;
    // the game's own steam_api dlls back
    for (const QVariant& v : m.value(QStringLiteral("dlls")).toList()) {
        const QVariantMap dll = v.toMap();
        const QString backup = dll.value(QStringLiteral("backup")).toString();
        if (backup.isEmpty())
            continue;
        const QString path = join(root, dll.value(QStringLiteral("path")).toString());
        const QString saved = join(root, backup);
        if (!QFileInfo::exists(saved))
            continue;
        QFile::remove(path);
        if (!QFile::rename(saved, path)) {
            ok = false;
            if (error) *error = QStringLiteral("can't put back %1").arg(rel(root, path));
        }
    }
    // files DeckOS changed: their originals back
    for (const QVariant& v : m.value(QStringLiteral("restored")).toList()) {
        const QVariantMap f = v.toMap();
        const QString path = join(root, f.value(QStringLiteral("path")).toString());
        const QString saved = join(root, f.value(QStringLiteral("backup")).toString());
        if (!QFileInfo::exists(saved))
            continue;
        QFile::remove(path);
        if (!QFile::rename(saved, path)) {
            ok = false;
            if (error) *error = QStringLiteral("can't put back %1").arg(rel(root, path));
        }
    }
    // files DeckOS made, then its folders (deepest first, only when empty)
    QStringList dirs;
    for (const QVariant& v : m.value(QStringLiteral("created")).toList()) {
        const QString item = v.toString();
        if (item.endsWith(QLatin1Char('/')))
            dirs << item;
        else
            QFile::remove(join(root, item));
    }
    std::sort(dirs.begin(), dirs.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& dir : dirs)
        QDir().rmdir(join(root, dir));
    QFile::remove(root + QLatin1Char('/') + MANIFEST);
    return ok;
}

namespace {
/// what install() did so far, written as the manifest (and used to undo a failed install)
struct Record {
    QJsonArray dlls;
    QJsonArray created;
    QJsonArray restored;
    QJsonArray saves;
};

/// writes a file DeckOS manages: a new one is listed as created; an existing different one is kept as
/// <name>.deckos-original first
bool write_managed(const QString& root, const QString& path, const QByteArray& data, Record& rec)
{
    if (QFileInfo::exists(path)) {
        if (read_all(path) == data)
            return true;
        const QString saved = path + BACKUP;
        if (!QFileInfo::exists(saved)) {
            if (!QFile::rename(path, saved))
                return false;
            rec.restored.append(QJsonObject { { QStringLiteral("path"), rel(root, path) },
                                              { QStringLiteral("backup"), rel(root, saved) } });
        } else {
            QFile::remove(path);
        }
        return write_bytes(path, data);
    }
    if (!write_bytes(path, data))
        return false;
    rec.created.append(rel(root, path));
    return true;
}

bool make_dir(const QString& root, const QString& dir, Record& rec)
{
    if (QFileInfo(dir).isDir())
        return true;
    // every level DeckOS makes is listed, so Remove takes them all away again
    QStringList missing;
    QString d = dir;
    while (!d.isEmpty() && !QFileInfo(d).isDir() && d.size() > root.size()) {
        missing.prepend(d);
        d = QFileInfo(d).absolutePath();
    }
    if (!QDir().mkpath(dir))
        return false;
    for (const QString& m : missing)
        rec.created.append(rel(root, m) + QLatin1Char('/'));
    return true;
}

void write_manifest(const QString& root, const Options& o, const Record& rec)
{
    const QJsonObject m {
        { QStringLiteral("comment"), QStringLiteral("Written by DeckOS (GoldBerg, offline Steam achievements). Settings › GoldBerg or the game's Properties › GoldBerg › Remove puts the game back as it was.") },
        { QStringLiteral("variant"), o.variant },
        { QStringLiteral("version"), o.version },
        { QStringLiteral("appid"), static_cast<qint64>(o.appid) },
        { QStringLiteral("installed"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate) },
        { QStringLiteral("dlls"), rec.dlls },
        { QStringLiteral("created"), rec.created },
        { QStringLiteral("restored"), rec.restored },
        { QStringLiteral("saves"), rec.saves },
    };
    write_bytes(root + QLatin1Char('/') + MANIFEST, QJsonDocument(m).toJson(QJsonDocument::Indented));
}
} // namespace

bool install(const QString& root, const Options& o, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error) *error = why;
        return false;
    };
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return fail(QStringLiteral("the game's folder isn't there"));
    if (o.appid == 0)
        return fail(QStringLiteral("no Steam app id"));
    if (!manifest(root).isEmpty()) {
        QString why;
        if (!remove(root, &why))
            return fail(QStringLiteral("the earlier install couldn't be undone: %1").arg(why));
    }
    const QVector<Dll> dlls = find_dlls(root);
    if (dlls.isEmpty())
        return fail(QStringLiteral("no steam_api.dll or steam_api64.dll in this folder"));
    const bool existing = o.variant == QLatin1String("existing");
    if (existing) {
        bool any = false;
        for (const Dll& d : dlls)
            any = any || d.kind == QLatin1String("fork") || d.kind == QLatin1String("legacy");
        if (!any)
            return fail(QStringLiteral("this game has no GoldBerg of its own"));
    } else if (!QFileInfo::exists(o.buildDir + QStringLiteral("/steam_api.dll"))
               || !QFileInfo::exists(o.buildDir + QStringLiteral("/steam_api64.dll"))) {
        return fail(QStringLiteral("the GoldBerg build isn't downloaded"));
    }

    // the list the game already has (a repack's), copied next to every dll that has none
    const QString own_list = find_definitions(root);
    const QByteArray own_json = own_list.isEmpty() ? QByteArray() : read_all(own_list);
    const QString own_images = own_list.isEmpty() ? QString() : QFileInfo(own_list).absolutePath() + QStringLiteral("/achievement_images");

    Record rec;
    QString why;
    for (const Dll& d : dlls) {
        const QString dir = QFileInfo(d.path).absolutePath();
        QString kind = existing ? d.kind : o.variant;
        if (existing && kind != QLatin1String("fork") && kind != QLatin1String("legacy"))
            continue; // a real Steam dll beside the game's GoldBerg: left alone

        QJsonObject entry { { QStringLiteral("path"), rel(root, d.path) }, { QStringLiteral("kind"), d.kind },
                            { QStringLiteral("backup"), QString() } };
        if (!existing) {
            const QString saved = d.path + BACKUP;
            if (!QFileInfo::exists(saved)) {
                if (!QFile::rename(d.path, saved)) { why = QStringLiteral("can't set aside %1").arg(rel(root, d.path)); break; }
            } else {
                QFile::remove(d.path); // an earlier original is still there: it stays the original
            }
            entry.insert(QStringLiteral("backup"), rel(root, saved));
            rec.dlls.append(entry);
            const QString src = o.buildDir + (d.x64 ? QStringLiteral("/steam_api64.dll") : QStringLiteral("/steam_api.dll"));
            if (!QFile::copy(src, d.path)) { why = QStringLiteral("can't copy GoldBerg's %1").arg(QFileInfo(src).fileName()); break; }
        } else {
            rec.dlls.append(entry);
        }

        const QString settings = dir + QStringLiteral("/steam_settings");
        if (!make_dir(root, settings, rec)) { why = QStringLiteral("can't make %1").arg(rel(root, settings)); break; }
        if (!write_managed(root, settings + QStringLiteral("/steam_appid.txt"), QByteArray::number(o.appid), rec)) {
            why = QStringLiteral("can't write steam_appid.txt"); break;
        }

        // the saves inside the game's folder, where DeckOS can read them
        QString saves = dir + QLatin1Char('/') + SAVES;
        if (kind == QLatin1String("fork")) {
            const QString ini_path = settings + QStringLiteral("/configs.user.ini");
            const QByteArray ini = read_all(ini_path, 1024 * 1024);
            const QString current = ini_value(ini, QStringLiteral("user::saves"), QStringLiteral("local_save_path"));
            if (relative_windows_path(current)) {
                saves = QDir::cleanPath(dir + QLatin1Char('/') + QString(current).replace(QLatin1Char('\\'), QLatin1Char('/')));
            } else if (!write_managed(root, ini_path, ini_with(ini, QStringLiteral("user::saves"), QStringLiteral("local_save_path"),
                                                               QStringLiteral("./") + SAVES), rec)) {
                why = QStringLiteral("can't write configs.user.ini"); break;
            }
        } else {
            const QString txt = dir + QStringLiteral("/local_save.txt");
            const QString current = legacy_save_name(read_all(txt, 4096));
            if (!current.isEmpty())
                saves = dir + QLatin1Char('/') + current;
            else if (!write_managed(root, txt, SAVES.toUtf8(), rec)) {
                why = QStringLiteral("can't write local_save.txt"); break;
            }
        }
        rec.saves.append(rel(root, saves));

        // the achievement list
        const QString list = settings + QStringLiteral("/achievements.json");
        if (!QFileInfo::exists(list)) {
            const QByteArray json = !own_json.isEmpty() ? own_json : o.achievementsJson;
            if (!json.isEmpty() && !write_managed(root, list, json, rec)) { why = QStringLiteral("can't write achievements.json"); break; }
            const QString images = settings + QStringLiteral("/achievement_images");
            if (!own_json.isEmpty() && QFileInfo(own_images).isDir() && own_images != images) {
                make_dir(root, images, rec);
                for (const QFileInfo& img : QDir(own_images).entryInfoList(QDir::Files)) {
                    const QString to = images + QLatin1Char('/') + img.fileName();
                    if (!QFileInfo::exists(to) && QFile::copy(img.absoluteFilePath(), to))
                        rec.created.append(rel(root, to));
                }
            } else if (own_json.isEmpty() && !o.images.isEmpty()) {
                make_dir(root, images, rec);
                for (auto it = o.images.cbegin(); it != o.images.cend(); ++it) {
                    const QString to = images + QLatin1Char('/') + it.key();
                    if (!QFileInfo::exists(to) && write_bytes(to, it.value()))
                        rec.created.append(rel(root, to));
                }
            }
        }
    }

    write_manifest(root, o, rec);
    if (!why.isEmpty()) {
        QString ignored;
        remove(root, &ignored);
        return fail(why);
    }
    if (rec.dlls.isEmpty()) {
        QString ignored;
        remove(root, &ignored);
        return fail(QStringLiteral("nothing to install"));
    }
    return true;
}

QStringList unlock_files(const QString& root, quint32 appid)
{
    QStringList out;
    if (root.isEmpty() || appid == 0)
        return out;
    const QString id = QString::number(appid);
    QStringList saves;
    for (const QVariant& v : manifest(root).value(QStringLiteral("saves")).toList())
        saves << join(root, v.toString());
    if (saves.isEmpty()) {
        // not from DeckOS: where the game's own GoldBerg would put them if set to save locally
        for (const Dll& d : find_dlls(root)) {
            const QString dir = QFileInfo(d.path).absolutePath();
            const QString ini_save = ini_value(read_all(dir + QStringLiteral("/steam_settings/configs.user.ini"), 1024 * 1024),
                                               QStringLiteral("user::saves"), QStringLiteral("local_save_path"));
            const QString legacy = legacy_save_name(read_all(dir + QStringLiteral("/local_save.txt"), 4096));
            if (relative_windows_path(ini_save))
                saves << QDir::cleanPath(dir + QLatin1Char('/') + QString(ini_save).replace(QLatin1Char('\\'), QLatin1Char('/')));
            if (!legacy.isEmpty())
                saves << dir + QLatin1Char('/') + legacy;
            saves << dir + QLatin1Char('/') + SAVES;
        }
    }
    saves.removeDuplicates();
    for (const QString& s : saves)
        out << s + QLatin1Char('/') + id + QStringLiteral("/achievements.json");
    return out;
}

QVector<Achievement> achievements(const QString& root, quint32 appid)
{
    QVector<Achievement> out;
    const QString list_path = find_definitions(root);
    const QString settings = QFileInfo(list_path).absolutePath();
    const auto image = [&settings](const QString& name) -> QString {
        if (name.isEmpty())
            return QString();
        if (name.startsWith(QLatin1String("http://")) || name.startsWith(QLatin1String("https://")))
            return name;
        for (const QString& candidate : { settings + QStringLiteral("/achievement_images/") + name, settings + QLatin1Char('/') + name }) {
            if (QFileInfo::exists(candidate))
                return candidate;
        }
        return QString();
    };
    QHash<QString, int> by_name;
    if (!list_path.isEmpty()) {
        for (const QJsonValue& v : QJsonDocument::fromJson(read_all(list_path)).array()) {
            const QJsonObject o = v.toObject();
            Achievement a;
            a.name = o.value(QStringLiteral("name")).toString();
            if (a.name.isEmpty())
                continue;
            a.title = localized(o.value(QStringLiteral("displayName")));
            a.description = localized(o.value(QStringLiteral("description")));
            a.hidden = json_true(o.value(QStringLiteral("hidden")));
            a.icon = image(o.value(QStringLiteral("icon")).toString());
            QString gray = o.value(QStringLiteral("icon_gray")).toString();
            if (gray.isEmpty())
                gray = o.value(QStringLiteral("icongray")).toString();
            a.iconGray = image(gray);
            by_name.insert(a.name, out.size());
            out << a;
        }
    }
    // the unlocks, from every save folder of the game (a game may load either dll)
    for (const QString& file : unlock_files(root, appid)) {
        const QJsonObject unlocks = QJsonDocument::fromJson(read_all(file, 8 * 1024 * 1024)).object();
        for (auto it = unlocks.begin(); it != unlocks.end(); ++it) {
            const QJsonObject u = it.value().toObject();
            // gbe_fork: an entry without "earned" counts as earned
            const bool earned = u.contains(QStringLiteral("earned")) ? json_true(u.value(QStringLiteral("earned"))) : true;
            if (!earned)
                continue;
            int index = by_name.value(it.key(), -1);
            if (index < 0) {
                Achievement a;
                a.name = it.key();
                a.title = it.key();
                index = out.size();
                by_name.insert(a.name, index);
                out << a;
            }
            Achievement& a = out[index];
            a.earned = true;
            const qint64 t = static_cast<qint64>(u.value(QStringLiteral("earned_time")).toDouble());
            if (t > a.earnedTime)
                a.earnedTime = t;
        }
    }
    return out;
}

QByteArray definitions_from_schema(const QByteArray& schema_json, QHash<QString, QString>* images)
{
    const QJsonArray list = QJsonDocument::fromJson(schema_json).object().value(QStringLiteral("game")).toObject()
        .value(QStringLiteral("availableGameStats")).toObject().value(QStringLiteral("achievements")).toArray();
    if (list.isEmpty())
        return QByteArray();
    QJsonArray out;
    for (const QJsonValue& v : list) {
        const QJsonObject a = v.toObject();
        const QString icon_url = a.value(QStringLiteral("icon")).toString();
        const QString gray_url = a.value(QStringLiteral("icongray")).toString();
        const QString icon = url_file_name(icon_url);
        const QString gray = url_file_name(gray_url);
        if (images) {
            if (!icon.isEmpty()) images->insert(icon, icon_url);
            if (!gray.isEmpty()) images->insert(gray, gray_url);
        }
        out.append(QJsonObject {
            { QStringLiteral("name"), a.value(QStringLiteral("name")).toString() },
            { QStringLiteral("displayName"), a.value(QStringLiteral("displayName")).toString() },
            { QStringLiteral("description"), a.value(QStringLiteral("description")).toString() },
            { QStringLiteral("hidden"), a.value(QStringLiteral("hidden")).toInt() },
            { QStringLiteral("icon"), icon },
            { QStringLiteral("icon_gray"), gray },
            { QStringLiteral("icongray"), gray }, // the original's key
        });
    }
    return QJsonDocument(out).toJson(QJsonDocument::Indented);
}

namespace {
/// a JSON string literal starting at `from` (the opening quote) -> its text; "" if it doesn't parse
QString json_string_at(const QByteArray& text, int from)
{
    if (from < 0 || from >= text.size() || text.at(from) != '"')
        return QString();
    int i = from + 1;
    while (i < text.size()) {
        if (text.at(i) == '\\') { i += 2; continue; }
        if (text.at(i) == '"') break;
        i++;
    }
    if (i >= text.size())
        return QString();
    const QByteArray wrapped = '[' + text.mid(from, i - from + 1) + ']';
    return QJsonDocument::fromJson(wrapped).array().at(0).toString();
}

/// every object with an "api_name" anywhere under `v`
void collect_achievements(const QJsonValue& v, QJsonArray& out, QSet<QString>& seen)
{
    if (v.isArray()) {
        for (const QJsonValue& x : v.toArray())
            collect_achievements(x, out, seen);
    } else if (v.isObject()) {
        const QJsonObject o = v.toObject();
        const QString api = o.value(QStringLiteral("api_name")).toString();
        if (!api.isEmpty()) {
            if (!seen.contains(api)) {
                seen.insert(api);
                out.append(o);
            }
            return;
        }
        for (auto it = o.begin(); it != o.end(); ++it)
            collect_achievements(it.value(), out, seen);
    }
}
} // namespace

QByteArray definitions_from_community_page(const QByteArray& html, quint32 appid, QHash<QString, QString>* images)
{
    // the page's render context holds the query cache as a JSON string: "queryData":"{...}"
    QJsonArray found;
    QSet<QString> seen;
    int at = 0;
    while ((at = html.indexOf("\"queryData\":", at)) >= 0) {
        at += 12;
        const QString inner = json_string_at(html, at);
        if (!inner.isEmpty())
            collect_achievements(QJsonDocument::fromJson(inner.toUtf8()).object(), found, seen);
    }
    if (found.isEmpty())
        return QByteArray();
    // icons: <MEDIA_CDN_COMMUNITY_URL>images/apps/<appid>/<file>
    QString cdn = QStringLiteral("https://shared.fastly.steamstatic.com/community_assets/");
    const int c = html.indexOf("\"MEDIA_CDN_COMMUNITY_URL\":");
    if (c >= 0) {
        const QString page_cdn = json_string_at(html, c + 26);
        if (page_cdn.startsWith(QLatin1String("https://")))
            cdn = page_cdn.endsWith(QLatin1Char('/')) ? page_cdn : page_cdn + QLatin1Char('/');
    }
    const QString base = cdn + QStringLiteral("images/apps/") + QString::number(appid) + QLatin1Char('/');
    const auto icon_url = [&base](const QString& file) {
        return file.isEmpty() ? QString() : (file.startsWith(QLatin1String("http")) ? file : base + file);
    };
    QJsonArray schema;
    for (const QJsonValue& v : found) {
        const QJsonObject a = v.toObject();
        schema.append(QJsonObject {
            { QStringLiteral("name"), a.value(QStringLiteral("api_name")).toString() },
            { QStringLiteral("displayName"), a.value(QStringLiteral("name")).toString() },
            { QStringLiteral("description"), a.value(QStringLiteral("description")).toString() },
            { QStringLiteral("hidden"), json_true(a.value(QStringLiteral("hidden"))) ? 1 : 0 },
            { QStringLiteral("icon"), icon_url(a.value(QStringLiteral("icon_achieved")).toString()) },
            { QStringLiteral("icongray"), icon_url(a.value(QStringLiteral("icon_unachieved")).toString()) },
        });
    }
    const QJsonObject wrapper { { QStringLiteral("game"), QJsonObject { { QStringLiteral("availableGameStats"),
                                 QJsonObject { { QStringLiteral("achievements"), schema } } } } } };
    return definitions_from_schema(QJsonDocument(wrapper).toJson(QJsonDocument::Compact), images);
}

} // namespace goldberg


// --- the service ---------------------------------------------------------------------------------------

Goldberg::Goldberg(QObject* parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
    , m_default_variant(QStringLiteral("fork"))
{
    load();
    loadBuilds();
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &Goldberg::poll);
    rewatch();
}

Goldberg::~Goldberg() = default;

QString Goldberg::keyOf(const model::Game& game)
{
    return GameOverrides::keyFor(game);
}

QString Goldberg::buildDir(const QString& variant)
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/goldberg/") + variant;
}

void Goldberg::load()
{
    const QJsonObject root = QJsonDocument::fromJson(read_all(settings_path(), 8 * 1024 * 1024)).object();
    m_steam_key = root.value(QStringLiteral("steamKey")).toString();
    m_notify = root.value(QStringLiteral("notify")).toBool(true);
    const QString variant = root.value(QStringLiteral("defaultVariant")).toString();
    if (variant == QLatin1String("fork") || variant == QLatin1String("legacy"))
        m_default_variant = variant;
    m_games_folder = root.value(QStringLiteral("gamesFolder")).toString();
    const QJsonObject games = root.value(QStringLiteral("games")).toObject();
    for (auto it = games.begin(); it != games.end(); ++it) {
        const QJsonObject g = it.value().toObject();
        GameEntry e;
        e.folder = g.value(QStringLiteral("folder")).toString();
        e.appid = static_cast<quint32>(g.value(QStringLiteral("appid")).toDouble());
        e.title = g.value(QStringLiteral("title")).toString();
        m_games.insert(it.key(), e);
    }
}

void Goldberg::save() const
{
    QJsonObject games;
    for (auto it = m_games.cbegin(); it != m_games.cend(); ++it) {
        games.insert(it.key(), QJsonObject {
            { QStringLiteral("folder"), it->folder },
            { QStringLiteral("appid"), static_cast<qint64>(it->appid) },
            { QStringLiteral("title"), it->title },
        });
    }
    const QJsonObject root {
        { QStringLiteral("steamKey"), m_steam_key }, // like the scraper's keys (scraper.json); never logged
        { QStringLiteral("notify"), m_notify },
        { QStringLiteral("defaultVariant"), m_default_variant },
        { QStringLiteral("gamesFolder"), m_games_folder },
        { QStringLiteral("games"), games },
    };
    if (!write_bytes(settings_path(), QJsonDocument(root).toJson(QJsonDocument::Indented)))
        Log::warning(LOGTAG, LOGMSG("Could not save the GoldBerg settings"));
}

void Goldberg::loadBuilds()
{
    QVariantMap builds;
    for (const QString& variant : { QStringLiteral("fork"), QStringLiteral("legacy") }) {
        const QString dir = buildDir(variant);
        const bool ready = QFileInfo::exists(dir + QStringLiteral("/steam_api.dll")) && QFileInfo::exists(dir + QStringLiteral("/steam_api64.dll"));
        const QJsonObject info = QJsonDocument::fromJson(read_all(dir + QStringLiteral("/build.json"), 64 * 1024)).object();
        builds.insert(variant, QVariantMap {
            { QStringLiteral("ready"), ready },
            { QStringLiteral("version"), info.value(QStringLiteral("version")).toString() },
            { QStringLiteral("downloaded"), info.value(QStringLiteral("downloaded")).toString() },
        });
    }
    m_builds = builds;
    emit buildsChanged();
}

QVariantMap Goldberg::builds() const
{
    return m_builds;
}

void Goldberg::setBusy(bool busy, const QString& status, qreal progress)
{
    m_busy = busy;
    m_status = status;
    m_progress = progress;
    emit busyChanged();
}

void Goldberg::setNotify(bool on)
{
    if (m_notify == on)
        return;
    m_notify = on;
    save();
    emit settingsChanged();
}

void Goldberg::setDefaultVariant(const QString& variant)
{
    if (variant == m_default_variant || (variant != QLatin1String("fork") && variant != QLatin1String("legacy")))
        return;
    m_default_variant = variant;
    save();
    emit settingsChanged();
}

void Goldberg::setGamesFolder(const QString& folder)
{
    if (folder == m_games_folder)
        return;
    m_games_folder = folder;
    save();
    emit settingsChanged();
}

void Goldberg::setSteamKey(const QString& key)
{
    const QString clean = key.trimmed();
    if (clean == m_steam_key)
        return;
    m_steam_key = clean;
    save();
    emit settingsChanged();
}

QVariantMap Goldberg::importSteamKey()
{
    QVariantMap out;
    const QString path = MediaLibrary::keysFilePath();
    out.insert(QStringLiteral("path"), path);
    out.insert(QStringLiteral("found"), false);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        out.insert(QStringLiteral("error"), tr("No file at %1").arg(path));
        return out;
    }
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    QString line;
    while (stream.readLineInto(&line)) {
        line = line.trimmed();
        const int eq = line.indexOf(QLatin1Char('='));
        if (line.startsWith(QLatin1Char('#')) || eq <= 0)
            continue;
        const QString name = line.left(eq).trimmed().toUpper();
        QString value = line.mid(eq + 1).trimmed();
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
            value = value.mid(1, value.size() - 2);
        if (!value.isEmpty() && (name == QLatin1String("STEAM_WEB_API_KEY") || name == QLatin1String("STEAM_API_KEY"))) {
            setSteamKey(value);
            out.insert(QStringLiteral("found"), true);
            Log::info(LOGTAG, LOGMSG("Steam Web API key imported from %1").arg(path)); // never the value
            return out;
        }
    }
    out.insert(QStringLiteral("error"), tr("No STEAM_WEB_API_KEY line in %1").arg(path));
    return out;
}


// --- games -------------------------------------------------------------------------------------------

bool Goldberg::isSteamGame(QObject* game_obj) const
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return false;
    static const QStringList systems { QStringLiteral("windows"), QStringLiteral("steam"), QStringLiteral("pc"),
                                       QStringLiteral("win"), QStringLiteral("winlator"), QStringLiteral("gamehub") };
    for (const model::Collection* c : game->collectionsModel()->entries()) {
        if (systems.contains(c->shortName().toLower()))
            return true;
    }
    static const QStringList types { QStringLiteral("steam"), QStringLiteral("desktop"), QStringLiteral("exe"),
                                     QStringLiteral("lnk"), QStringLiteral("bat") };
    return types.contains(QFileInfo(first_file(*game)).suffix().toLower());
}

namespace {
/// a game's app id: the one set by hand, else from its folder (looks all through it: slow for a big game),
/// else from its own file. Only reads files, so it can run on any thread
quint32 look_up_appid(quint32 set_by_hand, const QString& folder, const QString& file, QString* appid_source)
{
    quint32 id = set_by_hand;
    QString source = id ? QStringLiteral("you") : QString();
    if (!id && !folder.isEmpty()) {
        id = goldberg::find_appid(folder);
        if (id) source = QStringLiteral("steam_appid.txt");
    }
    if (!id) {
        // a .steam file holds it (GameHub / GameNative / DroidDeck shortcuts)
        if (QFileInfo(file).suffix().toLower() == QLatin1String("steam")) {
            static const QRegularExpression number(QStringLiteral("(\\d{2,})"));
            QRegularExpressionMatch m = number.match(QString::fromUtf8(read_all(file, 4096)));
            if (!m.hasMatch())
                m = number.match(QFileInfo(file).completeBaseName());
            if (m.hasMatch()) {
                id = m.captured(1).toUInt();
                source = QStringLiteral("the .steam file");
            }
        }
    }
    if (appid_source) *appid_source = source;
    return id;
}
} // namespace

QString Goldberg::folderFor(const model::Game& game, quint32* appid, QString* appid_source) const
{
    const GameEntry entry = m_games.value(keyOf(game));
    const quint32 id = look_up_appid(entry.appid, entry.folder, first_file(game), appid_source);
    if (appid) *appid = id;
    return entry.folder;
}

void Goldberg::appIdOf(QObject* game_obj, std::function<void(quint32)> then)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game) {
        then(0);
        return;
    }
    autoLink(*game);
    const GameEntry entry = m_games.value(keyOf(*game));
    if (entry.appid) {
        then(entry.appid);
        return;
    }
    const QString folder = entry.folder, file = first_file(*game);
    auto* watcher = new QFutureWatcher<quint32>(this);
    connect(watcher, &QFutureWatcher<quint32>::finished, this, [watcher, then]() {
        const quint32 id = watcher->result();
        watcher->deleteLater();
        then(id);
    });
    watcher->setFuture(QtConcurrent::run([folder, file]() { return look_up_appid(0, folder, file, nullptr); }));
}

QString Goldberg::gameFolder(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game || !isSteamGame(game))
        return QString();
    autoLink(*game);
    // (not folderFor: that looks through the whole folder for an app id, which nobody asked for here)
    const QString folder = m_games.value(keyOf(*game)).folder;
    return QFileInfo(folder).isDir() ? QDir::cleanPath(folder) : QString();
}

QStringList Goldberg::otherGameFolders(QObject* game_obj) const
{
    QStringList out;
    auto* game = qobject_cast<model::Game*>(game_obj);
    const QString key = game ? keyOf(*game) : QString();
    const QString own = QDir::cleanPath(m_games.value(key).folder);
    for (auto it = m_games.cbegin(); it != m_games.cend(); ++it) {
        if (it.key() == key || it->folder.isEmpty())
            continue;
        // "install in every game" keeps an entry per folder: this folder's own one isn't another game
        if (it.key().startsWith(QLatin1String("folder:")) && QDir::cleanPath(it->folder) == own)
            continue;
        out << it->folder;
    }
    return out;
}

QVariantMap Goldberg::gameInfo(QObject* game_obj)
{
    QVariantMap out;
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return out;
    autoLink(*game);

    quint32 appid = 0;
    QString source;
    const QString folder = folderFor(*game, &appid, &source);
    const bool found = !folder.isEmpty() && QFileInfo(folder).isDir();
    out.insert(QStringLiteral("folder"), folder);
    out.insert(QStringLiteral("folderFound"), found);
    out.insert(QStringLiteral("appid"), appid ? QString::number(appid) : QString());
    out.insert(QStringLiteral("appidSource"), source);
    out.insert(QStringLiteral("keySet"), steamKeySet());

    const QVariantMap m = found ? goldberg::manifest(folder) : QVariantMap();
    QVariantList dlls;
    QString game_kind;
    if (found) {
        for (const goldberg::Dll& d : goldberg::find_dlls(folder)) {
            dlls << QVariantMap { { QStringLiteral("path"), rel(folder, d.path) }, { QStringLiteral("kind"), d.kind },
                                  { QStringLiteral("x64"), d.x64 } };
            if (game_kind.isEmpty() || game_kind == QLatin1String("steam"))
                game_kind = d.kind;
        }
    }
    out.insert(QStringLiteral("dlls"), dlls);
    out.insert(QStringLiteral("gameKind"), game_kind);
    out.insert(QStringLiteral("installed"), !m.isEmpty());
    out.insert(QStringLiteral("variant"), m.value(QStringLiteral("variant")).toString());
    out.insert(QStringLiteral("version"), m.value(QStringLiteral("version")).toString());
    const QString list = found ? goldberg::find_definitions(folder) : QString();
    out.insert(QStringLiteral("definitionsInGame"), !list.isEmpty());
    int total = 0, earned = 0;
    if (found && appid) {
        for (const goldberg::Achievement& a : goldberg::achievements(folder, appid)) {
            total++;
            if (a.earned) earned++;
        }
    }
    out.insert(QStringLiteral("total"), total);
    out.insert(QStringLiteral("earned"), earned);
    return out;
}

bool Goldberg::autoLink(model::Game& game)
{
    const QString key = keyOf(game);
    if (!m_games.value(key).folder.isEmpty())
        return true;
    // the names the game's folder may have: its title, and the folders in the path its Winlator
    // shortcut starts (Exec=... wine "D:\\Games\\Hades\\x64\\Hades.exe" -> games, hades, x64)
    QStringList names;
    const QString want = normalized(game.title());
    if (!want.isEmpty())
        names << want;
    const QString file = first_file(game);
    if (QFileInfo(file).suffix().toLower() == QLatin1String("desktop")) {
        static const QRegularExpression exe(QStringLiteral("[A-Za-z]:[\\\\/]+([^\"\\n]+?\\.exe)"), QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch m = exe.match(QString::fromUtf8(read_all(file, 64 * 1024)));
        if (m.hasMatch()) {
            QStringList parts = m.captured(1).split(QRegularExpression(QStringLiteral("[\\\\/]+")), Qt::SkipEmptyParts);
            if (!parts.isEmpty())
                parts.removeLast(); // the .exe
            // the deepest first, and never "Games" or "x64": those matched a folder holding every game
            for (auto part = parts.crbegin(); part != parts.crend(); ++part) {
                const QString n = normalized(*part);
                if (!gamefiles::is_generic_name(n) && !names.contains(n))
                    names << n;
            }
        }
    }
    if (names.isEmpty())
        return false;

    QString found;
    // Settings › Storage asks for every game in a row: one listing does for all of them
    if (m_subs_of != m_games_folder || !m_subs_age.isValid() || m_subs_age.hasExpired(10 * 1000)) {
        m_subs.clear();
        if (!m_games_folder.isEmpty()) {
            for (const QFileInfo& sub : QDir(m_games_folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                m_subs << qMakePair(normalized(sub.fileName()), sub.absoluteFilePath());
        }
        m_subs_of = m_games_folder;
        m_subs_age.start();
    }
    for (const QString& name : names) { // the best name first (the title)
        // a folder "Install GoldBerg in every game" did
        for (auto it = m_games.cbegin(); it != m_games.cend() && found.isEmpty(); ++it) {
            if (it.key().startsWith(QLatin1String("folder:")) && normalized(QFileInfo(it->folder).fileName()) == name)
                found = it->folder;
        }
        // a folder in the Steam games folder
        for (auto sub = m_subs.cbegin(); sub != m_subs.cend() && found.isEmpty(); ++sub) {
            if (sub->first == name)
                found = sub->second;
        }
        if (!found.isEmpty())
            break;
    }
    if (found.isEmpty())
        return false;

    // that folder's own entry (from installing in every game) is this game's now
    for (auto it = m_games.begin(); it != m_games.end();) {
        if (it.key().startsWith(QLatin1String("folder:")) && QDir::cleanPath(it->folder) == QDir::cleanPath(found))
            it = m_games.erase(it);
        else
            ++it;
    }
    // (its app id comes from the folder's steam_appid.txt, as before)
    GameEntry& e = m_games[key];
    e.folder = found;
    e.title = game.title();
    Log::info(LOGTAG, LOGMSG("`%1` is in `%2`").arg(game.title(), found));
    save();
    rewatch();
    emit installsChanged();
    return true;
}

void Goldberg::setGameFolder(QObject* game_obj, const QString& folder)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    GameEntry& e = m_games[keyOf(*game)];
    e.folder = folder.isEmpty() ? QString() : QDir::cleanPath(folder);
    e.title = game->title();
    save();
    rewatch();
    emit gameChanged(game);
    emit installsChanged();
}

void Goldberg::setGameAppId(QObject* game_obj, const QString& appid)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    GameEntry& e = m_games[keyOf(*game)];
    e.appid = appid.trimmed().toUInt();
    e.title = game->title();
    save();
    rewatch();
    emit gameChanged(game);
}

QVariantList Goldberg::installs() const
{
    QVariantList out;
    for (auto it = m_games.cbegin(); it != m_games.cend(); ++it) {
        if (it->folder.isEmpty())
            continue;
        const QVariantMap m = goldberg::manifest(it->folder);
        if (m.isEmpty())
            continue;
        const quint32 appid = it->appid ? it->appid : static_cast<quint32>(m.value(QStringLiteral("appid")).toLongLong());
        int total = 0, earned = 0;
        for (const goldberg::Achievement& a : goldberg::achievements(it->folder, appid)) {
            total++;
            if (a.earned) earned++;
        }
        out << QVariantMap {
            { QStringLiteral("folder"), it->folder },
            { QStringLiteral("name"), it->title.isEmpty() ? QFileInfo(it->folder).fileName() : it->title },
            { QStringLiteral("appid"), QString::number(appid) },
            { QStringLiteral("variant"), m.value(QStringLiteral("variant")).toString() },
            { QStringLiteral("total"), total },
            { QStringLiteral("earned"), earned },
        };
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("name")).toString(),
                                           b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

QHash<QString, float> Goldberg::rates(quint32 appid)
{
    if (!appid)
        return {};
    const auto known = m_rates.constFind(appid);
    if (known != m_rates.cend())
        return known.value();

    const auto parse = [](const QByteArray& json) {
        QHash<QString, float> out;
        const QJsonArray list = QJsonDocument::fromJson(json).object().value(QStringLiteral("achievementpercentages")).toObject()
            .value(QStringLiteral("achievements")).toArray();
        for (const QJsonValue& v : list) {
            const QJsonValue percent = v.toObject().value(QStringLiteral("percent")); // a string since 2025, a number before
            out.insert(v.toObject().value(QStringLiteral("name")).toString().toLower(),
                       percent.isString() ? percent.toString().toFloat() : static_cast<float>(percent.toDouble()));
        }
        return out;
    };
    const QString path = paths::writableConfigDir() + QStringLiteral("/deckos/steam-rates/%1.json").arg(appid);
    const QHash<QString, float> stored = parse(read_all(path, 4 * 1024 * 1024));
    const bool fresh = !stored.isEmpty() && QFileInfo(path).lastModified().daysTo(QDateTime::currentDateTime()) < 7;
    if (fresh) {
        m_rates.insert(appid, stored);
        return stored;
    }
    if (!m_rates_asked.contains(appid)) { // once per run; an old file does meanwhile
        m_rates_asked.insert(appid);
        QNetworkReply* reply = m_net->get(make_request(
            QStringLiteral("https://api.steampowered.com/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/?gameid=%1").arg(appid), 15000));
        connect(reply, &QNetworkReply::finished, this, [this, reply, appid, path, parse]() {
            reply->deleteLater();
            const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
            const QHash<QString, float> got = parse(data);
            if (got.isEmpty())
                return;
            m_rates.insert(appid, got);
            write_bytes(path, data);
            emit ratesReady();
        });
    }
    return stored;
}

void Goldberg::loadAchievements(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    autoLink(*game); // (may announce installsChanged, and the page then asks again: before counting)
    const int round = ++m_achievements_round;
    const GameEntry entry = m_games.value(keyOf(*game));
    const QString folder = entry.folder, file = first_file(*game);
    const quint32 set_by_hand = entry.appid;

    struct Found { quint32 appid = 0; bool installed = false; QVector<goldberg::Achievement> list; };
    auto* watcher = new QFutureWatcher<Found>(this);
    const QPointer<model::Game> guard(game);
    connect(watcher, &QFutureWatcher<Found>::finished, this, [this, watcher, guard, round, folder]() {
        const Found found = watcher->result();
        watcher->deleteLater();
        if (guard && round == m_achievements_round)
            emit achievementsLoaded(guard.data(), achievementsAnswer(guard->title(), folder, found.appid, found.installed, found.list));
    });
    watcher->setFuture(QtConcurrent::run([folder, file, set_by_hand]() {
        Found f;
        if (folder.isEmpty())
            return f; // no folder, no list: nothing to look for
        f.appid = look_up_appid(set_by_hand, folder, file, nullptr);
        f.installed = !goldberg::manifest(folder).isEmpty();
        if (f.appid)
            f.list = goldberg::achievements(folder, f.appid);
        return f;
    }));
}

QVariantMap Goldberg::achievementsAnswer(const QString& title, const QString& folder, quint32 appid, bool installed,
                                         const QVector<goldberg::Achievement>& list)
{
    QVariantMap out;
    out.insert(QStringLiteral("found"), false);
    out.insert(QStringLiteral("linked"), !folder.isEmpty());
    out.insert(QStringLiteral("installed"), installed);
    if (folder.isEmpty() || !appid) {
        out.insert(QStringLiteral("note"), tr("Install GoldBerg in the game's Properties › GoldBerg to earn its Steam achievements offline."));
        return out;
    }
    if (list.isEmpty()) {
        out.insert(QStringLiteral("note"), installed
            ? tr("GoldBerg is in, but the game has no achievement list yet: check its Steam app id, then Properties › GoldBerg › Get the achievement list.")
            : tr("Install GoldBerg in the game's Properties › GoldBerg to earn its Steam achievements offline."));
        return out;
    }
    QVariantList rows;
    int earned = 0;
    const QHash<QString, float> percent = rates(appid);
    for (const goldberg::Achievement& a : list) {
        const bool hide = a.hidden && !a.earned;
        if (a.earned) earned++;
        const auto url = [](const QString& s) {
            return s.startsWith(QLatin1String("http")) || s.isEmpty() ? s : QUrl::fromLocalFile(s).toString();
        };
        rows << QVariantMap {
            { QStringLiteral("id"), a.name },
            { QStringLiteral("title"), hide ? tr("Hidden achievement") : (a.title.isEmpty() ? a.name : a.title) },
            { QStringLiteral("description"), hide ? tr("Keep playing to find out.") : a.description },
            { QStringLiteral("badgeUrl"), url(a.icon) },
            { QStringLiteral("badgeLocked"), url(a.iconGray.isEmpty() ? a.icon : a.iconGray) },
            { QStringLiteral("earned"), a.earned },
            { QStringLiteral("dateEarned"), a.earned && a.earnedTime > 0
                  ? QDateTime::fromSecsSinceEpoch(a.earnedTime).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString() },
            { QStringLiteral("hidden"), a.hidden },
            { QStringLiteral("points"), 0 },
            { QStringLiteral("rate"), percent.contains(a.name.toLower()) ? QVariant(percent.value(a.name.toLower())) : QVariant() },
        };
    }
    out.insert(QStringLiteral("found"), true);
    out.insert(QStringLiteral("title"), title);
    out.insert(QStringLiteral("total"), list.size());
    out.insert(QStringLiteral("earned"), earned);
    out.insert(QStringLiteral("list"), rows);
    return out;
}

QVariantMap Goldberg::sessionInfo(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return QVariantMap();
    autoLink(*game);
    quint32 appid = 0;
    const QString folder = folderFor(*game, &appid, nullptr);
    if (folder.isEmpty() || !appid || goldberg::manifest(folder).isEmpty())
        return QVariantMap();
    QVariantList defs;
    const QHash<QString, float> percent = rates(appid);
    for (const goldberg::Achievement& a : goldberg::achievements(folder, appid)) {
        defs << QVariantMap { { QStringLiteral("name"), a.name }, { QStringLiteral("title"), a.title.isEmpty() ? a.name : a.title },
                              { QStringLiteral("description"), a.description }, { QStringLiteral("icon"), a.icon },
                              { QStringLiteral("iconGray"), a.iconGray }, { QStringLiteral("hidden"), a.hidden },
                              { QStringLiteral("earned"), a.earned }, { QStringLiteral("earnedTime"), a.earnedTime } };
        const auto rate = percent.constFind(a.name.toLower());
        if (rate != percent.cend()) {
            QVariantMap def = defs.last().toMap();
            def.insert(QStringLiteral("rate"), rate.value());
            defs.last() = def;
        }
    }
    return QVariantMap {
        { QStringLiteral("files"), goldberg::unlock_files(folder, appid) },
        { QStringLiteral("achievements"), defs },
        { QStringLiteral("notify"), m_notify }, // the cards; Quick Access's list is there either way
    };
}


// --- jobs --------------------------------------------------------------------------------------------

// the queue's first job is the one running; each job calls jobDone() exactly once when it's over
void Goldberg::enqueue(std::function<void()> job)
{
    m_queue << job;
    if (m_queue.size() == 1)
        job();
}

void Goldberg::jobDone()
{
    if (!m_queue.isEmpty())
        m_queue.removeFirst();
    if (!m_queue.isEmpty())
        m_queue.first()();
}

void Goldberg::install(QObject* game_obj, const QString& variant)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    quint32 appid = 0;
    const QString folder = folderFor(*game, &appid, nullptr);
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        emit finished(game, false, tr("Pick the game's folder first (where its .exe is)."));
        return;
    }
    if (!appid) {
        emit finished(game, false, tr("DeckOS needs the game's Steam app id: set it on this page."));
        return;
    }
    const QString v = variant.isEmpty() ? m_default_variant : variant;
    const QString key = keyOf(*game);
    m_games[key].title = game->title();
    QPointer<QObject> guard(game);
    enqueue([this, key, guard, folder, appid, v]() {
        runInstall(key, guard, folder, appid, v, false, [](bool) {});
    });
}

void Goldberg::refreshDefinitions(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    quint32 appid = 0;
    const QString folder = folderFor(*game, &appid, nullptr);
    const QVariantMap m = goldberg::manifest(folder);
    if (m.isEmpty() || !appid) {
        emit finished(game, false, tr("Install GoldBerg first."));
        return;
    }
    const QString variant = m.value(QStringLiteral("variant")).toString();
    const QString key = keyOf(*game);
    QPointer<QObject> guard(game);
    enqueue([this, key, guard, folder, appid, variant]() {
        runInstall(key, guard, folder, appid, variant, true, [](bool) {});
    });
}

void Goldberg::remove(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    quint32 appid = 0;
    const QString folder = folderFor(*game, &appid, nullptr);
    QString why;
    const bool ok = goldberg::remove(folder, &why);
    Log::info(LOGTAG, ok ? LOGMSG("Removed from `%1`").arg(folder) : LOGMSG("Remove from `%1`: %2").arg(folder, why));
    rewatch();
    emit installsChanged();
    emit gameChanged(game);
    emit finished(game, ok, ok ? tr("GoldBerg removed: the game's own files are back. Its saves and achievements stay in steam_saves.")
                               : tr("Couldn't remove it: %1").arg(why));
}

void Goldberg::runInstall(const QString& key, QPointer<QObject> game, const QString& folder, quint32 appid,
                          const QString& variant, bool force_list, std::function<void(bool)> done)
{
    const QString name = m_games.value(key).title.isEmpty() ? QFileInfo(folder).fileName() : m_games.value(key).title;
    setBusy(true, tr("Installing GoldBerg into %1…").arg(name));

    const auto finish = [this, game, done, name](bool ok, const QString& message) {
        Log::info(LOGTAG, LOGMSG("%1: %2").arg(name, message));
        setBusy(false, message);
        rewatch();
        emit installsChanged();
        if (game) {
            emit gameChanged(game.data());
            emit finished(game.data(), ok, message);
        }
        done(ok);
        jobDone();
    };

    const auto file_work = [this, folder, appid, variant, finish](QByteArray list, QHash<QString, QByteArray> images) {
        goldberg::Options o;
        o.variant = variant;
        o.buildDir = buildDir(variant);
        o.version = variant == QLatin1String("existing") ? QStringLiteral("the game's own")
                                                         : m_builds.value(variant).toMap().value(QStringLiteral("version")).toString();
        o.appid = appid;
        o.achievementsJson = list;
        o.images = images;
        auto* watcher = new QFutureWatcher<QPair<bool, QString>>(this);
        connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this, [watcher, folder, appid, finish]() {
            const QPair<bool, QString> result = watcher->result();
            watcher->deleteLater();
            if (!result.first) {
                finish(false, tr("Couldn't install: %1").arg(result.second));
                return;
            }
            int total = 0;
            for (const goldberg::Achievement& a : goldberg::achievements(folder, appid)) { Q_UNUSED(a); total++; }
            finish(true, total > 0 ? tr("GoldBerg is in, with %1 achievements. Play the game to earn them.").arg(total)
                                   : tr("GoldBerg is in, but Steam has no public achievement list for app %1. Check the app id, or add your Steam Web API key in Settings › GoldBerg and Get the achievement list.").arg(appid));
        });
        watcher->setFuture(QtConcurrent::run([folder, o]() {
            QString why;
            const bool ok = goldberg::install(folder, o, &why);
            return qMakePair(ok, why);
        }));
    };

    const auto with_build = [this, folder, appid, force_list, file_work](bool build_ok) {
        if (!build_ok) {
            // (ensureBuild set the status)
            return;
        }
        // the game's own list wins; Steam's when it has none (or when asked again)
        const QVariantMap m = goldberg::manifest(folder);
        bool own_list = false;
        const QString list = goldberg::find_definitions(folder);
        if (!list.isEmpty()) {
            own_list = true;
            for (const QVariant& v : m.value(QStringLiteral("created")).toList()) {
                if (join(folder, v.toString()) == QDir::cleanPath(list))
                    own_list = false; // DeckOS wrote it: Steam's again
            }
        }
        if (!own_list || force_list)
            fetchSchema(appid, file_work);
        else
            file_work(QByteArray(), QHash<QString, QByteArray>());
    };

    if (variant == QLatin1String("existing")) {
        with_build(true);
        return;
    }
    ensureBuild(variant, [with_build, finish](bool ok) {
        if (!ok) {
            finish(false, tr("Couldn't download GoldBerg. Check the connection and try again."));
            return;
        }
        with_build(true);
    });
}

void Goldberg::installAll(const QString& folder, const QString& variant)
{
    const QString root = folder.isEmpty() ? m_games_folder : folder;
    if (root.isEmpty() || !QFileInfo(root).isDir()) {
        setBusy(false, tr("Pick the folder your Steam / Windows games are in first."));
        return;
    }
    if (!folder.isEmpty())
        setGamesFolder(folder);
    const QString v = variant.isEmpty() ? m_default_variant : variant;
    setBusy(true, tr("Looking for games in %1…").arg(QFileInfo(root).fileName()));

    struct Candidate { QString folder; quint32 appid; bool has; };
    auto* watcher = new QFutureWatcher<QVector<Candidate>>(this);
    connect(watcher, &QFutureWatcher<QVector<Candidate>>::finished, this, [this, watcher, v]() {
        const QVector<Candidate> list = watcher->result();
        watcher->deleteLater();
        int no_id = 0, has = 0;
        for (const Candidate& c : list) {
            if (c.has) has++;
            else if (!c.appid) no_id++;
        }
        const int total = list.size() - no_id - has;
        const QString left_alone = has == 0 ? QString()
            : has == 1 ? tr(" 1 already had it and was left alone.") : tr(" %1 already had it and were left alone.").arg(has);
        auto counter = std::make_shared<int>(0);
        auto failed = std::make_shared<int>(0);
        for (const Candidate& c : list) {
            if (c.has) {
                Log::info(LOGTAG, LOGMSG("`%1` already has GoldBerg; left alone").arg(c.folder));
                continue;
            }
            if (!c.appid)
                continue;
            // a folder not linked to a game yet gets its own entry (its folder is the key)
            QString key;
            for (auto it = m_games.cbegin(); it != m_games.cend(); ++it) {
                if (QDir::cleanPath(it->folder) == QDir::cleanPath(c.folder)) { key = it.key(); break; }
            }
            if (key.isEmpty()) {
                key = QStringLiteral("folder:") + QDir::cleanPath(c.folder);
                GameEntry& e = m_games[key];
                e.folder = c.folder;
                e.appid = c.appid;
                e.title = QFileInfo(c.folder).fileName();
            }
            const QString folder = c.folder;
            const quint32 appid = c.appid;
            enqueue([this, key, folder, appid, v, counter, failed, total, left_alone]() {
                runInstall(key, QPointer<QObject>(), folder, appid, v, false, [this, counter, failed, total, left_alone](bool ok) {
                    (*counter)++;
                    if (!ok) (*failed)++;
                    if (*counter >= total)
                        setBusy(false, tr("GoldBerg installed in %1 of %2 games.").arg(*counter - *failed).arg(total) + left_alone);
                });
            });
        }
        save();
        if (total == 0)
            setBusy(false, list.isEmpty() ? tr("No game with a steam_api.dll in that folder")
                         : no_id == 0 ? tr("Nothing to install: every game there already has GoldBerg")
                                      : tr("%1 games have no steam_appid.txt: set each one's app id in its Properties › GoldBerg.").arg(no_id) + left_alone);
        else if (no_id > 0)
            Log::info(LOGTAG, LOGMSG("%1 game folders have no app id; skipped").arg(no_id));
    });
    watcher->setFuture(QtConcurrent::run([root]() {
        QVector<Candidate> out;
        for (const QFileInfo& sub : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name)) {
            const QVector<goldberg::Dll> dlls = goldberg::find_dlls(sub.absoluteFilePath());
            if (dlls.isEmpty())
                continue;
            Candidate c;
            c.folder = sub.absoluteFilePath();
            c.appid = goldberg::find_appid(c.folder);
            c.has = goldberg::has_goldberg(c.folder, dlls);
            out << c;
        }
        return out;
    }));
}


// --- downloads ---------------------------------------------------------------------------------------

void Goldberg::downloadBuild(const QString& variant)
{
    enqueue([this, variant]() {
        // a fresh copy: the old one goes once the new one is unpacked
        const QString dir = buildDir(variant);
        QFile::rename(dir + QStringLiteral("/steam_api.dll"), dir + QStringLiteral("/steam_api.dll.old"));
        QFile::rename(dir + QStringLiteral("/steam_api64.dll"), dir + QStringLiteral("/steam_api64.dll.old"));
        loadBuilds();
        ensureBuild(variant, [this, dir](bool ok) {
            for (const QString& name : { QStringLiteral("steam_api.dll"), QStringLiteral("steam_api64.dll") }) {
                if (ok)
                    QFile::remove(dir + QLatin1Char('/') + name + QStringLiteral(".old"));
                else if (!QFileInfo::exists(dir + QLatin1Char('/') + name))
                    QFile::rename(dir + QLatin1Char('/') + name + QStringLiteral(".old"), dir + QLatin1Char('/') + name);
            }
            loadBuilds();
            setBusy(false, ok ? tr("GoldBerg downloaded") : tr("Couldn't download GoldBerg. Check the connection and try again."));
            jobDone();
        });
    });
}

void Goldberg::ensureBuild(const QString& variant, std::function<void(bool)> then)
{
    if (m_builds.value(variant).toMap().value(QStringLiteral("ready")).toBool()) {
        then(true);
        return;
    }
    const bool fork = variant == QLatin1String("fork");
    const QString label = fork ? tr("the GoldBerg fork") : tr("GoldBerg (original)");

    // the archive, then the two dlls out of it (on a worker thread: a solid 7z block is unpacked whole)
    const auto fetch = [this, variant, label, fork, then](const QString& url, const QString& version) {
        setBusy(true, tr("Downloading %1…").arg(label), 0);
        const QString archive = paths::writableCacheDir() + QStringLiteral("/goldberg-") + variant + (fork ? QStringLiteral(".7z") : QStringLiteral(".zip"));
        QDir().mkpath(QFileInfo(archive).absolutePath());
        auto file = std::make_shared<QFile>(archive);
        if (!file->open(QIODevice::WriteOnly)) {
            then(false);
            return;
        }
        QNetworkReply* reply = m_net->get(make_request(url, 60000));
        connect(reply, &QNetworkReply::readyRead, this, [reply, file]() { file->write(reply->readAll()); });
        connect(reply, &QNetworkReply::downloadProgress, this, [this, label](qint64 got, qint64 total) {
            if (total > 0)
                setBusy(true, tr("Downloading %1… %2 %").arg(label).arg(got * 100 / total), qreal(got) / qreal(total));
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, file, archive, variant, version, label, then]() {
            reply->deleteLater();
            file->write(reply->readAll());
            file->close();
            if (reply->error() != QNetworkReply::NoError) {
                Log::warning(LOGTAG, LOGMSG("Download of %1 failed: %2").arg(variant, reply->errorString()));
                QFile::remove(archive);
                then(false);
                return;
            }
            setBusy(true, tr("Unpacking %1…").arg(label));
            const QString dir = buildDir(variant);
            auto* watcher = new QFutureWatcher<QString>(this);
            connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, archive, dir, variant, version, then]() {
                const QString why = watcher->result();
                watcher->deleteLater();
                QFile::remove(archive);
                if (!why.isEmpty()) {
                    Log::warning(LOGTAG, LOGMSG("Unpacking %1: %2").arg(variant, why));
                    then(false);
                    return;
                }
                write_bytes(dir + QStringLiteral("/build.json"), QJsonDocument(QJsonObject {
                    { QStringLiteral("version"), version },
                    { QStringLiteral("downloaded"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate) },
                }).toJson(QJsonDocument::Indented));
                Log::info(LOGTAG, LOGMSG("%1 %2 ready").arg(variant, version));
                loadBuilds();
                then(true);
            });
            watcher->setFuture(QtConcurrent::run([archive, dir]() -> QString {
                // the fork: release/regular/x86/steam_api.dll (x32 in older builds) and
                // release/regular/x64/steam_api64.dll (premake5.lua's api_regular targetdir, checked
                // 2026-11-30); the original: steam_api.dll and steam_api64.dll at the top
                QString error;
                const QStringList entries = archive::list(archive, &error);
                if (entries.isEmpty())
                    return error.isEmpty() ? QStringLiteral("empty archive") : error;
                QString x32, x64;
                for (const QString& e : entries) {
                    const QString n = archive::normalized_entry(e);
                    const bool regular = !n.contains(QLatin1Char('/')) || n.contains(QLatin1String("/regular/"))
                                         || n.startsWith(QLatin1String("regular/"));
                    if (!regular)
                        continue;
                    if (n.endsWith(QLatin1String("/steam_api.dll")) || n == QLatin1String("steam_api.dll"))
                        x32 = e;
                    else if (n.endsWith(QLatin1String("/steam_api64.dll")) || n == QLatin1String("steam_api64.dll"))
                        x64 = e;
                }
                if (x32.isEmpty() || x64.isEmpty())
                    return QStringLiteral("no regular steam_api.dll / steam_api64.dll in the archive");
                QHash<QString, QString> wanted;
                wanted.insert(x32, dir + QStringLiteral("/steam_api.dll"));
                wanted.insert(x64, dir + QStringLiteral("/steam_api64.dll"));
                if (archive::extract(archive, wanted, &error) != 2)
                    return error.isEmpty() ? QStringLiteral("unpacking failed") : error;
                return QString();
            }));
        });
    };

    if (!fork) {
        fetch(LEGACY_URL, LEGACY_VERSION);
        return;
    }
    // the fork's newest release: its Windows build (emu-win-release*.7z; the VS2022 one when both are there)
    setBusy(true, tr("Looking for the newest %1…").arg(label));
    QNetworkRequest request = make_request(FORK_RELEASES, 20000);
    request.setRawHeader("Accept", "application/vnd.github+json");
    QNetworkReply* reply = m_net->get(request);
    connect(reply, &QNetworkReply::finished, this, [reply, fetch, then]() {
        reply->deleteLater();
        const QJsonObject release = QJsonDocument::fromJson(reply->readAll()).object();
        QString url;
        for (const QJsonValue& v : release.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject a = v.toObject();
            const QString name = a.value(QStringLiteral("name")).toString();
            if (!name.startsWith(QLatin1String("emu-win-release")) || !name.endsWith(QLatin1String(".7z")))
                continue;
            if (url.isEmpty() || name.contains(QLatin1String("vs22")))
                url = a.value(QStringLiteral("browser_download_url")).toString();
        }
        if (reply->error() != QNetworkReply::NoError || url.isEmpty()) {
            Log::warning(LOGTAG, LOGMSG("The fork's release list: %1").arg(reply->error() != QNetworkReply::NoError ? reply->errorString() : QStringLiteral("no Windows build")));
            then(false);
            return;
        }
        fetch(url, release.value(QStringLiteral("tag_name")).toString());
    });
}

void Goldberg::fetchSchema(quint32 appid, std::function<void(QByteArray, QHash<QString, QByteArray>)> then)
{
    setBusy(true, tr("Getting the achievement list from Steam…"));
    // DECKOS 0.2.1: with the owner's Web API key: GetSchemaForGame; without one, or when that fails:
    // Steam's public achievements page, which embeds the same list (no key needed)
    const auto from_page = [this, appid, then]() {
        const QString url = QStringLiteral("https://steamcommunity.com/stats/%1/achievements/?l=english").arg(appid);
        QNetworkReply* reply = m_net->get(make_request(url, 20000));
        connect(reply, &QNetworkReply::finished, this, [this, reply, appid, then]() {
            reply->deleteLater();
            QHash<QString, QString> image_urls;
            const QByteArray list = reply->error() == QNetworkReply::NoError
                ? goldberg::definitions_from_community_page(reply->readAll(), appid, &image_urls) : QByteArray();
            if (list.isEmpty())
                Log::warning(LOGTAG, LOGMSG("No public achievement list on Steam for app %1 (HTTP %2)")
                    .arg(appid).arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()));
            else
                Log::info(LOGTAG, LOGMSG("Achievement list for app %1 from Steam's public page").arg(appid));
            fetchIcons(list, image_urls, then);
        });
    };
    if (m_steam_key.isEmpty()) {
        from_page();
        return;
    }
    QUrl url(QStringLiteral("https://api.steampowered.com/ISteamUserStats/GetSchemaForGame/v2/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("key"), m_steam_key);
    query.addQueryItem(QStringLiteral("appid"), QString::number(appid));
    query.addQueryItem(QStringLiteral("l"), QStringLiteral("english"));
    url.setQuery(query);
    QNetworkReply* reply = m_net->get(make_request(url.toString(), 20000));
    connect(reply, &QNetworkReply::finished, this, [this, reply, appid, then, from_page]() {
        reply->deleteLater();
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QHash<QString, QString> image_urls;
        const QByteArray list = reply->error() == QNetworkReply::NoError
            ? goldberg::definitions_from_schema(reply->readAll(), &image_urls) : QByteArray();
        if (list.isEmpty()) {
            // (the URL holds the key: never logged)
            Log::warning(LOGTAG, LOGMSG("No achievement list from Steam's Web API for app %1 (HTTP %2), trying the public page").arg(appid).arg(http));
            from_page();
            return;
        }
        fetchIcons(list, image_urls, then);
    });
}

void Goldberg::fetchIcons(const QByteArray& list, const QHash<QString, QString>& image_urls,
                          std::function<void(QByteArray, QHash<QString, QByteArray>)> then)
{
    {
        if (list.isEmpty() || image_urls.isEmpty()) {
            then(list, QHash<QString, QByteArray>());
            return;
        }
        // the icons, a few at a time
        auto images = std::make_shared<QHash<QString, QByteArray>>();
        auto pending = std::make_shared<QStringList>(image_urls.keys());
        auto running = std::make_shared<int>(0);
        const int total = image_urls.size();
        auto next = std::make_shared<std::function<void()>>();
        *next = [this, images, pending, running, image_urls, list, then, total, next]() {
            while (*running < 6 && !pending->isEmpty()) {
                const QString name = pending->takeFirst();
                (*running)++;
                QNetworkReply* r = m_net->get(make_request(image_urls.value(name), 20000));
                connect(r, &QNetworkReply::finished, this, [this, r, name, images, pending, running, list, then, total, next]() {
                    r->deleteLater();
                    if (r->error() == QNetworkReply::NoError)
                        images->insert(name, r->readAll());
                    (*running)--;
                    setBusy(true, tr("Getting the achievement icons… %1 / %2").arg(total - pending->size() - *running).arg(total),
                            qreal(total - pending->size() - *running) / qreal(total));
                    if (pending->isEmpty() && *running == 0) {
                        const auto keep = *next; // (then() may end this object's job)
                        *next = nullptr;
                        then(list, *images);
                        return;
                    }
                    (*next)();
                });
            }
        };
        (*next)();
    }
}

void Goldberg::findAppId(QObject* game_obj)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    QUrl url(QStringLiteral("https://store.steampowered.com/api/storesearch/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("term"), game->title());
    query.addQueryItem(QStringLiteral("l"), QStringLiteral("english"));
    query.addQueryItem(QStringLiteral("cc"), QStringLiteral("US"));
    url.setQuery(query);
    QPointer<QObject> guard(game);
    QNetworkReply* reply = m_net->get(make_request(url.toString(), 15000));
    connect(reply, &QNetworkReply::finished, this, [this, reply, guard]() {
        reply->deleteLater();
        QVariantList out;
        for (const QJsonValue& v : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("items")).toArray()) {
            const QJsonObject item = v.toObject();
            out << QVariantMap { { QStringLiteral("id"), QString::number(item.value(QStringLiteral("id")).toInt()) },
                                 { QStringLiteral("name"), item.value(QStringLiteral("name")).toString() } };
            if (out.size() >= 5)
                break;
        }
        if (guard)
            emit appIdsFound(guard.data(), out);
    });
}


// --- unlocks -----------------------------------------------------------------------------------------

void Goldberg::rewatch()
{
    QHash<QString, Watch> next;
    // one watch per folder: a game's own entry before a folder's ("folder:" from installing in every game)
    QStringList keys = m_games.keys();
    std::stable_sort(keys.begin(), keys.end(), [](const QString& a, const QString& b) {
        return !a.startsWith(QLatin1String("folder:")) && b.startsWith(QLatin1String("folder:"));
    });
    QSet<QString> folders;
    for (const QString& key : keys) {
        const auto it = m_games.constFind(key);
        if (it->folder.isEmpty() || folders.contains(QDir::cleanPath(it->folder)))
            continue;
        folders.insert(QDir::cleanPath(it->folder));
        quint32 appid = it->appid;
        const QVariantMap m = goldberg::manifest(it->folder);
        if (!appid)
            appid = static_cast<quint32>(m.value(QStringLiteral("appid")).toLongLong());
        if (m.isEmpty() || !appid)
            continue;
        Watch w = m_watch.value(it.key());
        w.files = goldberg::unlock_files(it->folder, appid);
        next.insert(it.key(), w);
    }
    m_watch = next;
    if (m_watch.isEmpty())
        m_poll.stop();
    else if (!m_poll.isActive())
        m_poll.start();
    poll(); // primes new entries (no toasts for what was earned before)
}

void Goldberg::poll()
{
#ifdef Q_OS_ANDROID
    // in-game the session service shows them (Qt's loop sleeps behind the game); in front, nothing new
    // can unlock - just keep up with the files
    const bool announce = false;
#else
    const bool announce = m_notify;
#endif
    for (auto it = m_watch.begin(); it != m_watch.end(); ++it) {
        Watch& w = it.value();
        bool changed = !w.primed;
        for (const QString& file : w.files) {
            const QFileInfo info(file);
            const qint64 stamp = info.exists() ? info.lastModified().toMSecsSinceEpoch() + info.size() : 0;
            if (w.stamps.value(file, -1) != stamp) {
                w.stamps.insert(file, stamp);
                changed = true;
            }
        }
        if (!changed)
            continue;
        const GameEntry entry = m_games.value(it.key());
        quint32 appid = entry.appid ? entry.appid
                                    : static_cast<quint32>(goldberg::manifest(entry.folder).value(QStringLiteral("appid")).toLongLong());
        QSet<QString> earned;
        const QVector<goldberg::Achievement> list = goldberg::achievements(entry.folder, appid);
        for (const goldberg::Achievement& a : list) {
            if (!a.earned)
                continue;
            earned.insert(a.name);
            if (w.primed && announce && !w.earned.contains(a.name)) {
                const QString icon = a.icon.startsWith(QLatin1String("http")) || a.icon.isEmpty() ? a.icon : QUrl::fromLocalFile(a.icon).toString();
                Log::info(LOGTAG, LOGMSG("Achievement unlocked in %1: %2").arg(entry.title, a.title));
                emit unlocked(QVariantMap {
                    { QStringLiteral("game"), entry.title.isEmpty() ? QFileInfo(entry.folder).fileName() : entry.title },
                    { QStringLiteral("title"), a.title.isEmpty() ? a.name : a.title },
                    { QStringLiteral("description"), a.description },
                    { QStringLiteral("icon"), icon },
                });
            }
        }
        if (w.primed && earned != w.earned)
            emit installsChanged();
        w.earned = earned;
        w.primed = true;
    }
}

} // namespace deckos
