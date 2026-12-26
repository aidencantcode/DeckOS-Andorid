// DeckOS
// Offline Steam achievements through the GoldBerg Steam emulator, for Windows games run by Winlator,
// GameHub and the like (the Steam system). The owner's request (2026-11-30): local achievements only,
// nothing goes to Steam; DeckOS installs GoldBerg into a game's folder and shows what it records.
//
//  - Builds: the maintained fork (gbe_fork, github.com/Detanup01/gbe_fork, recommended) or the
//    original (gitlab.com/Mr_Goldberg/goldberg_emulator, "legacy"). Downloaded once into
//    <config>/deckos/goldberg/<variant>/ (the fork's .7z through Archive.h), only the "regular"
//    steam_api.dll / steam_api64.dll.
//  - Install: every steam_api(64).dll in the game's folder is swapped for GoldBerg's (the original
//    kept as <name>.deckos-original), and next to it go steam_settings/steam_appid.txt, the
//    achievement list (steam_settings/achievements.json + achievement_images/) and a save folder
//    inside the game's folder (steam_saves/, via configs.user.ini or local_save.txt) - so DeckOS can
//    read the unlocks: steam_saves/<appid>/achievements.json. What DeckOS wrote is listed in
//    deckos_goldberg.json in the game's folder; Remove puts everything back (saves are kept).
//    A game that already carries GoldBerg (most repacks) can keep its own build ("existing").
//  - The achievement list: the game's own steam_settings/achievements.json when it has one, else
//    Steam's (ISteamUserStats/GetSchemaForGame, with the owner's Steam Web API key).
//  - Unlocks: polled from the save files; on PC (and while DeckOS is in front) a toast, in-game on
//    Android the session service's own popup (InGame hands it the files at launch).
// Formats checked 2026-11-30 against gbe_fork's settings_parser.cpp / steam_user_stats_achievements.cpp
// and the original's settings_parser.cpp / steam_user_stats.h / Readme.

#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QVector>

#include <functional>
#include <memory>

class QNetworkAccessManager;
namespace model { class Game; }


namespace deckos {
namespace goldberg {

/// a steam_api(64).dll in a game's folder
struct Dll {
    QString path;     // absolute
    bool x64 = false;
    QString kind;     // "steam" (Valve's), "fork", "legacy" (GoldBerg), "other" (another emulator)
};

struct Achievement {
    QString name;       // the API name the game unlocks
    QString title;
    QString description;
    QString icon;       // image file or URL
    QString iconGray;
    bool hidden = false;
    bool earned = false;
    qint64 earnedTime = 0; // Unix seconds
};

/// What install() needs; build_dir holds the variant's steam_api.dll and steam_api64.dll ("existing":
/// none, the game's own GoldBerg stays)
struct Options {
    QString variant;                // "fork", "legacy", "existing"
    QString buildDir;
    QString version;
    quint32 appid = 0;
    QByteArray achievementsJson;    // the list in GoldBerg's format, when the game has none
    QHash<QString, QByteArray> images; // achievement_images/<name> -> data
};

/// every steam_api(64).dll under `root` (6 levels down), with what it is
QVector<Dll> find_dlls(const QString& root);
/// whether the game already has GoldBerg - put there by hand, by a repack or by DeckOS: one of its dlls is a
/// GoldBerg build, or (without DeckOS's record) it has GoldBerg's settings folder or its launcher's ini.
/// "Install GoldBerg in every game" leaves such a folder alone. `dlls` is find_dlls(root)
bool has_goldberg(const QString& root, const QVector<Dll>& dlls);
/// "steam", "fork", "legacy" or "other" from the file's contents
QString dll_kind(const QString& path);
/// the app id from a steam_appid.txt in the folder (next to a dll, in steam_settings, or the root)
quint32 find_appid(const QString& root);
/// the achievement list a game's folder already has (steam_settings/achievements.json), or ""
QString find_definitions(const QString& root);
/// Installs GoldBerg into `root`. False and `error` when nothing could be done (what was done is
/// undone).
bool install(const QString& root, const Options& options, QString* error);
/// Puts back what install() changed in `root` (the saves stay). False if DeckOS didn't install it.
bool remove(const QString& root, QString* error);
/// the manifest DeckOS wrote into `root` (empty: not installed by DeckOS)
QVariantMap manifest(const QString& root);
/// the files GoldBerg writes the unlocks into for this folder (they may not exist yet)
QStringList unlock_files(const QString& root, quint32 appid);
/// the game's achievements: its list with what the save files say
QVector<Achievement> achievements(const QString& root, quint32 appid);
/// Steam's GetSchemaForGame answer -> GoldBerg's achievements.json, and the image URLs it needs
/// (file name -> URL)
QByteArray definitions_from_schema(const QByteArray& schema_json, QHash<QString, QString>* images);
/// DECKOS: the same from Steam's public achievements page (steamcommunity.com/stats/<appid>/achievements/),
/// which embeds the full list (api_name, name, description, hidden, icons) - no Web API key needed.
/// "" when the page has none (no public stats, e.g. Spacewar)
QByteArray definitions_from_community_page(const QByteArray& html, quint32 appid, QHash<QString, QString>* images);

} // namespace goldberg


class Goldberg : public QObject {
    Q_OBJECT
    /// { fork: { ready, version }, legacy: { ready, version } }
    Q_PROPERTY(QVariantMap builds READ builds NOTIFY buildsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /// what's being done ("Downloading the GoldBerg fork… 40 %"), or the last result
    Q_PROPERTY(QString status READ status NOTIFY busyChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY busyChanged)
    Q_PROPERTY(bool steamKeySet READ steamKeySet NOTIFY settingsChanged)
    /// a toast when an achievement unlocks (and the in-game popup on Android)
    Q_PROPERTY(bool notify READ notify WRITE setNotify NOTIFY settingsChanged)
    /// "fork" or "legacy": what Install and Install on every game use
    Q_PROPERTY(QString defaultVariant READ defaultVariant WRITE setDefaultVariant NOTIFY settingsChanged)
    /// where the Steam / Windows games are (Settings › GoldBerg)
    Q_PROPERTY(QString gamesFolder READ gamesFolder WRITE setGamesFolder NOTIFY settingsChanged)
    /// the game folders with GoldBerg from DeckOS: [{ folder, name, appid, variant, earned, total }]
    Q_PROPERTY(QVariantList installs READ installs NOTIFY installsChanged)

public:
    explicit Goldberg(QObject* parent = nullptr);
    ~Goldberg() override;

    /// A Steam / Windows game (the Steam system, or a .steam / .desktop / .exe file)
    Q_INVOKABLE bool isSteamGame(QObject* game) const;
    /// Properties › GoldBerg: { folder, folderFound, appid, appidSource, dlls: [{ path, kind }],
    /// gameKind ("steam", "fork", "legacy", "other", ""), installed, variant, version, definitions,
    /// definitionsInGame, earned, total, keySet, note }
    Q_INVOKABLE QVariantMap gameInfo(QObject* game);
    Q_INVOKABLE void setGameFolder(QObject* game, const QString& folder);
    Q_INVOKABLE void setGameAppId(QObject* game, const QString& appid);
    /// variant: "fork", "legacy", "existing" (the game's own GoldBerg), "" = defaultVariant
    Q_INVOKABLE void install(QObject* game, const QString& variant = QString());
    Q_INVOKABLE void remove(QObject* game);
    /// Fetches the achievement list from Steam again (Steam Web API key) and writes it into the game
    Q_INVOKABLE void refreshDefinitions(QObject* game);
    /// Installs into every game folder in `folder` that has a steam_api dll and an app id, except those
    /// that already have GoldBerg (goldberg::has_goldberg): nothing in them is touched
    Q_INVOKABLE void installAll(const QString& folder, const QString& variant = QString());
    /// Downloads (or updates) a build now
    Q_INVOKABLE void downloadBuild(const QString& variant);
    /// The Steam Web API key (steamcommunity.com/dev/apikey), for achievement lists
    Q_INVOKABLE void setSteamKey(const QString& key);
    /// STEAM_WEB_API_KEY (or STEAM_API_KEY) from the DeckOS folder's keys.txt: { found, path, error }
    Q_INVOKABLE QVariantMap importSteamKey();
    /// For the Achievements tab: achievementsLoaded follows with { found, linked, title, total, earned, note,
    /// list: [{ id, title, description, badgeUrl, badgeLocked, earned, dateEarned, hidden, points }] }.
    /// The game's folder is read in the background (opening a game's page waited for it)
    Q_INVOKABLE void loadAchievements(QObject* game);
    /// Steam store search for the game's app id: [{ id, name }] (async: appIdsFound)
    Q_INVOKABLE void findAppId(QObject* game);

    QVariantMap builds() const;
    bool busy() const { return m_busy; }
    const QString& status() const { return m_status; }
    qreal progress() const { return m_progress; }
    bool steamKeySet() const { return !m_steam_key.isEmpty(); }
    bool notify() const { return m_notify; }
    void setNotify(bool);
    const QString& defaultVariant() const { return m_default_variant; }
    void setDefaultVariant(const QString&);
    const QString& gamesFolder() const { return m_games_folder; }
    void setGamesFolder(const QString&);
    QVariantList installs() const;

    /// the game's Steam app id (0: none found), looked for in its folder in the background
    void appIdOf(QObject* game, std::function<void(quint32)> then);
    /// for InGame: the running game's unlock files and list, for the in-game popup ({} = none)
    QVariantMap sessionInfo(QObject* game);
    /// DECKOS: the Steam / Windows game's own folder (where its .exe is), linked or found by name; "" if none
    QString gameFolder(QObject* game);
    /// the folders linked to every other game (Delete keeps a folder another game is in)
    QStringList otherGameFolders(QObject* game) const;
    /// the game's folder key (GameOverrides::keyFor)
    static QString keyOf(const model::Game&);

signals:
    void buildsChanged();
    void busyChanged();
    void settingsChanged();
    void installsChanged();
    /// the percentages of players arrived for a list achievements() already gave out
    void ratesReady();
    /// loadAchievements() is done (the answer to an older call isn't sent)
    void achievementsLoaded(QObject* game, const QVariantMap& data);
    /// a game's GoldBerg state changed (installed, removed, folder set...)
    void gameChanged(QObject* game);
    /// an install / removal finished: ok, a sentence for the user
    void finished(QObject* game, bool ok, const QString& message);
    /// an achievement was earned: { game, title, description, icon }
    void unlocked(const QVariantMap& info);
    void appIdsFound(QObject* game, const QVariantList& results);

private:
    struct GameEntry {
        QString folder;
        quint32 appid = 0;
        QString title;
    };
    struct Watch {
        QStringList files;
        QHash<QString, qint64> stamps;   // file -> last modified (ms)
        QSet<QString> earned;            // API names seen earned
        bool primed = false;
    };

    QNetworkAccessManager* m_net;
    QHash<QString, GameEntry> m_games;   // game key -> entry
    QHash<QString, Watch> m_watch;       // game key -> unlock files
    QTimer m_poll;
    QString m_steam_key;
    bool m_notify = true;
    QString m_default_variant;
    QString m_games_folder;
    QVector<QPair<QString, QString>> m_subs; // autoLink: the folders in it (normalized name, path)...
    QString m_subs_of;                       // ...of this folder...
    QElapsedTimer m_subs_age;                // ...read then
    bool m_busy = false;
    QString m_status;
    qreal m_progress = -1;
    QVariantMap m_builds;
    QList<std::function<void()>> m_queue; // work waiting for the current job

    void load();
    void save() const;
    void loadBuilds();
    /// a game without a folder yet gets one by itself: a folder "Install in every game" did with its
    /// name, else a folder in the Steam games folder with its name or the one its Winlator shortcut
    /// (.desktop) starts. True if the game has a folder now.
    bool autoLink(model::Game& game);
    QVariantMap achievementsAnswer(const QString& title, const QString& folder, quint32 appid, bool installed,
                                   const QVector<goldberg::Achievement>& list);
    int m_achievements_round = 0; // loadAchievements: only the last call answers
    void setBusy(bool busy, const QString& status, qreal progress = -1);
    QString folderFor(const model::Game&, quint32* appid, QString* appid_source) const;
    static QString buildDir(const QString& variant);
    /// runs `then(ok)` once that variant's build is there (downloads it first if needed)
    void ensureBuild(const QString& variant, std::function<void(bool)> then);
    void fetchSchema(quint32 appid, std::function<void(QByteArray, QHash<QString, QByteArray>)> then);
    /// downloads the list's icons (a few at a time), then `then(list, images)`
    void fetchIcons(const QByteArray& list, const QHash<QString, QString>& image_urls,
                    std::function<void(QByteArray, QHash<QString, QByteArray>)> then);
    void runInstall(const QString& key, QPointer<QObject> game, const QString& folder, quint32 appid,
                    const QString& variant, bool definitions_only, std::function<void(bool)> done);
    void enqueue(std::function<void()> job);
    void jobDone();
    void rewatch();
    /// DECKOS 0.2.4: "77.0% of players have this achievement": Steam's public numbers (no key), kept for a
    /// week in <config>/deckos/steam-rates. API name (lower case) -> percent; {} until they are there
    QHash<QString, float> rates(quint32 appid);
    QHash<quint32, QHash<QString, float>> m_rates;
    QSet<quint32> m_rates_asked;
    void poll();
};

} // namespace deckos
