// DeckOS
// What a game is made of on disk, for Properties › Delete / Hide: a game's entry lists one file, but a
// .cue needs its .bin tracks, a .gdi its tracks, an .m3u its discs (and their tracks), a .ccd its
// .img/.sub, an .mds its .mdf. Delete removes them all, plus the game's own folder when nothing else is
// left in it.

#pragma once

#include <QString>
#include <QStringList>


namespace deckos {
namespace gamefiles {

/// `path` and every file it needs (absolute, existing, no duplicates; `path` first)
QStringList related(const QString& path);

/// The folder holding the game, when it is the game's own: only `files` in it (and folders that hold
/// nothing else), and not one of `protected_dirs` or above one. "" otherwise.
QString own_folder(const QStringList& files, const QStringList& protected_dirs);

/// a folder DeckOS must never delete: one of `protected_dirs`, one that holds one, one of
/// common_protected(), or a short path ("/", "/storage/1234-ABCD", "C:/Games")
bool is_protected(const QString& dir, const QStringList& protected_dirs);

/// home, the phone's storage and their Downloads / Documents / Pictures... folders
QStringList common_protected();

} // namespace gamefiles
} // namespace deckos
