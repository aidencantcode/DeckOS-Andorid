// DeckOS
// What a game is made of on disk, for Properties › Delete / Hide: a game's entry lists one file, but a
// .cue needs its .bin tracks, a .gdi its tracks, an .m3u its discs (and their tracks), a .ccd its
// .img/.sub, an .mds its .mdf. Delete removes them all, plus the game's own folder when nothing else is
// left in it.

#pragma once

#include <QMultiHash>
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

/// Whether a Steam / Windows game's linked folder may go with the game: it is named like the game, and no
/// other game's folder is the same one or inside it. The link alone isn't enough: it can come from any
/// folder in the shortcut's path ("Games", holding every game) or be a folder picked by hand.
bool is_titled_folder(const QString& folder, const QString& title, const QStringList& other_game_folders);

/// folder names a shortcut's path has that say nothing about the game ("Games", "x64", "steamapps"...)
bool is_generic_name(const QString& name);

/// Play time of games that were removed and came back: a play history entry (`key`: a file's path) whose
/// file isn't in the library any more belongs to the one game that has the same file somewhere else, or
/// the same game under another file name (region or version tags, another file type) in the same system's
/// folder. "" when none or more than one fits, or while the old file still exists.
class PlayHistoryMatch {
public:
    /// `paths`: every game file in the library
    explicit PlayHistoryMatch(const QStringList& paths);
    QString find(const QString& key) const;

private:
    QMultiHash<QString, QString> m_by_name;  // file name -> path
    QMultiHash<QString, QString> m_by_title; // folder + clean title -> path
};

/// home, the phone's storage and their Downloads / Documents / Pictures... folders
QStringList common_protected();

} // namespace gamefiles
} // namespace deckos
