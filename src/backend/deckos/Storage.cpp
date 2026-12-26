// DeckOS

#include "Storage.h"

#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <atomic>


namespace {
QMutex s_lock;
QStringList s_folders;
std::atomic<bool> s_incomplete { false };
} // namespace


namespace deckos {
namespace storage {

void set_library_folders(const QStringList& dirs)
{
    const QMutexLocker lock(&s_lock);
    s_folders = dirs;
    s_folders.removeDuplicates();
}

QStringList missing_library_folders()
{
    QStringList dirs;
    {
        const QMutexLocker lock(&s_lock);
        dirs = s_folders;
    }
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(), [](const QString& dir) { return QFileInfo(dir).isDir(); }), dirs.end());
    return dirs;
}

bool is_inside(const QString& dir, const QStringList& parents)
{
    return std::any_of(parents.cbegin(), parents.cend(), [&dir](const QString& parent) {
        return dir == parent || dir.startsWith(parent.endsWith(QLatin1Char('/')) ? parent : parent + QLatin1Char('/'));
    });
}

void set_library_incomplete(bool val) { s_incomplete = val; }
bool library_incomplete() { return s_incomplete; }

} // namespace storage
} // namespace deckos
