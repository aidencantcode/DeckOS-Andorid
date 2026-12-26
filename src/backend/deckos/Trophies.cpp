// DeckOS
// See Trophies.h

#include "Trophies.h"

#include "Archive.h"

#include "Log.h"
#include "Paths.h"
#include "model/gaming/Game.h"
#include "model/gaming/GameFile.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtConcurrent/QtConcurrent>
#include <QtEndian>

#ifdef Q_OS_ANDROID
#include <QtAndroidExtras/QAndroidJniObject>
#endif

#include <algorithm>
#include <memory>


namespace {
const QString LOGTAG = QStringLiteral("Trophies");
#ifdef Q_OS_ANDROID
constexpr auto JNI_SESSION = "com/deckos/ingame/Session";
#endif

QByteArray read_file(const QString& path, qint64 max = 8 * 1024 * 1024)
{
    if (path.isEmpty())
        return QByteArray();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > max)
        return QByteArray();
    return file.readAll();
}

#ifdef Q_OS_ANDROID
bool write_text_file(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
}
#endif

/// the XML from its first tag on: .SFM files may carry bytes before it
QByteArray xml_part(const QByteArray& data)
{
    const int start = data.indexOf('<');
    return start <= 0 ? data : data.mid(start);
}

bool attr_true(const QStringRef& value)
{
    return value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || value == QLatin1String("1")
        || value.startsWith(QLatin1Char('y'), Qt::CaseInsensitive);
}

/// seconds or milliseconds since the epoch, whichever it looks like
qint64 epoch_ms(qint64 value)
{
    if (value <= 0)
        return 0;
    return value > 100000000000LL ? value : value * 1000;
}

QString normalized_title(const QString& text)
{
    QString out;
    for (const QChar ch : text.toLower()) {
        if (ch.isLetterOrNumber())
            out += ch;
        else if (!out.isEmpty() && !out.endsWith(QLatin1Char(' ')))
            out += QLatin1Char(' ');
    }
    return out.trimmed();
}

double title_score(const QString& a, const QString& b)
{
    const QString na = normalized_title(a);
    const QString nb = normalized_title(b);
    if (na.isEmpty() || nb.isEmpty())
        return 0.0;
    QString ca = na, cb = nb;
    ca.remove(QLatin1Char(' '));
    cb.remove(QLatin1Char(' '));
    if (ca == cb)
        return 1.0;
    const QStringList wa = na.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QStringList wb = nb.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QSet<QString> sa(wa.cbegin(), wa.cend());
    const QSet<QString> sb(wb.cbegin(), wb.cend());
    QSet<QString> common = sa;
    common.intersect(sb);
    QSet<QString> all = sa;
    all.unite(sb);
    return all.isEmpty() ? 0.0 : double(common.size()) / double(all.size());
}

/// folders named `name` under `root` (itself included), at most `depth` levels down
QStringList find_named_dirs(const QString& root, const QString& name, int depth)
{
    QStringList out;
    if (QFileInfo(root).fileName().compare(name, Qt::CaseInsensitive) == 0)
        out << root;
    QStringList level { root };
    int visited = 0;
    for (int d = 0; d < depth && !level.isEmpty(); d++) {
        QStringList next;
        for (const QString& dir : level) {
            const QFileInfoList subs = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable);
            for (const QFileInfo& sub : subs) {
                if (++visited > 4000)
                    return out;
                if (sub.fileName().compare(name, Qt::CaseInsensitive) == 0)
                    out << sub.absoluteFilePath();
                else
                    next << sub.absoluteFilePath();
            }
        }
        level = next;
    }
    return out;
}

QStringList subdirs(const QString& dir)
{
    QStringList out;
    for (const QFileInfo& info : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name))
        out << info.absoluteFilePath();
    return out;
}

QString existing(const QString& dir, const QStringList& names)
{
    for (const QString& name : names) {
        const QString path = dir + QLatin1Char('/') + name;
        if (QFileInfo::exists(path))
            return path;
        if (QFileInfo::exists(dir + QLatin1Char('/') + name.toLower()))
            return dir + QLatin1Char('/') + name.toLower();
    }
    return QString();
}

void attach_icons(deckos::trophies::Set& set, const QString& icon_dir)
{
    if (icon_dir.isEmpty())
        return;
    for (deckos::trophies::Trophy& t : set.trophies) {
        const QString name = QStringLiteral("TROP%1.PNG").arg(t.id, 3, 10, QLatin1Char('0'));
        t.icon = existing(icon_dir, { name });
    }
    set.icon = existing(icon_dir, { QStringLiteral("ICON0.PNG") });
}

/// a greyed copy of a trophy icon, for the locked ones (cached)
QString gray_icon(const QString& path)
{
    if (path.isEmpty())
        return QString();
    const QString key = QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString out = paths::writableCacheDir() + QStringLiteral("/trophy-gray/") + key + QStringLiteral(".png");
    const QFileInfo src(path);
    const QFileInfo dst(out);
    if (dst.exists() && dst.lastModified() >= src.lastModified())
        return out;
    QImage image(path);
    if (image.isNull())
        return path;
    QImage gray = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < gray.height(); y++) {
        QRgb* line = reinterpret_cast<QRgb*>(gray.scanLine(y));
        for (int x = 0; x < gray.width(); x++) {
            const int v = qGray(line[x]) * 6 / 10 + 20;
            line[x] = qRgba(v, v, v, qAlpha(line[x]));
        }
    }
    QDir().mkpath(dst.absolutePath());
    return gray.save(out, "PNG") ? out : path;
}

QString file_url(const QString& path)
{
    return path.isEmpty() ? QString() : QUrl::fromLocalFile(path).toString();
}

/// PARAM.SFO's TITLE_ID
QString sfo_title_id(const QString& path)
{
    const QByteArray data = read_file(path, 256 * 1024);
    if (data.size() < 20 || !data.startsWith(QByteArray("\0PSF", 4)))
        return QString();
    const auto* raw = reinterpret_cast<const uchar*>(data.constData());
    const quint32 key_table = qFromLittleEndian<quint32>(raw + 8);
    const quint32 data_table = qFromLittleEndian<quint32>(raw + 12);
    const quint32 count = qFromLittleEndian<quint32>(raw + 16);
    for (quint32 i = 0; i < count && 20 + (i + 1) * 16 <= quint32(data.size()); i++) {
        const uchar* entry = raw + 20 + i * 16;
        const quint16 key_offset = qFromLittleEndian<quint16>(entry);
        const quint32 len = qFromLittleEndian<quint32>(entry + 4);
        const quint32 offset = qFromLittleEndian<quint32>(entry + 12);
        const int key_pos = int(key_table + key_offset);
        if (key_pos >= data.size())
            continue;
        const QByteArray key(data.constData() + key_pos);
        if (key != "TITLE_ID")
            continue;
        const int value_pos = int(data_table + offset);
        if (value_pos + int(len) > data.size())
            return QString();
        return QString::fromLatin1(data.constData() + value_pos, int(len)).remove(QChar(0)).trimmed();
    }
    return QString();
}

const QRegularExpression& title_id_pattern()
{
    static const QRegularExpression re(QStringLiteral("\\b([A-Z]{4})[-_]?(\\d{5})\\b"));
    return re;
}
} // namespace


namespace deckos {
namespace trophies {

int Set::unlockedCount() const
{
    int n = 0;
    for (const Trophy& t : trophies)
        if (t.unlocked) n++;
    return n;
}

bool parse_conf(const QByteArray& xml, Set& out)
{
    QXmlStreamReader r(xml_part(xml));
    Trophy current;
    bool in_trophy = false;
    bool any = false;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const QStringRef name = r.name();
            if (name == QLatin1String("trophyconf")) {
                any = true;
            } else if (name == QLatin1String("trophy")) {
                current = Trophy();
                const QXmlStreamAttributes a = r.attributes();
                bool ok = false;
                current.id = a.value(QStringLiteral("id")).toInt(&ok);
                if (!ok) current.id = -1;
                current.hidden = attr_true(a.value(QStringLiteral("hidden")));
                const QStringRef type = a.value(QStringLiteral("ttype"));
                current.grade = type.isEmpty() ? QChar() : type.at(0).toUpper();
                if (a.hasAttribute(QStringLiteral("unlockstate")))
                    current.unlocked = attr_true(a.value(QStringLiteral("unlockstate")));
                if (a.hasAttribute(QStringLiteral("timestamp")))
                    current.time = epoch_ms(a.value(QStringLiteral("timestamp")).toLongLong());
                in_trophy = true;
            } else if (name == QLatin1String("name") && in_trophy) {
                current.name = r.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            } else if (name == QLatin1String("detail") && in_trophy) {
                current.detail = r.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            } else if (name == QLatin1String("title-name")) {
                out.title = r.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            } else if (name == QLatin1String("npcommid") && out.commId.isEmpty()) {
                out.commId = r.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            }
        } else if (r.isEndElement() && r.name() == QLatin1String("trophy")) {
            if (in_trophy && current.id >= 0)
                out.trophies.append(current);
            in_trophy = false;
        }
    }
    std::sort(out.trophies.begin(), out.trophies.end(), [](const Trophy& a, const Trophy& b) { return a.id < b.id; });
    return any && !out.trophies.isEmpty();
}

void apply_names(const QByteArray& xml, Set& out)
{
    Set names;
    if (!parse_conf(xml, names))
        return;
    if (!names.title.isEmpty())
        out.title = names.title;
    for (const Trophy& n : names.trophies) {
        for (Trophy& t : out.trophies) {
            if (t.id != n.id)
                continue;
            if (!n.name.isEmpty()) t.name = n.name;
            if (!n.detail.isEmpty()) t.detail = n.detail;
            break;
        }
    }
}

QHash<int, QPair<bool, qint64>> parse_tropusr_rpcs3(const QByteArray& data)
{
    // TROPUSR.h: header (magic 0x818F54AD, unk, tables_count, unk, 32 reserved) at 0, then table
    // headers of 32 bytes (type, entries_size, unk, entries_count, u64 offset, u64 reserved), all
    // big-endian. A record is 16 header bytes + entries_size: table 4 = grades, table 6 = unlocks.
    QHash<int, QPair<bool, qint64>> out;
    if (data.size() < 0x30)
        return out;
    const auto* raw = reinterpret_cast<const uchar*>(data.constData());
    const qint64 size = data.size();
    if (qFromBigEndian<quint32>(raw) != 0x818F54ADu)
        return out;
    const quint32 tables = qFromBigEndian<quint32>(raw + 8);
    if (tables == 0 || tables > 32)
        return out;
    for (quint32 t = 0; t < tables; t++) {
        const qint64 head = 0x30 + qint64(t) * 32;
        if (head + 32 > size)
            break;
        const quint32 type = qFromBigEndian<quint32>(raw + head);
        const quint32 entry_size = qFromBigEndian<quint32>(raw + head + 4);
        const quint32 count = qFromBigEndian<quint32>(raw + head + 12);
        const quint64 offset = qFromBigEndian<quint64>(raw + head + 16);
        if (type != 6 || entry_size == 0 || entry_size > 4096 || count > 4096)
            continue;
        const qint64 stride = 16 + qint64(entry_size);
        for (quint32 i = 0; i < count; i++) {
            const qint64 base = qint64(offset) + qint64(i) * stride;
            if (base < 0 || base + std::max<qint64>(stride, 48) > size)
                break;
            const uchar* body = raw + base + 16;
            const int id = int(qFromBigEndian<quint32>(body));
            const bool unlocked = qFromBigEndian<quint32>(body + 4) == 1;
            const qint64 tick = qint64(qFromBigEndian<quint64>(body + 24));
            // CellRtcTick: microseconds from 0001-01-01 UTC
            const qint64 rtc_epoch_us = 62135596800LL * 1000000LL;
            const qint64 ms = tick > rtc_epoch_us ? (tick - rtc_epoch_us) / 1000 : 0;
            out.insert(id, qMakePair(unlocked, unlocked ? ms : qint64(0)));
        }
    }
    return out;
}

QHash<int, QPair<bool, qint64>> parse_tropusr_vita3k(const QByteArray& data)
{
    // Vita3K np/trophy/context.cpp, save_trophy_progress_file(), little-endian: magic 0x12D5819A,
    // u32[4] unlock bits, u32[4] availability, group count, trophy count, platinum id,
    // u32[16] per group, u64[128] unlock times (Unix seconds), u32[128] grades
    QHash<int, QPair<bool, qint64>> out;
    const int kTimes = 4 + 16 + 16 + 4 + 4 + 4 + 64;
    if (data.size() < kTimes + 8)
        return out;
    const auto* raw = reinterpret_cast<const uchar*>(data.constData());
    if (qFromLittleEndian<quint32>(raw) != 0x12D5819Au)
        return out;
    const quint32 count = qFromLittleEndian<quint32>(raw + 40);
    for (quint32 id = 0; id < 128 && id < count; id++) {
        const quint32 word = qFromLittleEndian<quint32>(raw + 4 + (id >> 5) * 4);
        const bool unlocked = (word >> (id & 31)) & 1u;
        qint64 ms = 0;
        const int at = kTimes + int(id) * 8;
        if (unlocked && at + 8 <= data.size())
            ms = epoch_ms(qint64(qFromLittleEndian<quint64>(raw + at)));
        out.insert(int(id), qMakePair(unlocked, ms));
    }
    return out;
}

namespace {
Set read_rpcs3(const QString& dir)
{
    Set set;
    set.kind = QStringLiteral("ps3");
    set.folder = dir;
    set.commId = QFileInfo(dir).fileName();
    if (!parse_conf(read_file(existing(dir, { QStringLiteral("TROPCONF.SFM") })), set))
        return Set();
    const QString names = existing(dir, { QStringLiteral("TROP.SFM") });
    if (!names.isEmpty())
        apply_names(read_file(names), set);
    const auto state = parse_tropusr_rpcs3(read_file(existing(dir, { QStringLiteral("TROPUSR.DAT") })));
    for (Trophy& t : set.trophies) {
        const auto it = state.constFind(t.id);
        if (it != state.cend()) {
            t.unlocked = it->first;
            t.time = it->second;
        }
    }
    attach_icons(set, dir);
    return set;
}

Set read_vita3k(const QString& conf_dir, const QString& data_dir)
{
    Set set;
    set.kind = QStringLiteral("vita");
    set.folder = conf_dir;
    set.commId = QFileInfo(conf_dir).fileName();
    if (!parse_conf(read_file(existing(conf_dir, { QStringLiteral("TROPCONF.SFM") })), set))
        return Set();
    // English (TROP_01), else the default language
    const QString names = existing(conf_dir, { QStringLiteral("TROP_01.SFM"), QStringLiteral("TROP.SFM") });
    if (!names.isEmpty())
        apply_names(read_file(names), set);
    const auto state = parse_tropusr_vita3k(read_file(existing(data_dir, { QStringLiteral("TROPUSR.DAT") })));
    for (Trophy& t : set.trophies) {
        const auto it = state.constFind(t.id);
        if (it != state.cend()) {
            t.unlocked = it->first;
            t.time = it->second;
        }
    }
    attach_icons(set, conf_dir);
    return set;
}

Set read_shadps4(const QString& xml_path, const QString& icons_dir)
{
    Set set;
    set.kind = QStringLiteral("ps4");
    set.folder = QFileInfo(xml_path).absolutePath();
    if (!parse_conf(read_file(xml_path), set))
        return Set();
    if (set.commId.isEmpty())
        set.commId = QFileInfo(xml_path).completeBaseName();
    attach_icons(set, icons_dir);
    return set;
}
} // namespace

QVector<Set> find_sets(const QString& kind, const QString& root)
{
    QVector<Set> out;
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return out;

    if (kind == QLatin1String("ps3")) {
        // <dev_hdd0>/home/<user>/trophy/<NPCOMMID>/, or `root` is a trophy folder or one set
        QStringList trophy_dirs;
        for (const QString& hdd : find_named_dirs(root, QStringLiteral("dev_hdd0"), 3)) {
            for (const QString& user : subdirs(hdd + QStringLiteral("/home")))
                trophy_dirs << user + QStringLiteral("/trophy");
        }
        if (trophy_dirs.isEmpty())
            trophy_dirs = find_named_dirs(root, QStringLiteral("trophy"), 4);
        if (!existing(root, { QStringLiteral("TROPCONF.SFM") }).isEmpty())
            trophy_dirs = QStringList { QFileInfo(root).absolutePath() };
        for (const QString& dir : trophy_dirs) {
            for (const QString& set_dir : subdirs(dir)) {
                Set set = read_rpcs3(set_dir);
                if (!set.trophies.isEmpty())
                    out << set;
            }
        }
    } else if (kind == QLatin1String("vita")) {
        // ux0/user/<user>/trophy/conf/<NPCOMMID> + ux0/user/<user>/trophy/data/<NPCOMMID>
        QStringList trophy_dirs;
        for (const QString& ux0 : find_named_dirs(root, QStringLiteral("ux0"), 3)) {
            for (const QString& user : subdirs(ux0 + QStringLiteral("/user")))
                trophy_dirs << user + QStringLiteral("/trophy");
        }
        if (trophy_dirs.isEmpty())
            trophy_dirs = find_named_dirs(root, QStringLiteral("trophy"), 4);
        for (const QString& dir : trophy_dirs) {
            for (const QString& conf : subdirs(dir + QStringLiteral("/conf"))) {
                Set set = read_vita3k(conf, dir + QStringLiteral("/data/") + QFileInfo(conf).fileName());
                if (!set.trophies.isEmpty())
                    out << set;
            }
        }
    } else if (kind == QLatin1String("ps4")) {
        // the user's copies: <home>/<user>/trophy/<NPCOMMID>.xml; icons: <trophy dir>/<NPCOMMID>/Icons
        QHash<QString, QString> icons; // NPCOMMID -> Icons folder
        const QStringList trophy_dirs = find_named_dirs(root, QStringLiteral("trophy"), 5);
        for (const QString& dir : trophy_dirs) {
            for (const QString& set_dir : subdirs(dir)) {
                const QString icon_dir = existing(set_dir, { QStringLiteral("Icons") });
                if (!icon_dir.isEmpty())
                    icons.insert(QFileInfo(set_dir).fileName().toUpper(), icon_dir);
            }
        }
        QSet<QString> seen;
        for (const QString& dir : trophy_dirs) {
            for (const QFileInfo& xml : QDir(dir).entryInfoList({ QStringLiteral("*.xml"), QStringLiteral("*.XML") }, QDir::Files)) {
                const QString comm = xml.completeBaseName().toUpper();
                Set set = read_shadps4(xml.absoluteFilePath(), icons.value(comm));
                if (!set.trophies.isEmpty() && !seen.contains(comm)) {
                    seen.insert(comm);
                    out << set;
                }
            }
        }
        // older builds: game_data/<TITLEID>/TrophyFiles/trophy00/Xml/TROP.XML (state inside)
        for (const QString& files : find_named_dirs(root, QStringLiteral("TrophyFiles"), 4)) {
            for (const QString& trophy : subdirs(files)) {
                const QString xml = existing(trophy + QStringLiteral("/Xml"), { QStringLiteral("TROP.XML") });
                if (xml.isEmpty())
                    continue;
                Set set = read_shadps4(xml, existing(trophy, { QStringLiteral("Icons") }));
                set.commId = QFileInfo(QFileInfo(files).absolutePath()).fileName(); // the title id
                if (!set.trophies.isEmpty())
                    out << set;
            }
        }
    }
    return out;
}

int match_set(const QVector<Set>& sets, const QString& comm_id, const QString& title)
{
    if (!comm_id.isEmpty()) {
        const QString want = comm_id.toUpper();
        for (int i = 0; i < sets.size(); i++) {
            const QString have = sets.at(i).commId.toUpper();
            if (have == want || have.section(QLatin1Char('_'), 0, 0) == want.section(QLatin1Char('_'), 0, 0))
                return i;
        }
    }
    int best = -1;
    double best_score = 0.0;
    for (int i = 0; i < sets.size(); i++) {
        const double score = title_score(sets.at(i).title, title);
        if (score > best_score) {
            best_score = score;
            best = i;
        }
    }
    return best_score >= 0.6 ? best : -1;
}

QString title_id_for(const QString& game_path)
{
    const QFileInfo info(game_path);
    if (info.isDir()) {
        for (const QString& sfo : { QStringLiteral("PS3_GAME/PARAM.SFO"), QStringLiteral("sce_sys/param.sfo"),
                                    QStringLiteral("PARAM.SFO") }) {
            const QString id = sfo_title_id(game_path + QLatin1Char('/') + sfo);
            if (!id.isEmpty())
                return id;
        }
    } else if (info.isFile() && info.size() > 0 && info.size() < 512) {
        // .ps3 / .psvita / .ps4 files hold the id (ES-DE's convention)
        const QString content = QString::fromUtf8(read_file(game_path, 512)).trimmed();
        const QRegularExpressionMatch m = title_id_pattern().match(content.toUpper());
        if (m.hasMatch() && m.capturedStart() == 0)
            return m.captured(1) + m.captured(2);
    }
    const QRegularExpressionMatch m = title_id_pattern().match(info.fileName().toUpper());
    return m.hasMatch() ? m.captured(1) + m.captured(2) : QString();
}

QStringList comm_ids_in(const QString& game_path)
{
    QStringList out;
    if (!QFileInfo(game_path).isDir())
        return out;
    for (const QString& sub : { QStringLiteral("PS3_GAME/TROPDIR"), QStringLiteral("TROPDIR"), QStringLiteral("sce_sys/trophy") }) {
        for (const QString& dir : subdirs(game_path + QLatin1Char('/') + sub))
            out << QFileInfo(dir).fileName();
    }
    return out;
}

} // namespace trophies


// --- the service ---------------------------------------------------------------------------------------

Trophies::Trophies(QObject* parent)
    : QObject(parent)
{}

QStringList Trophies::defaultFolders(const QString& kind) const
{
    const QString sd = QStringLiteral("/storage/emulated/0/");
    if (kind == QLatin1String("ps3")) {
        return {
            sd + QStringLiteral("ARMSX3"), sd + QStringLiteral("armsx3"),
            sd + QStringLiteral("Android/data/com.armsx3/files"), sd + QStringLiteral("Android/data/com.armsx3.play/files"),
            sd + QStringLiteral("Android/data/com.ps3native.standard/files"), sd + QStringLiteral("PS3Native"),
            sd + QStringLiteral("Android/data/aenu.aps3e/files"),
        };
    }
    if (kind == QLatin1String("vita")) {
        return {
            sd + QStringLiteral("Vita3K"), sd + QStringLiteral("vita3k"),
            sd + QStringLiteral("Android/data/org.vita3k.emulator/files/vita"),
            sd + QStringLiteral("Android/data/org.vita3k.emulator.plus/files/vita"),
            sd + QStringLiteral("Android/data/com.sbro.emucorev/files/vita"),
        };
    }
    if (kind == QLatin1String("ps4")) {
        return {
            sd + QStringLiteral("shadPS4"), sd + QStringLiteral("Bachata-S4"),
            sd + QStringLiteral("Android/data/com.bachatas4.android.github/files"),
            sd + QStringLiteral("Android/data/com.bachatas4.plusapp/files"),
        };
    }
    return {};
}

namespace {
#ifdef Q_OS_ANDROID
QString copy_dir_for(const QString& folder)
{
    const QString key = QString::fromLatin1(QCryptographicHash::hash(folder.toUtf8(), QCryptographicHash::Md5).toHex().left(12));
    return paths::writableCacheDir() + QStringLiteral("/trophy-copies/") + key;
}
#endif

/// Android/data/<package>: other apps can't list it since Android 11 (MANAGE_EXTERNAL_STORAGE or not)
bool hidden_folder(const QString& folder)
{
    return folder.contains(QLatin1String("/Android/data/")) && QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
}
} // namespace

void Trophies::copyHidden(const QString& folder)
{
#ifdef Q_OS_ANDROID
    // one copy at a time per folder, and not again within a minute (each candidate folder costs a
    // root command, even one that isn't there)
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_copying.contains(folder) || now - m_last_copy.value(folder, 0) < 60 * 1000)
        return;
    m_last_copy.insert(folder, now);
    const QString dst = copy_dir_for(folder);
    // the privileged shell packs the folder's "trophy" folders into a tar DeckOS made (it can only write
    // into DeckOS's own files: Privileged.java), "done" goes into the marker; DeckOS unpacks the tar
    const QString key = QFileInfo(dst).fileName();
    const QString tar = QAndroidJniObject::callStaticObjectMethod(JNI_SESSION, "copyTrophyFolders",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
        QAndroidJniObject::fromString(folder).object<jstring>(), QAndroidJniObject::fromString(key).object<jstring>()).toString();
    if (tar.isEmpty())
        return;
    m_copying.insert(folder);
    Log::info(LOGTAG, LOGMSG("Reading the trophy folders of `%1` through PServer / root").arg(folder));
    auto* timer = new QTimer(this);
    auto tries = std::make_shared<int>(0);
    timer->setInterval(400);
    connect(timer, &QTimer::timeout, this, [this, timer, tries, tar, dst, folder]() {
        const bool done = read_file(tar + QStringLiteral(".done"), 64).trimmed() == "done";
        if (!done && ++(*tries) <= 75)
            return;
        timer->stop();
        timer->deleteLater();
        m_copying.remove(folder);
        if (done) {
            QDir(dst).removeRecursively();
            QDir().mkpath(dst);
            const int files = archive::untar(tar, dst);
            write_text_file(dst + QStringLiteral(".done"), QByteArray::number(files));
            Log::info(LOGTAG, LOGMSG("%1 trophy files read from `%2`").arg(files).arg(folder));
        }
        emit refreshed();
    });
    timer->start();
#else
    Q_UNUSED(folder);
#endif
}

namespace {
struct Answer {
    QVariantMap data;
    QStringList hidden;     // the Android/data folders on the way: DeckOS reads copies of them
    bool no_sets = false;
};

/// everything that reads files; runs on a worker thread
Answer read_trophies(const QString& kind, const QStringList& folders, const QString& game_path, const QString& game_title)
{
    const auto tr = [](const char* text) { return Trophies::tr(text); };
    Answer answer;
    QVariantMap& out = answer.data;
    out.insert(QStringLiteral("kind"), kind);
    out.insert(QStringLiteral("found"), false);

    QVector<trophies::Set> sets;
    QString used;
    QString read_dir; // `used`, or the copy of it DeckOS reads (Android/data)
    for (const QString& dir : folders) {
        QString read_from = dir;
        if (hidden_folder(dir)) {
#ifdef Q_OS_ANDROID
            // read through a copy PServer / root makes (loadForGame asks for a fresh one)
            const QString copy = copy_dir_for(dir);
            answer.hidden << dir;
            if (!QFileInfo::exists(copy + QStringLiteral(".done")))
                continue;
            read_from = copy;
#else
            continue;
#endif
        }
        const QVector<trophies::Set> found = trophies::find_sets(kind, read_from);
        if (!found.isEmpty()) {
            sets = found;
            used = dir;
            read_dir = read_from;
            break;
        }
    }
    out.insert(QStringLiteral("folder"), used);
    if (sets.isEmpty()) {
        out.insert(QStringLiteral("note"), tr("No trophies found yet. Play the game once, or set the emulator's data folder in Settings › Systems."));
        answer.no_sets = true;
        return answer;
    }

    // the game's own NPCOMMID: its folder (PS3_GAME/TROPDIR, sce_sys/trophy), else the installed copy's
    QStringList comm_ids = trophies::comm_ids_in(game_path);
    const QString title_id = trophies::title_id_for(game_path);
    if (comm_ids.isEmpty() && !title_id.isEmpty()) {
        for (const QString& hdd : find_named_dirs(read_dir, QStringLiteral("dev_hdd0"), 3))
            for (const QString& dir : subdirs(hdd + QStringLiteral("/game/") + title_id + QStringLiteral("/TROPDIR")))
                comm_ids << QFileInfo(dir).fileName();
        for (const QString& ux0 : find_named_dirs(read_dir, QStringLiteral("ux0"), 3))
            for (const QString& dir : subdirs(ux0 + QStringLiteral("/app/") + title_id + QStringLiteral("/sce_sys/trophy")))
                comm_ids << QFileInfo(dir).fileName();
        comm_ids << title_id; // shadPS4's older layout names sets by title id
    }
    int index = -1;
    for (const QString& id : comm_ids) {
        index = trophies::match_set(sets, id, QString());
        if (index >= 0)
            break;
    }
    if (index < 0)
        index = trophies::match_set(sets, QString(), game_title);
    if (index < 0) {
        out.insert(QStringLiteral("note"), tr("No trophies for this game yet (%1 sets found). Play it once with the emulator.").arg(sets.size()));
        return answer;
    }

    const trophies::Set& set = sets.at(index);
    static const QHash<QChar, int> points { { QLatin1Char('B'), 15 }, { QLatin1Char('S'), 30 }, { QLatin1Char('G'), 90 }, { QLatin1Char('P'), 180 } };
    QVariantList list;
    int earned = 0;
    int total_points = 0;
    for (const trophies::Trophy& t : set.trophies) {
        const bool hide = t.hidden && !t.unlocked;
        const int pts = points.value(t.grade, 0);
        total_points += pts;
        if (t.unlocked) earned++;
        list << QVariantMap {
            { QStringLiteral("id"), t.id },
            { QStringLiteral("title"), hide ? tr("Hidden trophy") : t.name },
            { QStringLiteral("description"), hide ? tr("Keep playing to find out.") : t.detail },
            { QStringLiteral("badgeUrl"), file_url(t.icon) },
            { QStringLiteral("badgeLocked"), file_url(gray_icon(t.icon)) },
            { QStringLiteral("earned"), t.unlocked },
            { QStringLiteral("dateEarned"), t.unlocked && t.time > 0
                  ? QDateTime::fromMSecsSinceEpoch(t.time).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString() },
            { QStringLiteral("grade"), QString(t.grade) },
            { QStringLiteral("hidden"), t.hidden },
            { QStringLiteral("points"), pts },
        };
    }
    out.insert(QStringLiteral("found"), true);
    out.insert(QStringLiteral("title"), set.title);
    out.insert(QStringLiteral("commId"), set.commId);
    out.insert(QStringLiteral("icon"), file_url(set.icon));
    out.insert(QStringLiteral("total"), set.trophies.size());
    out.insert(QStringLiteral("earned"), earned);
    out.insert(QStringLiteral("points"), total_points);
    out.insert(QStringLiteral("list"), list);
    return answer;
}
} // namespace

void Trophies::loadForGame(QObject* game_obj, const QString& kind, const QString& folder)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    const auto& files = game->filesModel()->entries();
    const QString path = files.empty() ? QString() : files.front()->fileinfo().absoluteFilePath();
    const QString title = game->title();
    const QStringList folders = folder.isEmpty() ? defaultFolders(kind) : QStringList { folder };

    const int round = ++m_round;
    const QPointer<model::Game> guard(game);
    auto* watcher = new QFutureWatcher<Answer>(this);
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, watcher, guard, round]() {
        Answer answer = watcher->result();
        watcher->deleteLater();
        if (!guard || round != m_round)
            return;
        bool waiting = false;
        for (const QString& dir : qAsConst(answer.hidden)) {
            copyHidden(dir); // at most once a minute; refreshed() when it's there
            waiting = waiting || m_copying.contains(dir);
        }
        if (answer.no_sets && waiting)
            answer.data.insert(QStringLiteral("note"), tr("Reading the emulator's folder…"));
        emit loaded(guard.data(), answer.data);
    });
    watcher->setFuture(QtConcurrent::run([kind, folders, path, title]() { return read_trophies(kind, folders, path, title); }));
}

} // namespace deckos
