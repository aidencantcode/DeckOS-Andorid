// DeckOS
// The game page's Community tab (`deckos.community`): what other players share about a game. Taken from the
// game's public Steam community hub (screenshots, videos, guides; the pages anyone sees without an account),
// Steam's public store and news APIs (official screenshots, trailers, news), SteamGridDB artwork (the
// owner's key) and, with a YouTube Data API key in keys.txt, YouTube videos. The game is matched by its name,
// so an emulated game that also exists on Steam gets its hub too. Answers are kept for a day.

#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;


namespace deckos {

class Goldberg;
class Scraper;

namespace community {

/// the cards of a hub page: { type ("screenshot", "video", "guide", "art"), id, link, title, text, author,
/// rating, comments, image (about 1024 px), thumb, full, videoId }
QVariantList parse_hub(const QString& html);

/// a title to compare with: lower case, letters and digits only, without (USA), [!], (TM) and "the"
QString match_key(const QString& title);

/// the search result that is this game: the same name, else the same name plus an edition ("Remastered",
/// "Definitive Edition"...), else -1
int best_match(const QString& title, const QStringList& names);

} // namespace community


class Community : public QObject {
    Q_OBJECT
    /// the game asked for last: { game, state ("loading", "ready", "none"), appid, name, link,
    /// shots, official, videos, trailers, guides, news, art (lists), youtubeKey (bool) }
    Q_PROPERTY(QVariantMap page READ page NOTIFY pageChanged)

public:
    Community(Goldberg* goldberg, Scraper* scraper, QObject* parent = nullptr);

    const QVariantMap& page() const { return m_page; }

    /// fills `page` for this game; again: asks for other screenshots than last time
    Q_INVOKABLE void load(QObject* game, bool again = false);
    /// the game's trailer on Steam (an HLS address Android plays), answered by trailerFound
    Q_INVOKABLE void findTrailer(QObject* game);

signals:
    void pageChanged();
    /// url is "" when there is none
    void trailerFound(QObject* game, const QString& url, const QString& title);

private:
    Goldberg* const m_goldberg;
    Scraper* const m_scraper;
    QNetworkAccessManager* const m_net;
    QVariantMap m_page;
    QPointer<QObject> m_game;
    int m_round = 0;                    // answers for an older game are dropped
    int m_waiting = 0;
    QHash<QString, QVariantMap> m_ids;  // match key -> { appid, name, time }
    bool m_ids_loaded = false;

    void get(const QString& url, const QByteArray& bearer, std::function<void(const QByteArray&)> then);
    /// the game's Steam app id and name (0: not on Steam)
    void resolve(QObject* game, std::function<void(quint32, QString)> then);
    void resolveByTitle(QObject* game, std::function<void(quint32, QString)> then);
    void details(quint32 appid, std::function<void(QVariantMap)> then);
    void add(const QString& list, const QVariantList& items);
    void part(int round, const QString& url, std::function<void(const QByteArray&)> then, const QByteArray& bearer = QByteArray());
    void finishPart(int round);
    void loadArt(int round, const QString& title);
    void loadYouTube(int round, const QString& title);
};

} // namespace deckos
