// DeckOS
// See Community.h

#include "Community.h"

#include "Goldberg.h"
#include "Log.h"
#include "Paths.h"
#include "Scraper.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextDocumentFragment>
#include <QUrl>
#include <QUrlQuery>


namespace {
constexpr qint64 DAY = 24 * 3600;

QString LOGTAG() { return QStringLiteral("Community"); }

QString dir() { return paths::writableConfigDir() + QStringLiteral("/deckos/community"); }

QByteArray read_file(const QString& path)
{
    QFile f(path);
    return f.size() < 8 * 1024 * 1024 && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void write_file(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size())
        f.commit();
}

QString plain(const QString& html)
{
    if (html.isEmpty())
        return QString();
    QString text = QTextDocumentFragment::fromHtml(html).toPlainText();
    text.replace(QChar(0x00a0), QLatin1Char(' ')).replace(QChar(0xfffc), QString());
    return text.simplified();
}

/// the text of the first <div class="...`cls`..."> after `from`
QString div_text(const QString& card, const QString& cls)
{
    const QRegularExpression rx(QStringLiteral("<div class=\"[^\"]*\\b%1\\b[^\"]*\"[^>]*>(.*?)</div>").arg(cls),
                                QRegularExpression::DotMatchesEverythingOption);
    return plain(rx.match(card).captured(1));
}

QString capture(const QString& text, const char* pattern)
{
    return QRegularExpression(QLatin1String(pattern), QRegularExpression::DotMatchesEverythingOption).match(text).captured(1);
}

QString unescaped(QString url) { return url.replace(QLatin1String("&amp;"), QLatin1String("&")); }

QString hub_url(quint32 appid, int section, int page, const char* filter = "trend")
{
    const QString p = QString::number(page);
    return QStringLiteral("https://steamcommunity.com/app/%1/homecontent/?p=%2&screenshotspage=%2&videospage=%2&artpage=%2"
                          "&allguidepage=%2&webguidepage=%2&integratedguidepage=%2&numperpage=10&browsefilter=%3&appid=%1&appHubSubSection=%4&l=english")
        .arg(QString::number(appid), p, QLatin1String(filter), QString::number(section));
}
} // namespace


namespace deckos {
namespace community {

QVariantList parse_hub(const QString& html)
{
    QVariantList out;
    const QStringList cards = html.split(QStringLiteral("class=\"apphub_Card "));
    for (int i = 1; i < cards.size(); i++) {
        const QString& card = cards[i];
        const QString kind = div_text(card, QStringLiteral("apphub_CardContentType")).toLower();
        QVariantMap m;
        const QString id = capture(card, "data-publishedfileid=\"(\\d+)\"");
        m.insert(QStringLiteral("id"), id.isEmpty() ? capture(card, "id=\"apphub_Card_(\\d+)\"") : id);
        m.insert(QStringLiteral("link"), unescaped(capture(card, "data-modal-content-url=\"(https://[^\"]+)\"")));
        m.insert(QStringLiteral("author"), div_text(card, QStringLiteral("apphub_CardContentAuthorName")));
        m.insert(QStringLiteral("rating"), div_text(card, QStringLiteral("apphub_CardRating")));
        m.insert(QStringLiteral("comments"), div_text(card, QStringLiteral("apphub_CardCommentCount")));

        if (kind == QLatin1String("guide")) {
            m.insert(QStringLiteral("type"), QStringLiteral("guide"));
            m.insert(QStringLiteral("title"), div_text(card, QStringLiteral("apphub_CardContentGuideTitle")));
            m.insert(QStringLiteral("text"), div_text(card, QStringLiteral("apphub_CardContentGuideDesc")));
            const QString image = unescaped(capture(card, "apphub_CardContentGuideImage\" src=\"(https://[^\"]+)\""));
            m.insert(QStringLiteral("image"), image);
            m.insert(QStringLiteral("thumb"), image);
            if (!m.value(QStringLiteral("title")).toString().isEmpty())
                out << m;
            continue;
        }
        const QString image = unescaped(capture(card, "apphub_CardContentPreviewImage\" src=\"(https://[^\"]+)\""));
        if (image.isEmpty())
            continue;
        m.insert(QStringLiteral("title"), div_text(card, QStringLiteral("apphub_CardContentTitle")));
        const QString video = capture(card, "img\\.youtube\\.com/vi/([A-Za-z0-9_-]{6,20})/");
        if (!video.isEmpty()) {
            m.insert(QStringLiteral("type"), QStringLiteral("video"));
            m.insert(QStringLiteral("videoId"), video);
            m.insert(QStringLiteral("image"), QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(video));
            m.insert(QStringLiteral("thumb"), m.value(QStringLiteral("image")));
            m.insert(QStringLiteral("link"), QStringLiteral("https://www.youtube.com/watch?v=") + video);
            out << m;
            continue;
        }
        m.insert(QStringLiteral("type"), kind.contains(QLatin1String("art")) ? QStringLiteral("art") : QStringLiteral("screenshot"));
        const QString base = image.section(QLatin1Char('?'), 0, 0);
        const bool ugc = base.contains(QLatin1String("steamusercontent.com"));
        m.insert(QStringLiteral("image"), image);
        m.insert(QStringLiteral("thumb"), ugc ? base + QStringLiteral("?imw=640&ima=fit&impolicy=Letterbox&letterbox=false") : image);
        m.insert(QStringLiteral("full"), ugc ? base + QStringLiteral("?imw=1920&ima=fit&impolicy=Letterbox&letterbox=false") : image);
        out << m;
    }
    return out;
}

QString match_key(const QString& title)
{
    QString t = title;
    t.remove(QRegularExpression(QStringLiteral("[\\(\\[][^\\)\\]]*[\\)\\]]")));
    t.replace(QLatin1Char('&'), QLatin1String(" and "));
    // "Legend of Zelda, The" and "The Legend of Zelda" are one game
    t.remove(QRegularExpression(QStringLiteral("^\\s*the\\s+|,\\s*the\\b"), QRegularExpression::CaseInsensitiveOption));
    QString out;
    for (const QChar ch : t.toLower().normalized(QString::NormalizationForm_KD))
        if (ch.isLetterOrNumber())
            out += ch;
    return out;
}

int best_match(const QString& title, const QStringList& names)
{
    const QString want = match_key(title);
    if (want.isEmpty())
        return -1;
    for (int i = 0; i < names.size(); i++)
        if (match_key(names[i]) == want)
            return i;
    static const QRegularExpression edition(QStringLiteral(
        "^(the)?(remastered|remaster|remake|definitiveedition|gameoftheyearedition|gotyedition|goty|specialedition|enhancededition|"
        "completeedition|ultimateedition|deluxeedition|directorscut|hd|hdremaster|hdcollection|classic|anniversaryedition|"
        "finalcut|royaledition|legendaryedition|windowsedition|steamedition|\\d{4})+$"));
    for (int i = 0; i < names.size(); i++) {
        const QString key = match_key(names[i]);
        if (want.size() >= 4 && key.startsWith(want) && edition.match(key.mid(want.size())).hasMatch())
            return i;
    }
    return -1;
}

} // namespace community


Community::Community(Goldberg* goldberg, Scraper* scraper, QObject* parent)
    : QObject(parent)
    , m_goldberg(goldberg)
    , m_scraper(scraper)
    , m_net(new QNetworkAccessManager(this))
{}

void Community::get(const QString& url, const QByteArray& bearer, std::function<void(const QByteArray&)> then)
{
    QNetworkRequest request { QUrl(url) };
    request.setRawHeader("User-Agent", "Mozilla/5.0 (Linux; Android 13) DeckOS");
    if (!bearer.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + bearer);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    QNetworkReply* reply = m_net->get(request);
    connect(reply, &QNetworkReply::finished, this, [reply, then]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) // (host only: an address can hold a key)
            Log::warning(LOGTAG(), LOGMSG("%1 answered %2").arg(reply->url().host(),
                QString::number(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())));
        then(reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray());
    });
}

void Community::resolve(QObject* game_obj, std::function<void(quint32, QString)> then)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game) {
        then(0, QString());
        return;
    }
    // a Steam game says which one it is
    if (m_goldberg->isSteamGame(game)) {
        const QPointer<model::Game> guard(game);
        m_goldberg->appIdOf(game, [this, guard, then](quint32 appid) {
            if (guard && appid) then(appid, guard->title());
            else resolveByTitle(guard.data(), then);
        });
        return;
    }
    resolveByTitle(game, then);
}

void Community::resolveByTitle(QObject* game_obj, std::function<void(quint32, QString)> then)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game) {
        then(0, QString());
        return;
    }
    const QString ids_path = dir() + QStringLiteral("/ids.json");
    if (!m_ids_loaded) {
        m_ids_loaded = true;
        const QVariantMap all = QJsonDocument::fromJson(read_file(ids_path)).object().toVariantMap();
        for (auto it = all.begin(); it != all.end(); ++it)
            m_ids.insert(it.key(), it.value().toMap());
    }
    const QString title = game->title();
    const QString key = community::match_key(title);
    const QVariantMap known = m_ids.value(key);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    // "not on Steam" is looked at again after a month
    if (known.value(QStringLiteral("appid")).toUInt() || now - known.value(QStringLiteral("time")).toLongLong() < 30 * DAY) {
        then(known.value(QStringLiteral("appid")).toUInt(), known.value(QStringLiteral("name")).toString());
        return;
    }
    QUrl url(QStringLiteral("https://store.steampowered.com/api/storesearch/"));
    QUrlQuery query;
    QString term = title;
    term.remove(QRegularExpression(QStringLiteral("[\\(\\[][^\\)\\]]*[\\)\\]]")));
    query.addQueryItem(QStringLiteral("term"), QString::fromLatin1(QUrl::toPercentEncoding(term.simplified())));
    query.addQueryItem(QStringLiteral("l"), QStringLiteral("english"));
    query.addQueryItem(QStringLiteral("cc"), QStringLiteral("US"));
    url.setQuery(query);
    get(QString::fromLatin1(url.toEncoded()), QByteArray(), [this, title, key, now, ids_path, then](const QByteArray& data) {
        if (data.isEmpty()) { // offline: not remembered
            then(0, QString());
            return;
        }
        QStringList names;
        QList<quint32> ids;
        for (const QJsonValue& v : QJsonDocument::fromJson(data).object().value(QStringLiteral("items")).toArray()) {
            names << v.toObject().value(QStringLiteral("name")).toString();
            ids << quint32(v.toObject().value(QStringLiteral("id")).toInt());
        }
        const int i = community::best_match(title, names);
        const quint32 appid = i >= 0 ? ids[i] : 0;
        const QString name = i >= 0 ? names[i] : QString();
        m_ids.insert(key, { { QStringLiteral("appid"), appid }, { QStringLiteral("name"), name }, { QStringLiteral("time"), now } });
        QJsonObject all;
        for (auto it = m_ids.cbegin(); it != m_ids.cend(); ++it)
            all.insert(it.key(), QJsonObject::fromVariantMap(it.value()));
        write_file(ids_path, QJsonDocument(all).toJson(QJsonDocument::Compact));
        then(appid, name);
    });
}

void Community::details(quint32 appid, std::function<void(QVariantMap)> then)
{
    const QString path = dir() + QStringLiteral("/%1-store.json").arg(appid);
    const auto read = [appid](const QByteArray& data) {
        const QJsonObject d = QJsonDocument::fromJson(data).object().value(QString::number(appid)).toObject()
            .value(QStringLiteral("data")).toObject();
        QVariantList shots, trailers;
        for (const QJsonValue& v : d.value(QStringLiteral("screenshots")).toArray()) {
            const QJsonObject s = v.toObject();
            const QString full = s.value(QStringLiteral("path_full")).toString();
            shots << QVariantMap { { QStringLiteral("type"), QStringLiteral("screenshot") }, { QStringLiteral("author"), QStringLiteral("Official") },
                                   { QStringLiteral("thumb"), s.value(QStringLiteral("path_thumbnail")).toString() },
                                   { QStringLiteral("image"), full }, { QStringLiteral("full"), full } };
        }
        for (const QJsonValue& v : d.value(QStringLiteral("movies")).toArray()) {
            const QJsonObject m = v.toObject();
            const QString url = m.value(QStringLiteral("hls_h264")).toString();
            if (url.isEmpty())
                continue;
            trailers << QVariantMap { { QStringLiteral("type"), QStringLiteral("trailer") }, { QStringLiteral("title"), m.value(QStringLiteral("name")).toString() },
                                      { QStringLiteral("author"), QStringLiteral("Steam") }, { QStringLiteral("url"), url },
                                      { QStringLiteral("image"), m.value(QStringLiteral("thumbnail")).toString() },
                                      { QStringLiteral("thumb"), m.value(QStringLiteral("thumbnail")).toString() } };
        }
        return QVariantMap { { QStringLiteral("shots"), shots }, { QStringLiteral("trailers"), trailers } };
    };
    const QFileInfo info(path);
    if (info.exists() && info.lastModified().secsTo(QDateTime::currentDateTime()) < 7 * DAY) {
        then(read(read_file(path)));
        return;
    }
    get(QStringLiteral("https://store.steampowered.com/api/appdetails?appids=%1&cc=US&l=english&filters=movies,screenshots").arg(appid),
        QByteArray(), [path, read, then](const QByteArray& data) {
            const QVariantMap out = read(data);
            if (!data.isEmpty())
                write_file(path, data);
            then(out);
        });
}

void Community::findTrailer(QObject* game)
{
    const QPointer<QObject> guard(game);
    resolve(game, [this, guard](quint32 appid, const QString&) {
        if (!guard)
            return;
        if (!appid) {
            emit trailerFound(guard, QString(), QString());
            return;
        }
        details(appid, [this, guard](const QVariantMap& d) {
            if (!guard)
                return;
            const QVariantMap first = d.value(QStringLiteral("trailers")).toList().value(0).toMap();
            emit trailerFound(guard, first.value(QStringLiteral("url")).toString(), first.value(QStringLiteral("title")).toString());
        });
    });
}

void Community::add(const QString& list, const QVariantList& items)
{
    if (items.isEmpty())
        return;
    QVariantList all = m_page.value(list).toList();
    for (const QVariant& item : items) {
        const QVariantMap m = item.toMap();
        const QString id = m.value(QStringLiteral("id")).toString(), image = m.value(QStringLiteral("image")).toString();
        bool there = false;
        for (const QVariant& o : qAsConst(all)) {
            const QVariantMap k = o.toMap();
            there |= (!id.isEmpty() && k.value(QStringLiteral("id")).toString() == id)
                  || (!image.isEmpty() && k.value(QStringLiteral("image")).toString() == image);
        }
        if (!there)
            all << item;
    }
    m_page.insert(list, all);
}

void Community::part(int round, const QString& url, std::function<void(const QByteArray&)> then, const QByteArray& bearer)
{
    m_waiting++;
    get(url, bearer, [this, round, then](const QByteArray& data) {
        if (round != m_round)
            return;
        if (!data.isEmpty())
            then(data);
        finishPart(round);
    });
}

void Community::finishPart(int round)
{
    if (round != m_round)
        return;
    m_waiting--;
    if (m_waiting <= 0) {
        bool any = false;
        for (const char* list : { "shots", "official", "videos", "trailers", "guides", "news", "art" })
            any |= !m_page.value(QLatin1String(list)).toList().isEmpty();
        m_page.insert(QStringLiteral("state"), any ? QStringLiteral("ready") : QStringLiteral("none"));
        const quint32 appid = m_page.value(QStringLiteral("appid")).toUInt();
        if (any && appid) {
            QVariantMap keep = m_page;
            keep.remove(QStringLiteral("game"));
            keep.insert(QStringLiteral("time"), QDateTime::currentSecsSinceEpoch());
            write_file(dir() + QStringLiteral("/%1.json").arg(appid), QJsonDocument(QJsonObject::fromVariantMap(keep)).toJson(QJsonDocument::Compact));
        }
    }
    emit pageChanged();
}

void Community::load(QObject* game_obj, bool again)
{
    auto* game = qobject_cast<model::Game*>(game_obj);
    if (!game)
        return;
    if (!again && m_game == game_obj && m_page.value(QStringLiteral("state")).toString() != QLatin1String("none"))
        return; // there already, or on its way
    m_game = game_obj;
    const int round = ++m_round;
    m_waiting = 0;
    const QString title = game->title();
    m_page = QVariantMap { { QStringLiteral("game"), QVariant::fromValue(game_obj) }, { QStringLiteral("state"), QStringLiteral("loading") },
                           { QStringLiteral("youtubeKey"), !m_scraper->youtubeKey().isEmpty() } };
    emit pageChanged();

    m_waiting = 1; // the lookup itself
    resolve(game_obj, [this, round, title, again](quint32 appid, const QString& name) {
        if (round != m_round)
            return;
        m_page.insert(QStringLiteral("appid"), appid);
        m_page.insert(QStringLiteral("name"), name);
        if (appid) {
            const QVariantMap kept = QJsonDocument::fromJson(read_file(dir() + QStringLiteral("/%1.json").arg(appid))).object().toVariantMap();
            if (!again && QDateTime::currentSecsSinceEpoch() - kept.value(QStringLiteral("time")).toLongLong() < DAY) {
                for (auto it = kept.begin(); it != kept.end(); ++it)
                    if (it.value().type() == QVariant::List)
                        m_page.insert(it.key(), it.value());
                m_page.insert(QStringLiteral("link"), kept.value(QStringLiteral("link")));
                finishPart(round);
                return;
            }
            m_page.insert(QStringLiteral("link"), QStringLiteral("https://steamcommunity.com/app/%1/").arg(appid));
            const auto hub = [this](const QByteArray& data) {
                for (const QVariant& v : community::parse_hub(QString::fromUtf8(data))) {
                    const QString type = v.toMap().value(QStringLiteral("type")).toString();
                    add(type == QLatin1String("video") ? QStringLiteral("videos") : type == QLatin1String("guide") ? QStringLiteral("guides")
                        : QStringLiteral("shots"), { v });
                }
            };
            // the popular ones, and another page every time, so there is something new to see
            part(round, hub_url(appid, 2, again ? 2 + int(QRandomGenerator::global()->bounded(9)) : 1), hub);
            part(round, hub_url(appid, 2, 2 + int(QRandomGenerator::global()->bounded(9)), "toprated"), hub);
            part(round, hub_url(appid, 3, 1), hub);
            part(round, hub_url(appid, 9, 1), hub);
            part(round, QStringLiteral("https://api.steampowered.com/ISteamNews/GetNewsForApp/v2/?appid=%1&count=8&maxlength=900").arg(appid),
                [this](const QByteArray& data) {
                    QVariantList news;
                    for (const QJsonValue& v : QJsonDocument::fromJson(data).object().value(QStringLiteral("appnews")).toObject()
                             .value(QStringLiteral("newsitems")).toArray()) {
                        const QJsonObject n = v.toObject();
                        QString text = n.value(QStringLiteral("contents")).toString();
                        QString image = capture(text, "(\\{STEAM_CLAN_IMAGE\\}/[^\\s\\[\\]\"]+)");
                        image.replace(QLatin1String("{STEAM_CLAN_IMAGE}"), QLatin1String("https://clan.akamai.steamstatic.com/images/"));
                        image.replace(QLatin1String("images//"), QLatin1String("images/"));
                        text.remove(QRegularExpression(QStringLiteral("\\{STEAM_CLAN_IMAGE\\}\\S*|\\[/?[a-zA-Z0-9*]+[^\\]]*\\]|https?://\\S+")));
                        news << QVariantMap { { QStringLiteral("type"), QStringLiteral("news") }, { QStringLiteral("id"), n.value(QStringLiteral("gid")).toString() },
                                              { QStringLiteral("title"), n.value(QStringLiteral("title")).toString() }, { QStringLiteral("text"), plain(text) },
                                              { QStringLiteral("author"), n.value(QStringLiteral("feedlabel")).toString() },
                                              { QStringLiteral("date"), n.value(QStringLiteral("date")).toDouble() * 1000 },
                                              { QStringLiteral("image"), image }, { QStringLiteral("thumb"), image },
                                              { QStringLiteral("link"), n.value(QStringLiteral("url")).toString() } };
                    }
                    add(QStringLiteral("news"), news);
                });
            m_waiting++;
            details(appid, [this, round](const QVariantMap& d) {
                if (round != m_round)
                    return;
                add(QStringLiteral("official"), d.value(QStringLiteral("shots")).toList());
                add(QStringLiteral("trailers"), d.value(QStringLiteral("trailers")).toList());
                finishPart(round);
            });
        }
        loadArt(round, name.isEmpty() ? title : name);
        loadYouTube(round, title);
        finishPart(round);
    });
}

void Community::loadArt(int round, const QString& title)
{
    const QByteArray key = m_scraper->steamGridDbKey().toUtf8();
    if (key.isEmpty())
        return;
    QString term = title;
    term.remove(QRegularExpression(QStringLiteral("[\\(\\[][^\\)\\]]*[\\)\\]]")));
    part(round, QStringLiteral("https://www.steamgriddb.com/api/v2/search/autocomplete/") + QString::fromLatin1(QUrl::toPercentEncoding(term.simplified())),
        [this, round, key, term](const QByteArray& data) {
            QStringList names;
            QList<int> ids;
            for (const QJsonValue& v : QJsonDocument::fromJson(data).object().value(QStringLiteral("data")).toArray()) {
                names << v.toObject().value(QStringLiteral("name")).toString();
                ids << v.toObject().value(QStringLiteral("id")).toInt();
            }
            const int i = community::best_match(term, names);
            if (i < 0)
                return;
            part(round, QStringLiteral("https://www.steamgriddb.com/api/v2/heroes/game/%1?types=static&nsfw=false&humor=false").arg(ids[i]),
                [this](const QByteArray& art) {
                    QVariantList out;
                    for (const QJsonValue& v : QJsonDocument::fromJson(art).object().value(QStringLiteral("data")).toArray()) {
                        const QJsonObject a = v.toObject();
                        out << QVariantMap { { QStringLiteral("type"), QStringLiteral("art") }, { QStringLiteral("id"), QString::number(a.value(QStringLiteral("id")).toInt()) },
                                             { QStringLiteral("author"), a.value(QStringLiteral("author")).toObject().value(QStringLiteral("name")).toString() },
                                             { QStringLiteral("title"), QString() }, { QStringLiteral("image"), a.value(QStringLiteral("url")).toString() },
                                             { QStringLiteral("full"), a.value(QStringLiteral("url")).toString() },
                                             { QStringLiteral("thumb"), a.value(QStringLiteral("thumb")).toString() } };
                        if (out.size() >= 16)
                            break;
                    }
                    add(QStringLiteral("art"), out);
                }, key);
        }, key);
}

void Community::loadYouTube(int round, const QString& title)
{
    const QString key = m_scraper->youtubeKey();
    if (key.isEmpty())
        return;
    const auto* game = qobject_cast<model::Game*>(m_game.data());
    const auto& collections = game ? game->collectionsModel()->entries() : std::vector<model::Collection*>();
    const QString system = collections.empty() ? QString() : collections.front()->name();
    // a search costs 100 of the 10,000 units a key has a day; the answers are kept for a day
    for (const QString& what : { system + QStringLiteral(" gameplay walkthrough"), QStringLiteral("fan port recompiled remake pc android") }) {
        QUrl url(QStringLiteral("https://www.googleapis.com/youtube/v3/search"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("part"), QStringLiteral("snippet"));
        query.addQueryItem(QStringLiteral("type"), QStringLiteral("video"));
        query.addQueryItem(QStringLiteral("maxResults"), QStringLiteral("10"));
        query.addQueryItem(QStringLiteral("safeSearch"), QStringLiteral("moderate"));
        query.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(title + QLatin1Char(' ') + what)));
        query.addQueryItem(QStringLiteral("key"), key);
        url.setQuery(query);
        part(round, QString::fromLatin1(url.toEncoded()), [this](const QByteArray& data) {
            QVariantList out;
            for (const QJsonValue& v : QJsonDocument::fromJson(data).object().value(QStringLiteral("items")).toArray()) {
                const QString id = v.toObject().value(QStringLiteral("id")).toObject().value(QStringLiteral("videoId")).toString();
                const QJsonObject s = v.toObject().value(QStringLiteral("snippet")).toObject();
                if (id.isEmpty())
                    continue;
                const QString image = QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(id);
                out << QVariantMap { { QStringLiteral("type"), QStringLiteral("video") }, { QStringLiteral("id"), id }, { QStringLiteral("videoId"), id },
                                     { QStringLiteral("title"), plain(s.value(QStringLiteral("title")).toString()) },
                                     { QStringLiteral("author"), plain(s.value(QStringLiteral("channelTitle")).toString()) },
                                     { QStringLiteral("image"), image }, { QStringLiteral("thumb"), image },
                                     { QStringLiteral("link"), QStringLiteral("https://www.youtube.com/watch?v=") + id } };
            }
            add(QStringLiteral("videos"), out);
        });
    }
}

} // namespace deckos
