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


#pragma once

#include "providers/Provider.h"

#include <QDateTime>
#include <QFutureSynchronizer>
#include <QMutex>


namespace providers {
namespace playtime {

class PlaytimeStats : public Provider {
    Q_OBJECT

public:
    explicit PlaytimeStats(QString db_path, QObject* parent = nullptr);
    explicit PlaytimeStats(QObject* parent = nullptr);
    ~PlaytimeStats() override;  // DECKOS: waits for background writes

    Provider& run(SearchContext&) final;

    void onGameLaunched(model::GameFile* const) final;
    void onGameFinished(model::GameFile* const) final;

    /// DECKOS: the length of the session that finishes next, in seconds, when it isn't launch-to-return
    /// (Android: only the time the game was in front, tracked by DeckOS's in-game layer)
    static void setNextDuration(qint64 seconds);

    /// DECKOS: a session DeckOS didn't start (the game was opened in the emulator itself)
    void addSession(model::GameFile* const, const QDateTime& start, qint64 seconds);

signals:
    void startedWriting();
    void finishedWriting();

private:
    const QString m_db_path;

    QDateTime m_last_launch_time;

    struct QueueEntry {
        model::GameFile* const gamefile;
        const QDateTime launch_time;
        const qint64 duration;

        QueueEntry(model::GameFile* const gamefile, QDateTime launch_time, qint64 duration)
            : gamefile(std::move(gamefile))
            , launch_time(std::move(launch_time))
            , duration(std::move(duration))
        {}
    };
    std::vector<QueueEntry> m_pending_tasks;
    std::vector<QueueEntry> m_active_tasks;

    struct MigrationQueueEntry {
        model::GameFile* const gamefile;

        MigrationQueueEntry(model::GameFile* const gamefile)
            : gamefile(std::move(gamefile))
        {}
    };
    std::vector<MigrationQueueEntry> m_pending_migrations;
    std::vector<MigrationQueueEntry> m_active_migrations;

    QMutex m_queue_guard;

    // DECKOS: the writer tasks capture `this` and emit finishedWriting() as their last step. Whoever
    // waits for that signal may destroy this object while the task is still inside the emit
    // (use-after-free; crashed test_Playtime on Linux CI). The destructor waits for every task.
    QFutureSynchronizer<void> m_writers;

    void start_processing();
};

} // namespace playtime
} // namespace providers
