// DeckOS - GameFiles.h

#include "GameFiles.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>


namespace {
QStringList read_lines(const QString& path)
{
    QFile f(path);
    if (f.size() > 1024 * 1024 || !f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QStringList out;
    QTextStream in(&f);
    while (!in.atEnd())
        out << in.readLine().trimmed();
    return out;
}

/// a file named in a sheet, next to it (case-insensitive fallback for files copied from Windows)
QString sibling(const QString& sheet, QString name)
{
    name = name.trimmed();
    if (name.size() >= 2 && name.startsWith(QLatin1Char('"')) && name.endsWith(QLatin1Char('"')))
        name = name.mid(1, name.size() - 2);
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (name.isEmpty())
        return QString();
    const QDir dir = QFileInfo(sheet).absoluteDir();
    const QString direct = QDir::cleanPath(QFileInfo(name).isAbsolute() ? name : dir.filePath(name));
    if (QFileInfo(direct).isFile())
        return direct;
    // only the file name, any case
    const QString base = QFileInfo(name).fileName();
    for (const QFileInfo& fi : QFileInfo(direct).absoluteDir().entryInfoList(QDir::Files)) {
        if (fi.fileName().compare(base, Qt::CaseInsensitive) == 0)
            return fi.absoluteFilePath();
    }
    return QString();
}

void collect(const QString& path, QStringList& out, QSet<QString>& seen, int depth)
{
    const QFileInfo fi(path);
    const QString abs = QDir::cleanPath(fi.absoluteFilePath());
    if (!fi.isFile() || seen.contains(abs) || depth > 3)
        return;
    seen.insert(abs);
    out << abs;

    const QString ext = fi.suffix().toLower();
    if (ext == QLatin1String("cue")) {
        static const QRegularExpression file_line(QStringLiteral("^FILE\\s+(\"[^\"]+\"|\\S+)"), QRegularExpression::CaseInsensitiveOption);
        for (const QString& line : read_lines(abs)) {
            const QRegularExpressionMatch m = file_line.match(line);
            if (m.hasMatch())
                collect(sibling(abs, m.captured(1)), out, seen, depth + 1);
        }
    } else if (ext == QLatin1String("gdi")) {
        // "1 0 4 2352 track01.bin 0" (the name may be quoted and hold spaces)
        static const QRegularExpression track(QStringLiteral("^\\d+\\s+\\d+\\s+\\d+\\s+\\d+\\s+(\"[^\"]+\"|\\S+)"));
        for (const QString& line : read_lines(abs)) {
            const QRegularExpressionMatch m = track.match(line);
            if (m.hasMatch())
                collect(sibling(abs, m.captured(1)), out, seen, depth + 1);
        }
    } else if (ext == QLatin1String("m3u") || ext == QLatin1String("m3u8")) {
        for (const QString& line : read_lines(abs)) {
            if (!line.isEmpty() && !line.startsWith(QLatin1Char('#')))
                collect(sibling(abs, line), out, seen, depth + 1);
        }
    } else if (ext == QLatin1String("ccd")) {
        for (const char* other : { "img", "sub", "cue" })
            collect(sibling(abs, fi.completeBaseName() + QLatin1Char('.') + QLatin1String(other)), out, seen, depth + 1);
    } else if (ext == QLatin1String("mds")) {
        collect(sibling(abs, fi.completeBaseName() + QStringLiteral(".mdf")), out, seen, depth + 1);
    }
}

QString clean(const QString& p)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(p));
}

/// letters and digits only, lower case
QString plain(const QString& text)
{
    QString out;
    for (const QChar ch : text.toLower()) {
        if (ch.isLetterOrNumber())
            out += ch;
    }
    return out;
}

const QStringList& standard_names()
{
    static const QStringList names { QStringLiteral("Download"), QStringLiteral("Downloads"), QStringLiteral("Documents"),
        QStringLiteral("Desktop"), QStringLiteral("Pictures"), QStringLiteral("Movies"), QStringLiteral("Music"),
        QStringLiteral("Videos"), QStringLiteral("DCIM"), QStringLiteral("Android"), QStringLiteral("AppData"),
        QStringLiteral("Games"), QStringLiteral("Steam"), QStringLiteral("ROMs") };
    return names;
}
} // namespace


namespace deckos {
namespace gamefiles {

QStringList related(const QString& path)
{
    QStringList out;
    QSet<QString> seen;
    collect(path, out, seen, 0);
    return out;
}

QStringList common_protected()
{
    QStringList roots { QDir::homePath(), QStringLiteral("/storage/emulated/0"), QStringLiteral("/sdcard") };
    QStringList out = roots;
    for (const QString& r : roots) {
        for (const QString& sub : standard_names())
            out << r + QLatin1Char('/') + sub;
    }
    return out;
}

bool is_protected(const QString& dir, const QStringList& protected_dirs)
{
    const QString d = clean(dir);
    // "C:/Games/Hades" is fine, "C:/Games" is not; "/storage/1234-ABCD/Game" is, "/storage/1234-ABCD" is not
    const bool drive = d.size() >= 2 && d.at(1) == QLatin1Char(':');
    const QStringList parts = d.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const int segments = parts.size() - (drive ? 1 : 0);
    if (d.isEmpty() || segments < (drive ? 2 : 3))
        return true;
    // an SD card's own Download, ROMs... ("/storage/1234-ABCD/Download")
    if (parts.size() == 3 && parts.first() == QLatin1String("storage") && standard_names().contains(parts.last(), Qt::CaseInsensitive))
        return true;
    for (const QString& p : protected_dirs + common_protected()) {
        const QString c = clean(p);
        if (c.isEmpty() || c == QLatin1String("-"))
            continue;
        if (c.compare(d, Qt::CaseInsensitive) == 0 || c.startsWith(d + QLatin1Char('/'), Qt::CaseInsensitive))
            return true;
    }
    return false;
}

bool is_generic_name(const QString& name)
{
    static const QStringList generic { QStringLiteral("games"), QStringLiteral("game"), QStringLiteral("pcgames"),
        QStringLiteral("steam"), QStringLiteral("steamapps"), QStringLiteral("steamlibrary"), QStringLiteral("common"),
        QStringLiteral("programfiles"), QStringLiteral("programfilesx86"), QStringLiteral("windows"), QStringLiteral("users"),
        QStringLiteral("public"), QStringLiteral("download"), QStringLiteral("downloads"), QStringLiteral("documents"),
        QStringLiteral("desktop"), QStringLiteral("bin"), QStringLiteral("binaries"), QStringLiteral("build"),
        QStringLiteral("win"), QStringLiteral("win32"), QStringLiteral("win64"), QStringLiteral("x64"), QStringLiteral("x86"),
        QStringLiteral("release"), QStringLiteral("retail"), QStringLiteral("roms"), QStringLiteral("pc") };
    const QString n = plain(name);
    return n.isEmpty() || generic.contains(n);
}

bool is_titled_folder(const QString& folder, const QString& title, const QStringList& other_game_folders)
{
    const QString d = clean(folder);
    const QString name = plain(QFileInfo(d).fileName());
    if (name.isEmpty() || is_generic_name(name) || name != plain(title))
        return false;
    for (const QString& other : other_game_folders) {
        const QString o = clean(other);
        if (o.compare(d, Qt::CaseInsensitive) == 0 || o.startsWith(d + QLatin1Char('/'), Qt::CaseInsensitive))
            return false;
    }
    return true;
}

QString own_folder(const QStringList& files, const QStringList& protected_dirs)
{
    if (files.isEmpty())
        return QString();
    const QString dir = clean(QFileInfo(files.first()).absolutePath());
    if (is_protected(dir, protected_dirs))
        return QString();
    QSet<QString> mine;
    for (const QString& f : files) {
        const QString c = clean(QFileInfo(f).absoluteFilePath());
        if (!c.startsWith(dir + QLatin1Char('/')))
            return QString(); // the game spreads over several folders: leave them
        mine.insert(c);
    }
    // anything else in there (another game, a save, a readme someone wants): not the game's own
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    static const QStringList clutter { QStringLiteral("thumbs.db"), QStringLiteral("desktop.ini"),
        QStringLiteral(".ds_store"), QStringLiteral(".nomedia") };
    while (it.hasNext()) {
        const QString f = clean(it.next());
        if (!mine.contains(f) && !clutter.contains(it.fileName().toLower()))
            return QString();
    }
    return dir;
}

namespace {
// "/roms/snes/Chrono Trigger (USA) [!].sfc" -> "snes/chrono trigger"; a game in its own folder
// ("psx/Final Fantasy VII/disc.m3u") goes by that folder's parent as well
QString title_key(const QString& path)
{
    static const QRegularExpression tags(QStringLiteral("\\s*[\\(\\[][^\\)\\]]*[\\)\\]]"));
    const QFileInfo info(path);
    QString title = info.completeBaseName().toLower();
    title.remove(tags);
    title = title.trimmed();
    if (title.isEmpty() || is_generic_name(title))
        return {};
    return info.dir().dirName().toLower() + QLatin1Char('/') + title;
}

// how many folders above the file have the same names
int shared_folders(const QString& a, const QString& b)
{
    const QStringList pa = a.toLower().split(QLatin1Char('/'));
    const QStringList pb = b.toLower().split(QLatin1Char('/'));
    int n = 0;
    while (n + 1 < pa.size() && n + 1 < pb.size() && pa.at(pa.size() - 2 - n) == pb.at(pb.size() - 2 - n))
        n++;
    return n;
}
} // namespace

PlayHistoryMatch::PlayHistoryMatch(const QStringList& paths)
{
    for (const QString& path : paths) {
        m_by_name.insert(QFileInfo(path).fileName().toLower(), path);
        const QString title = title_key(path);
        if (!title.isEmpty())
            m_by_title.insert(title, path);
    }
}

QString PlayHistoryMatch::find(const QString& key) const
{
    if (key.isEmpty() || !key.contains(QLatin1Char('/')) || QFileInfo::exists(key))
        return {};
    const QFileInfo info(key);

    const QStringList same_name = m_by_name.values(info.fileName().toLower());
    QString best;
    int best_shared = -1;
    bool tie = false;
    for (const QString& path : same_name) {
        const int shared = shared_folders(key, path);
        if (shared > best_shared) {
            best = path;
            best_shared = shared;
            tie = false;
        }
        else if (shared == best_shared) {
            tie = true;
        }
    }
    // "main.nup", "eboot.bin", "1.iso": the name alone says nothing, its folder has to be the same one
    const QString stem = info.completeBaseName();
    const bool vague = is_generic_name(stem) || stem.size() < 4;
    if (!best.isEmpty() && !tie && (best_shared > 0 || !vague))
        return best;
    if (!same_name.isEmpty())
        return {};

    const QStringList same_title = m_by_title.values(title_key(key));
    return same_title.size() == 1 ? same_title.first() : QString();
}

} // namespace gamefiles
} // namespace deckos
