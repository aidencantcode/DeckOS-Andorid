// DeckOS
// Reading files out of .7z and .zip archives: the GoldBerg Steam emulator's Windows builds come as a
// .7z (the fork, gbe_fork) or a .zip (the original, GitLab). .7z through the LZMA SDK's decoder
// (thirdparty/lzma, public domain), .zip through miniz (thirdparty/miniz). No Qt event loop needed:
// callers run it on a worker thread (a solid .7z block is unpacked into memory whole).

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>


namespace deckos {
namespace archive {

/// Every file's path inside the archive ('/' separated), in the archive's order. Empty on error.
QStringList list(const QString& archive_path, QString* error = nullptr);

/// Writes the files named in `wanted` (path inside the archive -> file to write). Paths are compared
/// without case, with '\' and '/' alike. Returns how many were written; `error` says why one wasn't
/// (not in the archive, unreadable, a write failed).
int extract(const QString& archive_path, const QHash<QString, QString>& wanted, QString* error = nullptr);

/// the form `wanted`'s keys are compared in: lower case, '/' separators, no leading "./" or '/'
QString normalized_entry(const QString& path);

/// Unpacks a plain .tar (ustar / GNU long names / pax paths, as Android's toybox tar writes them) into
/// `dest_dir`; entries leaving that folder ("..", absolute) are skipped. Returns the files written.
int untar(const QString& tar_path, const QString& dest_dir, QString* error = nullptr);

} // namespace archive
} // namespace deckos
