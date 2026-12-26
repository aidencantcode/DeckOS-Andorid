// Pegasus Frontend
// Copyright (C) 2017-2019  Mátyás Mustoha
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.


#include "Api.h"

#include "Log.h"
#include "model/gaming/GameFile.h"

#include <algorithm>


namespace model {
ApiObject::ApiObject(const backend::CliArgs&, QObject* parent)
    : QObject(parent)
    , m_launch_game_file(nullptr)
    , m_collections(new CollectionListModel(this))
    , m_all_games(new GameListModel(this))
{
    // DECKOS: queued - themes save settings from inside property change handlers (StMini does it
    // everywhere); a synchronous notification re-ran every `api.memory` binding while the binding that
    // caused the save was still updating, which Qt reports as a binding loop. get()/has() still see
    // new values immediately; only bindings update one event-loop turn later.
    connect(&m_memory, &model::Memory::dataChanged,
            this, &ApiObject::memoryChanged, Qt::QueuedConnection);
}

void ApiObject::clearGameData()
{
    Q_ASSERT(m_collections);
    m_collections->update({});

    Q_ASSERT(m_all_games);
    m_all_games->update({});
}

void ApiObject::setGameData(std::vector<model::Collection*>&& collections, std::vector<model::Game*>&& games)
{
    Q_ASSERT(m_all_games && m_all_games->entries().empty());
    Q_ASSERT(m_collections && m_collections->entries().empty());

    for (model::Game* const game : qAsConst(games))
        adoptGame(game);

    for (model::Collection* const coll : qAsConst(collections)) {
        coll->moveToThread(thread());
        coll->setParent(this);
    }

    m_all_games->update(std::move(games));
    m_collections->update(std::move(collections));

    Log::info(LOGMSG("%1 games found").arg(m_all_games->count()));
    emit gamedataReady();
}

void ApiObject::adoptGame(model::Game* game)
{
    game->moveToThread(thread());
    game->setParent(this);

    connect(game, &model::Game::launchFileSelectorRequested,
            this, &ApiObject::onGameFileSelectorRequested);
    connect(game, &model::Game::favoriteChanged,
            this, &ApiObject::onGameFavoriteChanged);

    for (model::GameFile* const gamefile : game->filesModel()->entries()) {
        connect(gamefile, &model::GameFile::launchRequested,
                this, &ApiObject::onGameFileLaunchRequested);
    }
}

void ApiObject::addGame(model::Game* game)
{
    if (!game || m_all_games->contains(game))
        return;
    adoptGame(game);
    std::vector<model::Game*> games = m_all_games->entries();
    games.insert(std::upper_bound(games.begin(), games.end(), game, model::sort_games), game);
    m_all_games->update(std::move(games));
}

void ApiObject::addCollection(model::Collection* coll)
{
    if (!coll || m_collections->contains(coll))
        return;
    coll->moveToThread(thread());
    coll->setParent(this);

    std::vector<model::Collection*> colls = m_collections->entries();
    colls.insert(std::upper_bound(colls.begin(), colls.end(), coll, model::sort_collections), coll);
    m_collections->update(std::move(colls));
}

void ApiObject::sortCollections()
{
    std::vector<model::Collection*> colls = m_collections->entries();
    std::sort(colls.begin(), colls.end(), model::sort_collections);
    m_collections->update(std::move(colls));
}

void ApiObject::removeCollection(model::Collection* coll)
{
    std::vector<model::Collection*> colls = m_collections->entries();
    const auto it = std::find(colls.begin(), colls.end(), coll);
    if (it == colls.end())
        return;
    colls.erase(it);
    m_collections->update(std::move(colls));
    // the object stays (parented here): a page may still hold it, as after a library reload
}

void ApiObject::removeGame(model::Game* game)
{
    if (!game)
        return;
    std::vector<model::Game*> games = m_all_games->entries();
    const auto it = std::find(games.begin(), games.end(), game);
    if (it != games.end()) {
        games.erase(it);
        m_all_games->update(std::move(games));
    }
    std::vector<model::Collection*> colls = m_collections->entries();
    bool emptied = false;
    for (model::Collection* const coll : colls) {
        if (!coll->gameList())
            continue;
        const auto& members = coll->gameList()->entries();
        if (std::find(members.cbegin(), members.cend(), game) == members.cend())
            continue;
        coll->removeGames({ game });
        emptied = emptied || coll->gameList()->entries().empty();
    }
    if (emptied) {
        colls.erase(std::remove_if(colls.begin(), colls.end(), [](const model::Collection* c) {
            return !c->gameList() || c->gameList()->entries().empty();
        }), colls.end());
        m_collections->update(std::move(colls));
    }
}

void ApiObject::onGameFileSelectorRequested()
{
    auto game = static_cast<model::Game*>(QObject::sender());
    emit eventSelectGameFile(game);
}

void ApiObject::onGameFileLaunchRequested()
{
    auto* const file = static_cast<model::GameFile*>(QObject::sender());
    if (m_launch_game_file) {
        emit launchWhileRunning(file); // DECKOS: may finish the last game's session (or drop this launch)
        if (m_launch_game_file)
            return;
    }

    m_launch_game_file = file;
    emit launchGameFile(m_launch_game_file);
}

void ApiObject::onGameLaunchOk()
{
    Q_ASSERT(m_launch_game_file);
    emit gameFileLaunched(m_launch_game_file);
}

void ApiObject::onGameLaunchError(QString msg)
{
    Q_ASSERT(m_launch_game_file);
    m_launch_game_file = nullptr;
    emit eventLaunchError(msg);
}

void ApiObject::onGameProcessFinished()
{
    Q_ASSERT(m_launch_game_file);
    emit gameFileFinished(m_launch_game_file);
    m_launch_game_file = nullptr;
}

void ApiObject::onGameFavoriteChanged()
{
    emit favoritesChanged();
}

void ApiObject::onLocaleChanged()
{
    emit retranslationRequested();
}

void ApiObject::onThemeChanged(QString theme_dir)
{
    m_memory.changeTheme(theme_dir);
}
} // namespace model
