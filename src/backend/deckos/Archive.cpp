// DeckOS
// See Archive.h

#include "Archive.h"

#include "Log.h"

#include "lzma/7z.h"
#include "lzma/7zAlloc.h"
#include "lzma/7zCrc.h"
#include "miniz/miniz.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <mutex>
#include <vector>


namespace {
const QString LOGTAG = QStringLiteral("Archive");

bool is_7z(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    static const QByteArray magic("7z\xBC\xAF\x27\x1C", 6);
    return file.read(6) == magic;
}

bool write_file(const QString& path, const char* data, qint64 size)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    if (size > 0 && out.write(data, size) != size)
        return false;
    return out.commit();
}


// --- 7z: the LZMA SDK reads through QFile ----------------------------------------------------------

struct QtInStream {
    ISeekInStream vt; // first: the SDK hands this pointer back
    QFile* file;
};

SRes qt_read(ISeekInStreamPtr pp, void* buf, size_t* size)
{
    QFile* file = reinterpret_cast<const QtInStream*>(pp)->file;
    if (*size == 0)
        return SZ_OK;
    const qint64 got = file->read(static_cast<char*>(buf), static_cast<qint64>(*size));
    if (got < 0) {
        *size = 0;
        return SZ_ERROR_READ;
    }
    *size = static_cast<size_t>(got);
    return SZ_OK;
}

SRes qt_seek(ISeekInStreamPtr pp, Int64* pos, ESzSeek origin)
{
    QFile* file = reinterpret_cast<const QtInStream*>(pp)->file;
    qint64 target = *pos;
    if (origin == SZ_SEEK_CUR)
        target += file->pos();
    else if (origin == SZ_SEEK_END)
        target += file->size();
    if (target < 0 || !file->seek(target))
        return SZ_ERROR_READ;
    *pos = target;
    return SZ_OK;
}

const ISzAlloc g_alloc = { SzAlloc, SzFree };
const ISzAlloc g_alloc_temp = { SzAllocTemp, SzFreeTemp };

QString sres_text(SRes res)
{
    switch (res) {
        case SZ_ERROR_DATA: return QStringLiteral("damaged data");
        case SZ_ERROR_MEM: return QStringLiteral("not enough memory");
        case SZ_ERROR_CRC: return QStringLiteral("checksum error");
        case SZ_ERROR_UNSUPPORTED: return QStringLiteral("unsupported compression");
        case SZ_ERROR_NO_ARCHIVE: return QStringLiteral("not a 7z archive");
        case SZ_ERROR_INPUT_EOF: return QStringLiteral("the file is cut short");
        case SZ_ERROR_READ: return QStringLiteral("read error");
        default: return QStringLiteral("7z error %1").arg(res);
    }
}

/// Opens `path`, calls `each(index, inner path)` for every file (not folders); `each` returns true to
/// have that file unpacked, then `got(inner path, data, size)` gets it. False and `error` on failure.
template <typename Each, typename Got>
bool walk_7z(const QString& path, Each each, Got got, QString* error)
{
    static std::once_flag crc_once;
    std::call_once(crc_once, []() { CrcGenerateTable(); });

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("can't open %1").arg(path);
        return false;
    }
    QtInStream in;
    in.vt.Read = qt_read;
    in.vt.Seek = qt_seek;
    in.file = &file;

    const size_t kBufSize = 1 << 18;
    CLookToRead2 look;
    LookToRead2_CreateVTable(&look, False);
    look.buf = static_cast<Byte*>(ISzAlloc_Alloc(&g_alloc, kBufSize));
    if (!look.buf) {
        if (error) *error = sres_text(SZ_ERROR_MEM);
        return false;
    }
    look.bufSize = kBufSize;
    look.realStream = &in.vt;
    LookToRead2_INIT(&look);

    CSzArEx db;
    SzArEx_Init(&db);
    SRes res = SzArEx_Open(&db, &look.vt, &g_alloc, &g_alloc_temp);

    UInt32 block_index = 0xFFFFFFFF;
    Byte* out_buffer = nullptr;
    size_t out_buffer_size = 0;
    std::vector<UInt16> name;
    for (UInt32 i = 0; res == SZ_OK && i < db.NumFiles; i++) {
        if (SzArEx_IsDir(&db, i))
            continue;
        const size_t len = SzArEx_GetFileNameUtf16(&db, i, nullptr);
        name.assign(len + 1, 0);
        SzArEx_GetFileNameUtf16(&db, i, name.data());
        const QString inner = QString::fromUtf16(name.data(), len > 0 ? static_cast<int>(len - 1) : 0);
        if (!each(i, inner))
            continue;
        size_t offset = 0;
        size_t processed = 0;
        res = SzArEx_Extract(&db, &look.vt, i, &block_index, &out_buffer, &out_buffer_size,
                             &offset, &processed, &g_alloc, &g_alloc_temp);
        if (res == SZ_OK && !got(inner, reinterpret_cast<const char*>(out_buffer + offset), static_cast<qint64>(processed))) {
            res = SZ_ERROR_WRITE;
            if (error) *error = QStringLiteral("can't write %1").arg(inner);
        }
    }

    ISzAlloc_Free(&g_alloc, out_buffer);
    SzArEx_Free(&db, &g_alloc);
    ISzAlloc_Free(&g_alloc, look.buf);
    if (res != SZ_OK && res != SZ_ERROR_WRITE && error)
        *error = sres_text(res);
    return res == SZ_OK;
}


// --- zip: miniz through QFile -----------------------------------------------------------------------

size_t zip_read(void* opaque, mz_uint64 offset, void* buffer, size_t requested)
{
    auto file = static_cast<QFile*>(opaque);
    if (!file->seek(static_cast<qint64>(offset)))
        return 0;
    const qint64 got = file->read(static_cast<char*>(buffer), static_cast<qint64>(requested));
    return got > 0 ? static_cast<size_t>(got) : 0;
}

template <typename Each, typename Got>
bool walk_zip(const QString& path, Each each, Got got, QString* error)
{
    QFile file(path);
    mz_zip_archive zip;
    mz_zip_zero_struct(&zip);
    zip.m_pRead = zip_read;
    zip.m_pIO_opaque = &file;
    if (!file.open(QIODevice::ReadOnly) || !mz_zip_reader_init(&zip, static_cast<mz_uint64>(file.size()), 0)) {
        if (error) *error = QStringLiteral("not a zip archive");
        return false;
    }
    bool ok = true;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; ok && i < count; i++) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory)
            continue;
        const QString inner = QString::fromUtf8(stat.m_filename);
        if (!each(i, inner))
            continue;
        size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
        if (!data) {
            ok = false;
            if (error) *error = QStringLiteral("can't unpack %1").arg(inner);
            break;
        }
        if (!got(inner, static_cast<const char*>(data), static_cast<qint64>(size))) {
            ok = false;
            if (error) *error = QStringLiteral("can't write %1").arg(inner);
        }
        mz_free(data);
    }
    mz_zip_reader_end(&zip);
    return ok;
}
} // namespace


namespace deckos {
namespace archive {

QString normalized_entry(const QString& path)
{
    QString p = path.trimmed().toLower();
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (p.startsWith(QLatin1String("./")))
        p.remove(0, 2);
    while (p.startsWith(QLatin1Char('/')))
        p.remove(0, 1);
    return p;
}

QStringList list(const QString& archive_path, QString* error)
{
    QStringList out;
    const auto each = [&out](unsigned, const QString& inner) { out << inner; return false; };
    const auto got = [](const QString&, const char*, qint64) { return true; };
    const bool ok = is_7z(archive_path) ? walk_7z(archive_path, each, got, error)
                                        : walk_zip(archive_path, each, got, error);
    return ok ? out : QStringList();
}

int untar(const QString& tar_path, const QString& dest_dir, QString* error)
{
    QFile file(tar_path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("can't open %1").arg(tar_path);
        return 0;
    }
    const QString dest = QDir::cleanPath(dest_dir);
    int written = 0;
    QString long_name; // from a GNU 'L' or pax 'x' entry: the next entry's name
    while (true) {
        const QByteArray header = file.read(512);
        if (header.size() < 512 || header.count('\0') == 512)
            break; // end of the archive (two zero blocks) or cut short
        const auto field = [&header](int at, int len) {
            const QByteArray raw = header.mid(at, len);
            const int nul = raw.indexOf('\0');
            return nul >= 0 ? raw.left(nul) : raw;
        };
        bool ok = false;
        const qint64 size = QString::fromLatin1(field(124, 12)).trimmed().toLongLong(&ok, 8);
        if (!ok || size < 0) {
            if (error) *error = QStringLiteral("not a tar archive");
            break;
        }
        const char type = header.at(156);
        QString name = QString::fromUtf8(field(0, 100));
        if (header.mid(257, 5) == "ustar") {
            const QString prefix = QString::fromUtf8(field(345, 155));
            if (!prefix.isEmpty())
                name = prefix + QLatin1Char('/') + name;
        }
        const qint64 padded = (size + 511) / 512 * 512;
        if (type == 'L' || type == 'x') {
            const QByteArray data = file.read(padded).left(int(size));
            if (type == 'L') {
                long_name = QString::fromUtf8(data.left(data.indexOf('\0') >= 0 ? data.indexOf('\0') : data.size()));
            } else {
                // pax records: "<len> path=<name>\n"
                for (const QByteArray& record : data.split('\n')) {
                    const int at = record.indexOf(" path=");
                    if (at >= 0)
                        long_name = QString::fromUtf8(record.mid(at + 6));
                }
            }
            continue;
        }
        if (!long_name.isEmpty()) {
            name = long_name;
            long_name.clear();
        }
        const QString target = QDir::cleanPath(dest + QLatin1Char('/') + name);
        const bool inside = target.startsWith(dest + QLatin1Char('/')) && !name.startsWith(QLatin1Char('/'))
                            && !name.contains(QLatin1String(".."));
        if (type == '5') {
            if (inside)
                QDir().mkpath(target);
        } else if ((type == '0' || type == '\0') && inside) {
            const QByteArray data = file.read(padded).left(int(size));
            if (data.size() != size) {
                if (error) *error = QStringLiteral("the tar is cut short");
                break;
            }
            if (write_file(target, data.constData(), size))
                written++;
            continue;
        }
        // anything else (links, devices) or outside: skipped
        if (padded > 0 && !file.seek(file.pos() + padded))
            break;
    }
    return written;
}

int extract(const QString& archive_path, const QHash<QString, QString>& wanted, QString* error)
{
    QHash<QString, QString> todo; // normalized inner path -> destination
    for (auto it = wanted.cbegin(); it != wanted.cend(); ++it)
        todo.insert(normalized_entry(it.key()), it.value());

    int written = 0;
    const auto each = [&todo](unsigned, const QString& inner) { return todo.contains(normalized_entry(inner)); };
    const auto got = [&todo, &written](const QString& inner, const char* data, qint64 size) {
        const QString key = normalized_entry(inner);
        if (!write_file(todo.value(key), data, size))
            return false;
        todo.remove(key);
        written++;
        return true;
    };
    QString why;
    const bool ok = is_7z(archive_path) ? walk_7z(archive_path, each, got, &why)
                                        : walk_zip(archive_path, each, got, &why);
    if (ok && !todo.isEmpty())
        why = QStringLiteral("not in the archive: %1").arg(todo.keys().join(QStringLiteral(", ")));
    if (!why.isEmpty()) {
        Log::warning(LOGTAG, LOGMSG("%1: %2").arg(QFileInfo(archive_path).fileName(), why));
        if (error) *error = why;
    }
    return written;
}

} // namespace archive
} // namespace deckos
