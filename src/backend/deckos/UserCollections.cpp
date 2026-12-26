// DeckOS
// See UserCollections.h

#include "UserCollections.h"

#include "GameOverrides.h"
#include "Log.h"
#include "Paths.h"
#include "model/Api.h"
#include "model/gaming/Collection.h"
#include "model/gaming/CollectionListModel.h"
#include "model/gaming/Game.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QSaveFile>
#include <QUrl>
#include <QVariantMap>
#include <algorithm>


namespace {
const QString LOGTAG = QStringLiteral("DeckOS");

bool same_name(const QString& a, const QString& b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

bool has_collection(const model::Game& game, const model::Collection* coll)
{
    return game.collectionsModel() && game.collectionsModel()->contains(const_cast<model::Collection*>(coll));
}
} // namespace


namespace deckos {

UserCollections::UserCollections(model::ApiObject* api, QObject* parent)
    : UserCollections(api, defaultPath(), parent)
{}

UserCollections::UserCollections(model::ApiObject* api, QString path, QObject* parent)
    : QObject(parent)
    , m_api(api)
    , m_path(std::move(path))
{
    load();
}

QString UserCollections::defaultPath()
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/collections.json");
}

QString UserCollections::iconsDir()
{
    return paths::writableConfigDir() + QStringLiteral("/deckos/collection-icons");
}

QVariantMap UserCollections::icons() const
{
    const QMutexLocker lock(&m_lock);
    QVariantMap out;
    for (auto it = m_icons.cbegin(); it != m_icons.cend(); ++it) {
        if (!QFileInfo::exists(it.value().file))
            continue;
        out.insert(it.key(), QVariantMap {
            { QStringLiteral("source"), QUrl::fromLocalFile(it.value().file).toString() },
            { QStringLiteral("fit"), it.value().fit },
            { QStringLiteral("custom"), it.value().custom },
        });
    }
    return out;
}

QString UserCollections::setIcon(const QString& name, const QString& path_or_url, bool fit)
{
    const QString key = name.simplified().toLower();
    if (key.isEmpty())
        return tr("No collection");
    QString path = path_or_url;
    if (path.startsWith(QLatin1String("file:")))
        path = QUrl(path).toLocalFile();
    const QFileInfo info(path);
    static const QStringList PICTURES { QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                        QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp") };
    if (!info.isFile() || !PICTURES.contains(info.suffix().toLower()))
        return tr("Pick a PNG, JPG or WebP picture");

    // a copy of its own, so moving or deleting the original doesn't take the icon away; a new name every
    // time, so the interface doesn't show the old picture from its image cache
    const QString dir = iconsDir();
    QString file = ::QDir::cleanPath(info.absoluteFilePath());
    if (QFileInfo(file).absolutePath() != QDir::cleanPath(dir)) {
        QDir().mkpath(dir);
        const QString copy = dir + QStringLiteral("/icon-%1.%2")
            .arg(QString::number(QDateTime::currentMSecsSinceEpoch()), info.suffix().toLower());
        if (!QFile::copy(file, copy))
            return tr("Couldn't copy the picture");
        file = copy;
    }
    {
        const QMutexLocker lock(&m_lock);
        const auto old = m_icons.constFind(key);
        if (old != m_icons.cend() && old.value().file != file && QFileInfo(old.value().file).absolutePath() == QDir::cleanPath(dir))
            QFile::remove(old.value().file);
        m_icons.insert(key, Icon { file, fit, true });
        save();
    }
    Log::info(LOGTAG, LOGMSG("Collection `%1` has its own icon now").arg(name));
    emit iconsChanged();
    return {};
}

void UserCollections::setCustomIcon(const QString& name, bool custom)
{
    const QString key = name.simplified().toLower();
    {
        const QMutexLocker lock(&m_lock);
        auto it = m_icons.find(key);
        if (it == m_icons.end() || it.value().custom == custom)
            return;
        it.value().custom = custom;
        save();
    }
    emit iconsChanged();
}

void UserCollections::load()
{
    m_entries.clear();
    QFile file(m_path);
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        Log::warning(LOGTAG, LOGMSG("Could not read `%1`, your collections are not loaded").arg(m_path));
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& v : root.value(QStringLiteral("hidden")).toArray()) {
        if (!v.toString().isEmpty())
            m_hidden_names << v.toString();
    }
    for (const QJsonValue& v : root.value(QStringLiteral("hiddenGames")).toArray()) {
        const QJsonObject o = v.toObject();
        const QString key = GameOverrides::fixedKey(o.value(QStringLiteral("key")).toString());
        if (!key.isEmpty())
            m_hidden_games.push_back({ key, o.value(QStringLiteral("title")).toString(), o.value(QStringLiteral("collection")).toString() });
    }
    const QJsonObject renames = root.value(QStringLiteral("renames")).toObject();
    for (auto it = renames.begin(); it != renames.end(); ++it) {
        if (!it.key().isEmpty() && !it.value().toString().isEmpty())
            m_renames.insert(it.key(), it.value().toString());
    }
    const QJsonObject icons = root.value(QStringLiteral("icons")).toObject();
    for (auto it = icons.begin(); it != icons.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const QString file = o.value(QStringLiteral("file")).toString();
        if (!it.key().isEmpty() && !file.isEmpty())
            m_icons.insert(it.key().toLower(), Icon { file, o.value(QStringLiteral("fit")).toBool(),
                                                      o.value(QStringLiteral("custom")).toBool(true) });
    }
    const QJsonArray list = root.value(QStringLiteral("collections")).toArray();
    for (const QJsonValue& value : list) {
        const QJsonObject obj = value.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString().simplified();
        if (name.isEmpty())
            continue;
        Entry* existing = entry(name);
        if (!existing) {
            m_entries.push_back({ name, {} });
            existing = &m_entries.back();
        }
        for (const QJsonValue& key : obj.value(QStringLiteral("games")).toArray()) {
            const QString k = GameOverrides::fixedKey(key.toString());
            if (!k.isEmpty() && !existing->keys.contains(k))
                existing->keys.append(k);
        }
    }
}

bool UserCollections::save() const
{
    QJsonArray list;
    for (const Entry& e : m_entries) {
        list.append(QJsonObject {
            { QStringLiteral("name"), e.name },
            { QStringLiteral("games"), QJsonArray::fromStringList(e.keys) },
        });
    }
    QJsonObject renames;
    for (auto it = m_renames.cbegin(); it != m_renames.cend(); ++it)
        renames.insert(it.key(), it.value());
    QJsonObject icons;
    for (auto it = m_icons.cbegin(); it != m_icons.cend(); ++it) {
        icons.insert(it.key(), QJsonObject {
            { QStringLiteral("file"), it.value().file },
            { QStringLiteral("fit"), it.value().fit },
            { QStringLiteral("custom"), it.value().custom },
        });
    }
    QJsonArray hidden_games;
    for (const HiddenGame& h : m_hidden_games) {
        hidden_games.append(QJsonObject {
            { QStringLiteral("key"), h.key }, { QStringLiteral("title"), h.title }, { QStringLiteral("collection"), h.collection },
        });
    }
    const QJsonObject root {
        { QStringLiteral("version"), 1 },
        { QStringLiteral("hiddenGames"), hidden_games },
        { QStringLiteral("collections"), list },
        { QStringLiteral("hidden"), QJsonArray::fromStringList(m_hidden_names) },
        { QStringLiteral("renames"), renames },
        { QStringLiteral("icons"), icons },
    };

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        if (file.commit())
            return true;
    }
    Log::warning(LOGTAG, LOGMSG("Could not write `%1`, your collections are not saved").arg(m_path));
    return false;
}

UserCollections::Entry* UserCollections::entry(const QString& name)
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(),
        [&name](const Entry& e) { return same_name(e.name, name); });
    return it == m_entries.end() ? nullptr : &*it;
}

const UserCollections::Entry* UserCollections::entry(const QString& name) const
{
    return const_cast<UserCollections*>(this)->entry(name);
}

model::Collection* UserCollections::collection(const QString& name) const
{
    if (!m_api)
        return nullptr;
    for (model::Collection* const coll : m_api->collections()->entries()) {
        if (same_name(coll->name(), name))
            return coll;
    }
    return nullptr;
}

model::Collection* UserCollections::hiddenCollection(const QString& name) const
{
    const QMutexLocker lock(&m_lock);
    for (const QPointer<model::Collection>& coll : m_hidden) {
        if (coll && same_name(coll->name(), name))
            return coll;
    }
    return nullptr;
}

QString UserCollections::originalName(const QString& name) const
{
    for (auto it = m_renames.cbegin(); it != m_renames.cend(); ++it) {
        if (same_name(it.value(), name))
            return it.key();
    }
    return m_library_names.contains(name.toLower()) ? name : QString();
}

void UserCollections::apply(std::vector<model::Collection*>& collections, std::vector<model::Game*>& games)
{
    const QMutexLocker lock(&m_lock);

    // DECKOS: hidden games leave the library altogether (the scan made them; nothing else holds them yet)
    if (!m_hidden_games.empty()) {
        QSet<QString> hidden_keys;
        for (const HiddenGame& h : m_hidden_games)
            hidden_keys.insert(h.key);
        std::vector<model::Game*> gone;
        const auto new_end = std::remove_if(games.begin(), games.end(), [&](model::Game* game) {
            const bool hide = hidden_keys.contains(GameOverrides::keyFor(*game));
            if (hide)
                gone.push_back(game);
            return hide;
        });
        games.erase(new_end, games.end());
        if (!gone.empty()) {
            for (model::Collection* const coll : collections)
                coll->removeGames(gone);
            const auto empty_end = std::remove_if(collections.begin(), collections.end(), [](model::Collection* coll) {
                const bool empty = !coll->gameList() || coll->gameList()->count() == 0;
                if (empty)
                    delete coll;
                return empty;
            });
            collections.erase(empty_end, collections.end());
            for (model::Game* const game : gone)
                delete game;
            Log::info(LOGTAG, LOGMSG("%1 hidden games left out").arg(gone.size()));
        }
    }
    m_hidden.clear();
    m_library_names.clear();
    for (model::Collection* const coll : collections)
        m_library_names.insert(coll->name().toLower());

    // the library's collections the user renamed
    for (model::Collection* const coll : collections) {
        for (auto it = m_renames.cbegin(); it != m_renames.cend(); ++it) {
            if (same_name(coll->name(), it.key())) {
                coll->setName(it.value());
                break;
            }
        }
    }

    QHash<QString, model::Game*> by_key;
    for (model::Game* const game : games) {
        const QString key = GameOverrides::keyFor(*game);
        if (!key.isEmpty())
            by_key.insert(key, game);
    }

    int added = 0;
    for (const Entry& e : m_entries) {
        std::vector<model::Game*> members;
        for (const QString& key : e.keys) {
            model::Game* const game = by_key.value(key);
            if (game && std::find(members.cbegin(), members.cend(), game) == members.cend())
                members.push_back(game);
        }
        if (members.empty())
            continue;

        const auto found = std::find_if(collections.cbegin(), collections.cend(),
            [&e](const model::Collection* c) { return same_name(c->name(), e.name); });
        model::Collection* coll = nullptr;
        if (found != collections.cend()) {
            coll = *found;
            coll->addGames(members);
        }
        else {
            coll = new model::Collection(e.name);
            coll->setGames(std::vector<model::Game*>(members));
            collections.push_back(coll);
        }
        for (model::Game* const game : members) {
            if (!has_collection(*game, coll)) {
                game->addCollection(coll);
                added++;
            }
        }
    }

    // hidden ones leave the list; their games keep them (the first one may be a game's system). They
    // move to the UI thread now, as setGameData does with the others, so they can come back later
    if (!m_hidden_names.isEmpty()) {
        const auto new_end = std::remove_if(collections.begin(), collections.end(), [this](model::Collection* coll) {
            const bool hide = std::any_of(m_hidden_names.cbegin(), m_hidden_names.cend(),
                [coll](const QString& n) { return same_name(n, coll->name()); });
            if (hide) {
                if (m_api) {
                    coll->moveToThread(m_api->thread());
                    coll->setParent(m_api);
                }
                m_hidden.emplace_back(coll);
            }
            return hide;
        });
        collections.erase(new_end, collections.end());
    }

    // DECKOS: a game whose collections are all hidden leaves All games, Home and the rest too (it stays in
    // its hidden collections and is listed in Hidden apps). One visible collection keeps it in the library
    m_coll_hidden_games.clear();
    if (!m_hidden.empty()) {
        QSet<const model::Collection*> hidden_set;
        for (const QPointer<model::Collection>& c : m_hidden)
            hidden_set.insert(c.data());
        const auto new_end = std::remove_if(games.begin(), games.end(), [&](model::Game* game) {
            const auto& colls = game->collectionsModel()->entries();
            if (colls.empty())
                return false;
            QStringList names;
            for (const model::Collection* c : colls) {
                if (!hidden_set.contains(c))
                    return false;
                names << c->name();
            }
            m_coll_hidden_games.push_back({ GameOverrides::keyFor(*game), game->title(), names.join(QStringLiteral(", ")) });
            m_coll_hidden_objects.emplace_back(game);
            if (m_api) {
                game->moveToThread(m_api->thread());
                game->setParent(m_api);
            }
            return true;
        });
        games.erase(new_end, games.end());
        if (!m_coll_hidden_games.empty())
            Log::info(LOGTAG, LOGMSG("%1 games only in hidden collections left out").arg(m_coll_hidden_games.size()));
    }

    std::sort(collections.begin(), collections.end(), model::sort_collections);
    if (!m_entries.empty() || !m_renames.isEmpty() || !m_hidden.empty()) {
        Log::info(LOGTAG, LOGMSG("Your collections: %1, %2 games put in them, %3 renamed, %4 hidden")
            .arg(m_entries.size()).arg(added).arg(m_renames.size()).arg(m_hidden.size()));
    }
}

void UserCollections::dropHidden()
{
    // forgotten, not deleted: like the library's own objects after a reload, a page may still hold one
    // (they stay parented to the api object). Showing one again during the reload would have put this
    // old generation's collection into the new library.
    const QMutexLocker lock(&m_lock);
    m_hidden.clear();
    m_coll_hidden_objects.clear();
    // (m_coll_hidden_games, the list Hidden apps shows, stays until the next apply)
}

QVariantList UserCollections::allCollections() const
{
    QVariantList out;
    if (!m_api)
        return out;
    auto row = [this](const model::Collection* coll, bool hidden) {
        return QVariantMap {
            { QStringLiteral("name"), coll->name() },
            { QStringLiteral("shortName"), coll->shortName() },
            { QStringLiteral("count"), coll->gameList() ? coll->gameList()->count() : 0 },
            { QStringLiteral("hidden"), hidden },
            { QStringLiteral("user"), originalName(coll->name()).isEmpty() },
        };
    };
    const QMutexLocker lock(&m_lock);
    for (const model::Collection* coll : m_api->collections()->entries())
        out << row(coll, false);
    for (const QPointer<model::Collection>& coll : m_hidden) {
        if (coll)
            out << row(coll, true);
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("name")).toString(),
                                           b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

bool UserCollections::setHidden(const QString& name, bool hide)
{
    if (!m_api)
        return false;
    if (hide) {
        model::Collection* coll = collection(name);
        if (!coll)
            return false;
        m_api->removeCollection(coll);
        {
            const QMutexLocker lock(&m_lock);
            m_hidden.emplace_back(coll);
            if (!std::any_of(m_hidden_names.cbegin(), m_hidden_names.cend(), [&](const QString& n) { return same_name(n, name); }))
                m_hidden_names << coll->name();
            save();
        }
        Log::info(LOGTAG, LOGMSG("Collection `%1` hidden").arg(coll->name()));
    }
    else {
        model::Collection* coll = hiddenCollection(name);
        {
            const QMutexLocker lock(&m_lock);
            m_hidden_names.erase(std::remove_if(m_hidden_names.begin(), m_hidden_names.end(),
                [&](const QString& n) { return same_name(n, name); }), m_hidden_names.end());
            m_hidden.erase(std::remove_if(m_hidden.begin(), m_hidden.end(),
                [&](const QPointer<model::Collection>& c) { return !c || c == coll; }), m_hidden.end());
            save();
        }
        if (coll)
            m_api->addCollection(coll);
        Log::info(LOGTAG, LOGMSG("Collection `%1` shown again").arg(name));
    }
    emit listChanged();
    emit hiddenGamesChanged(); // games only in hidden collections leave (or come back to) the library
    return true;
}

QString UserCollections::rename(const QString& name, const QString& new_name)
{
    if (!m_api)
        return tr("No library");
    const QString clean = new_name.simplified();
    if (clean.isEmpty())
        return tr("Type a name for the collection");
    if (clean.length() > MAX_NAME)
        return tr("That name is too long (%1 letters at most)").arg(MAX_NAME);
    model::Collection* coll = collection(name);
    if (!coll)
        coll = hiddenCollection(name);
    if (!coll)
        return tr("There is no collection called %1").arg(name);
    if (!same_name(name, clean) && (collection(clean) || hiddenCollection(clean)))
        return tr("There is a collection called %1 already").arg(clean);

    const QString old = coll->name();
    bool icon_moved = false;
    {
        const QMutexLocker lock(&m_lock);
        const QString original = originalName(old);
        if (!original.isEmpty()) {
            if (original == clean)
                m_renames.remove(original);
            else
                m_renames.insert(original, clean);
        }
        for (Entry& e : m_entries) {
            if (same_name(e.name, old))
                e.name = clean;
        }
        for (QString& hidden : m_hidden_names) {
            if (same_name(hidden, old))
                hidden = clean;
        }
        icon_moved = m_icons.contains(old.toLower()) && old.toLower() != clean.toLower();
        if (icon_moved)
            m_icons.insert(clean.toLower(), m_icons.take(old.toLower())); // the icon goes along
        save();
    }
    coll->setName(clean);
    m_api->sortCollections();
    Log::info(LOGTAG, LOGMSG("Collection `%1` renamed to `%2`").arg(old, clean));
    emit listChanged();
    if (icon_moved)
        emit iconsChanged();
    return {};
}

QVariantList UserCollections::forGame(QObject* obj) const
{
    QVariantList out;
    auto game = qobject_cast<model::Game*>(obj);
    if (!game || !m_api)
        return out;
    const QString key = GameOverrides::keyFor(*game);

    const QMutexLocker lock(&m_lock);
    for (model::Collection* const coll : m_api->collections()->entries()) {
        const Entry* e = entry(coll->name());
        out.append(QVariantMap {
            { QStringLiteral("name"), coll->name() },
            { QStringLiteral("member"), has_collection(*game, coll) },
            { QStringLiteral("mine"), e && !key.isEmpty() && e->keys.contains(key) },
            { QStringLiteral("count"), coll->gameList() ? coll->gameList()->count() : 0 },
        });
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("name")).toString(),
                                           b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

QString UserCollections::existingName(const QString& name) const
{
    const QString clean = name.simplified();
    if (clean.isEmpty())
        return {};
    if (model::Collection* coll = collection(clean) ? collection(clean) : hiddenCollection(clean))
        return coll->name();
    return {};
}

QObject* UserCollections::appGame(const QString& package) const
{
    if (!m_api || package.isEmpty())
        return nullptr;
    const QString key = QStringLiteral("uri:android:") + package;
    for (model::Game* const game : m_api->allGames()->entries()) {
        if (GameOverrides::keyFor(*game) == key)
            return game;
    }
    const QMutexLocker lock(&m_lock);
    for (const QPointer<model::Game>& game : m_coll_hidden_objects) {
        if (game && GameOverrides::keyFor(*game) == key)
            return game.data();
    }
    return nullptr;
}

QVariantList UserCollections::forApp(const QString& package) const
{
    const QString key = QStringLiteral("uri:android:") + package;
    QVariantList out;
    for (const QVariant& v : allCollections()) {
        QVariantMap row = v.toMap();
        if (row.value(QStringLiteral("hidden")).toBool())
            continue;
        const QMutexLocker lock(&m_lock);
        const Entry* e = entry(row.value(QStringLiteral("name")).toString());
        const bool member = e && e->keys.contains(key);
        row.insert(QStringLiteral("member"), member);
        row.insert(QStringLiteral("mine"), member);
        out << row;
    }
    return out;
}

QString UserCollections::add(QObject* obj, const QString& name)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game || !m_api)
        return tr("No game selected");
    const QString clean = name.simplified();
    if (clean.isEmpty())
        return tr("Type a name for the collection");
    if (clean.length() > MAX_NAME)
        return tr("That name is too long (%1 letters at most)").arg(MAX_NAME);
    const QString key = GameOverrides::keyFor(*game);
    if (key.isEmpty())
        return tr("This game has no file, so it can't be put in a collection");

    model::Collection* coll = collection(clean);
    const bool to_hidden = !coll && hiddenCollection(clean);
    if (to_hidden)
        coll = hiddenCollection(clean); // hidden: the game goes in, the collection stays hidden
    if (coll && has_collection(*game, coll))
        return {}; // already in it

    const QString coll_name = coll ? coll->name() : clean;
    {
        const QMutexLocker lock(&m_lock);
        Entry* e = entry(coll_name);
        if (!e) {
            m_entries.push_back({ coll_name, {} });
            e = &m_entries.back();
        }
        if (!e->keys.contains(key))
            e->keys.append(key);
        if (!save())
            return tr("Could not save your collections");
    }

    if (coll) {
        coll->addGames({ game });
    }
    else {
        coll = new model::Collection(coll_name);
        coll->setGames({ game });
        m_api->addCollection(coll);
    }
    game->addCollection(coll);
    if (!to_hidden && !m_api->allGames()->contains(game)) {
        // it was only in hidden collections, so left out of the library: one that's shown brings it back
        m_api->addGame(game);
        const QMutexLocker lock(&m_lock);
        m_coll_hidden_objects.erase(std::remove(m_coll_hidden_objects.begin(), m_coll_hidden_objects.end(), game), m_coll_hidden_objects.end());
        m_coll_hidden_games.erase(std::remove_if(m_coll_hidden_games.begin(), m_coll_hidden_games.end(),
            [&key](const HiddenGame& h) { return h.key == key; }), m_coll_hidden_games.end());
    }
    Log::info(LOGTAG, LOGMSG("`%1` put in your collection `%2`").arg(game->title(), coll_name));
    emit changed(game);
    return {};
}

bool UserCollections::remove(QObject* obj, const QString& name)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game || !m_api)
        return false;
    const QString key = GameOverrides::keyFor(*game);
    QString coll_name;
    {
        const QMutexLocker lock(&m_lock);
        Entry* e = entry(name);
        if (!e || key.isEmpty() || !e->keys.contains(key))
            return false; // there because of the library, not the user

        e->keys.removeAll(key);
        coll_name = e->name;
        if (e->keys.isEmpty()) {
            m_entries.erase(std::find_if(m_entries.begin(), m_entries.end(),
                [e](const Entry& x) { return &x == e; }));
        }
        save();
    }

    if (model::Collection* coll = collection(coll_name)) {
        coll->removeGames({ game });
        game->removeCollection(coll);
        if (!coll->gameList() || coll->gameList()->isEmpty())
            m_api->removeCollection(coll);
    }
    Log::info(LOGTAG, LOGMSG("`%1` taken out of your collection `%2`").arg(game->title(), coll_name));
    emit changed(game);
    return true;
}

} // namespace deckos


namespace deckos {
// --- DECKOS: hidden games (Properties > Delete / Hide) --------------------------------------------------

bool UserCollections::hideGame(QObject* obj)
{
    auto game = qobject_cast<model::Game*>(obj);
    if (!game)
        return false;
    const QString key = GameOverrides::keyFor(*game);
    if (key.isEmpty())
        return false;
    {
        const QMutexLocker lock(&m_lock);
        for (const HiddenGame& h : m_hidden_games)
            if (h.key == key)
                return true;
        const auto& colls = game->collectionsModel()->entries();
        m_hidden_games.push_back({ key, game->title(), colls.empty() ? QString() : colls.front()->name() });
        save();
    }
    Log::info(LOGTAG, LOGMSG("`%1` hidden").arg(game->title()));
    emit hiddenGamesChanged();
    return true;
}

void UserCollections::unhideGame(const QString& key)
{
    {
        const QMutexLocker lock(&m_lock);
        const auto it = std::remove_if(m_hidden_games.begin(), m_hidden_games.end(),
                                       [&key](const HiddenGame& h) { return h.key == key; });
        if (it == m_hidden_games.end())
            return;
        m_hidden_games.erase(it, m_hidden_games.end());
        save();
    }
    emit hiddenGamesChanged();
}

QVariantList UserCollections::hiddenGames() const
{
    const QMutexLocker lock(&m_lock);
    std::vector<HiddenGame> list = m_hidden_games;
    std::sort(list.begin(), list.end(), [](const HiddenGame& a, const HiddenGame& b) {
        return QString::localeAwareCompare(a.title, b.title) < 0;
    });
    const size_t own = list.size();
    QSet<QString> seen;
    for (const HiddenGame& h : list)
        seen.insert(h.key);
    for (const HiddenGame& h : m_coll_hidden_games) {
        if (!seen.contains(h.key))
            list.push_back(h);
    }
    using Row = std::pair<HiddenGame, bool>;
    std::vector<Row> rows;
    for (size_t i = 0; i < list.size(); i++)
        rows.emplace_back(list[i], i >= own);
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return QString::localeAwareCompare(a.first.title, b.first.title) < 0;
    });
    QVariantList out;
    for (const auto& r : rows) {
        out.append(QVariantMap {
            { QStringLiteral("key"), r.first.key }, { QStringLiteral("title"), r.first.title },
            { QStringLiteral("collection"), r.first.collection }, { QStringLiteral("byCollection"), r.second },
        });
    }
    return out;
}

QString UserCollections::showInCollection(const QString& key, const QString& name)
{
    const QString clean = name.simplified();
    if (key.isEmpty())
        return tr("No game selected");
    if (clean.isEmpty())
        return tr("Type a name for the collection");
    if (clean.length() > MAX_NAME)
        return tr("That name is too long (%1 letters at most)").arg(MAX_NAME);
    if (hiddenCollection(clean))
        return tr("%1 is hidden too - pick a collection that is shown").arg(clean);
    {
        const QMutexLocker lock(&m_lock);
        model::Collection* const coll = collection(clean);
        const QString coll_name = coll ? coll->name() : clean;
        Entry* e = entry(coll_name);
        if (!e) {
            m_entries.push_back({ coll_name, {} });
            e = &m_entries.back();
        }
        if (!e->keys.contains(key))
            e->keys.append(key);
        m_hidden_games.erase(std::remove_if(m_hidden_games.begin(), m_hidden_games.end(),
            [&key](const HiddenGame& h) { return h.key == key; }), m_hidden_games.end());
        if (!save())
            return tr("Could not save your collections");
        Log::info(LOGTAG, LOGMSG("Hidden game `%1` shown again in `%2`").arg(key, coll_name));
    }
    emit hiddenGamesChanged();
    return {};
}

} // namespace deckos
