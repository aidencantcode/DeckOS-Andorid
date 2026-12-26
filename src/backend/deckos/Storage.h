// DeckOS
// The SD card (or a USB drive) can turn up seconds after DeckOS starts, or go away while the handheld
// sleeps. A ROM folder on it that can't be read right now isn't an emptied one: nothing may be removed
// from the library, and no half library may be kept as the start-up cache, until it is back.

#pragma once

#include <QString>
#include <QStringList>


namespace deckos {
namespace storage {

/// The folders the library's games came from (RomLibrary keeps this up to date; any thread may read it)
void set_library_folders(const QStringList& dirs);
/// Those that aren't there right now
QStringList missing_library_folders();

/// `dir` is one of `parents` or inside one
bool is_inside(const QString& dir, const QStringList& parents);

/// The library in use was read while a folder was missing: it has to be read again once that is back
void set_library_incomplete(bool);
bool library_incomplete();

} // namespace storage
} // namespace deckos
