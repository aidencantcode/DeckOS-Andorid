// DeckOS
// PlayStation trophies the emulators keep on the device, read for the game page's Achievements tab
// (Settings › Systems › a system › Achievements: PS3 / PS Vita / PS4 trophies). Read only.
//
//  - PS3, RPCS3's layout (ARMSX3, PS3Native): <dev_hdd0>/home/<user>/trophy/<NPCOMMID>/ holds
//    TROPCONF.SFM (XML definitions), TROPUSR.DAT (big-endian unlock tables) and TROP000.PNG... icons.
//    Times are CellRtcTicks (microseconds from year 1).
//  - PS Vita, Vita3K's layout (Vita3K, Vita3K-Plus): ux0/user/<user>/trophy/conf/<NPCOMMID>/
//    (TROPCONF.SFM, TROP.SFM / TROP_01.SFM names, icons) and ux0/user/<user>/trophy/data/<NPCOMMID>/
//    TROPUSR.DAT - Vita3K's own little-endian file: unlock bits and Unix-second times.
//  - PS4, shadPS4's layout (Bachata-S4 and its forks): <home>/<user>/trophy/<NPCOMMID>.xml, the
//    definitions with unlockstate / timestamp attributes (older builds: TROP.XML in the game's folder).
// Checked 2026-11-30 against RPCS3's TROPUSR.h (as ARMSX3's TrophyRepository.kt reads it), Vita3K's
// np/trophy/context.cpp and shadPS4's np_trophy.cpp.
//
// Emulators that keep their data in Android/data/<package> (hidden from other apps since Android 11)
// are read through a copy that PServer / root makes into DeckOS's cache.

#pragma once

#include <QHash>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>


namespace deckos {
namespace trophies {

struct Trophy {
    int id = -1;
    QString name;
    QString detail;
    QChar grade;         // 'P'latinum, 'G'old, 'S'ilver, 'B'ronze
    bool hidden = false;
    bool unlocked = false;
    qint64 time = 0;     // ms since the epoch, 0 = not known
    QString icon;        // image file
};

struct Set {
    QString kind;        // "ps3", "vita", "ps4"
    QString commId;      // NPWR12345_00
    QString title;
    QString icon;
    QString folder;      // where it was read from
    QVector<Trophy> trophies;

    int unlockedCount() const;
};

/// a <trophyconf> document (.SFM files carry a signature comment before it): the set's name and its
/// trophies; unlockstate / timestamp attributes too (shadPS4 writes them into its copy)
bool parse_conf(const QByteArray& xml, Set& out);
/// names and details from a TROP.SFM / TROP_xx.SFM onto trophies already read (same ids)
void apply_names(const QByteArray& xml, Set& out);
/// RPCS3 TROPUSR.DAT: id -> (unlocked, ms since the epoch)
QHash<int, QPair<bool, qint64>> parse_tropusr_rpcs3(const QByteArray& data);
/// Vita3K TROPUSR.DAT: id -> (unlocked, ms since the epoch)
QHash<int, QPair<bool, qint64>> parse_tropusr_vita3k(const QByteArray& data);

/// every trophy set found under an emulator's data folder (searched a few levels deep)
QVector<Set> find_sets(const QString& kind, const QString& root);
/// the set of a game: its NPCOMMID if known (from the game's own files), else the closest title
int match_set(const QVector<Set>& sets, const QString& comm_id, const QString& title);
/// a PlayStation title id in a game's file or folder (BLUS30443, PCSE00000, CUSA12345), or ""
QString title_id_for(const QString& game_path);
/// the NPCOMMIDs a game's own files name (PS3_GAME/TROPDIR/<id>, sce_sys/trophy/<id>)
QStringList comm_ids_in(const QString& game_path);

} // namespace trophies


class Trophies : public QObject {
    Q_OBJECT

public:
    explicit Trophies(QObject* parent = nullptr);

    /// The game's trophies for the Achievements tab: loaded() follows with { found, kind, title, total, earned, folder,
    /// note, list: [{ id, title, description, badgeUrl, badgeLocked, earned, dateEarned, grade,
    /// hidden, points }] }. kind: "ps3", "vita", "ps4"; folder: the emulator's data folder from
    /// Settings › Systems ("" = the usual places).
    /// The folders are read in the background (opening a game's page waited for them)
    Q_INVOKABLE void loadForGame(QObject* game, const QString& kind, const QString& folder);
    /// where the emulators of that kind usually keep their data (checked in this order)
    Q_INVOKABLE QStringList defaultFolders(const QString& kind) const;

signals:
    /// a copy of a hidden folder (Android/data) finished: ask loadForGame again
    void refreshed();
    /// loadForGame() is done (the answer to an older call isn't sent)
    void loaded(QObject* game, const QVariantMap& data);

private:
    int m_round = 0; // loadForGame: only the last call answers
    QSet<QString> m_copying;
    QHash<QString, qint64> m_last_copy;
    void copyHidden(const QString& folder);
};

} // namespace deckos
