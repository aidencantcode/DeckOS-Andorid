// Pegasus Frontend
// Copyright (C) 2017-2020  Mátyás Mustoha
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


#include "ProviderManager.h"

#include "AppSettings.h"
#include "GameDataCache.h"
#include "Log.h"
#include "Provider.h"
#include "SearchContext.h"
#include "deckos/Storage.h" // DECKOS
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"

#include <QtConcurrent/QtConcurrent>
#include <QThread>

using ProviderPtr = providers::Provider*;


namespace {
std::vector<ProviderPtr> enabled_providers()
{
    std::vector<ProviderPtr> out;
    for (const auto& provider : AppSettings::providers()) {
        if (provider->enabled())
            out.emplace_back(provider.get());
    }
    return out;
}
} // namespace


ProviderManager::ProviderManager(QObject* parent)
    : QObject(parent)
{
    for (const auto& provider : AppSettings::providers()) {
        connect(provider.get(), &providers::Provider::progressChanged,
                this, &ProviderManager::onProviderProgressChanged);
    }
}

void ProviderManager::run(const bool force_refresh)
{
    // DECKOS: Backend queues a reload asked for during a scan; this one is never started twice
    if (m_future.isRunning()) {
        Log::warning(LOGMSG("A library scan is already running, the new one is skipped"));
        return;
    }

    m_found_games.clear();
    m_found_collections.clear();

    m_future = QtConcurrent::run([this, force_refresh]{
        emit scanStarted();

        // DECKOS: the results go to the UI thread from here (an object can only be pushed to another
        // thread from its own); Backend takes them there, after scanFinished (queued)
        QThread* const ui_thread = thread();
        const auto hand_over = [this, ui_thread]{
            for (model::Game* const game : m_found_games)
                game->moveToThread(ui_thread);
            for (model::Collection* const coll : m_found_collections)
                coll->moveToThread(ui_thread);
        };

        providers::SearchContext sctx;
        sctx.enable_network();

        QElapsedTimer run_timer;
        run_timer.start();

        const std::vector<ProviderPtr> providers = enabled_providers();

        // DECKOS: folders that aren't there now (SD card): their games are missing from a full scan
        const QStringList missing_before = deckos::storage::missing_library_folders();
        const QString fingerprint = GameDataCache::buildFingerprint(sctx, providers);

        if (!force_refresh && GameDataCache::load(sctx, providers, !missing_before.isEmpty())) {
            deckos::storage::set_library_incomplete(!missing_before.isEmpty());
            Log::info(LOGMSG("Skipping full scan due to game index cache"));

            for (const ProviderPtr& provider : providers) {
                if (provider->flags() & providers::PROVIDER_FLAG_CACHEABLE)
                    continue;

                Log::info(LOGMSG("Running lightweight provider after cache restore: %1")
                    .arg(provider->display_name()));
                provider->run(sctx);
            }

            QElapsedTimer finalize_timer;
            finalize_timer.start();
            // TODO: C++17
            std::tie(m_found_collections, m_found_games) = sctx.finalize();
            Log::info(LOGMSG("Game list cache restore took %1ms").arg(finalize_timer.elapsed()));

            m_current_progress = 1.f;
            m_current_stage = QString();
            emit scanProgressChanged(m_current_progress, m_current_stage);
            hand_over();
            emit scanFinished();
            return;
        }
        
        size_t progress_sections = providers.size();
        for (const ProviderPtr provider : providers) {
            if (provider->flags() & providers::PROVIDER_FLAG_HIDE_PROGRESS)
                progress_sections--;
        }

        m_progress_step = 1.f / std::max<size_t>(progress_sections, 1);
        m_current_stage = QString();
        m_current_progress = 0.f;

        for (size_t i = 0; i < providers.size(); i++) {
            providers::Provider& provider = *providers[i];
            m_current_stage = provider.display_name();
            emit scanProgressChanged(m_current_progress, m_current_stage);

            QElapsedTimer provider_timer;
            provider_timer.start();

            provider.run(sctx);

            Log::info(provider.display_name(), LOGMSG("Finished searching in %1ms")
                .arg(QString::number(provider_timer.restart())));

            const bool has_progress = !(provider.flags() & providers::PROVIDER_FLAG_HIDE_PROGRESS);
            if (has_progress)
                m_current_progress += m_progress_step;
        }
        m_current_progress = 1.f;
        m_current_stage = QString();
        emit scanProgressChanged(m_current_progress, m_current_stage);


        if (sctx.has_pending_downloads()) {
            QElapsedTimer network_timer;
            network_timer.start();

            Log::info(LOGMSG("Waiting for online sources..."));

            QEventLoop loop;
            connect(&sctx, &providers::SearchContext::downloadCompleted,
                    &loop, [&loop, &sctx]{ if (!sctx.has_pending_downloads()) loop.quit(); });
            loop.exec();

            Log::info(LOGMSG("Waiting for online sources took %1ms").arg(network_timer.elapsed()));
        }


        QElapsedTimer finalize_timer;
        finalize_timer.start();

        // TODO: C++17
        std::tie(m_found_collections, m_found_games) = sctx.finalize();

        Log::info(LOGMSG("Game list post-processing took %1ms").arg(finalize_timer.elapsed()));
        // DECKOS: a library read without the SD card isn't kept: every start after it would have shown
        // that one, with collections missing
        const bool incomplete = !missing_before.isEmpty() || !deckos::storage::missing_library_folders().isEmpty();
        deckos::storage::set_library_incomplete(incomplete);
        if (incomplete)
            Log::warning(LOGMSG("Some ROM folders were not available: the game index cache is left as it was"));
        else
            GameDataCache::save(sctx, providers, m_found_collections, m_found_games, fingerprint);
        hand_over();
        emit scanFinished();
    });
}

void ProviderManager::onProviderProgressChanged(float percent)
{
    if (m_current_stage.isEmpty())
        return;

    const float safe_percent = qBound(0.f, percent, 1.f);
    emit scanProgressChanged(m_current_progress + m_progress_step * safe_percent, m_current_stage);
}


void ProviderManager::onFavoritesChanged(const std::vector<model::Game*>& all_games) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameFavoriteChanged(all_games);
}

void ProviderManager::onGameLaunched(model::GameFile* const game) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameLaunched(game);
}

void ProviderManager::onGameFinished(model::GameFile* const game) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameFinished(game);
}
