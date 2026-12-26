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

#include <QString>
#include <QStringList>
#include <vector>

namespace model {
class Collection;
class Game;
}

namespace providers {
class Provider;
class SearchContext;
}

class GameDataCache {
public:
    /// DECKOS: `stale_ok`: also when it is out of date (a ROM folder is missing: the last whole library
    /// is better than one with holes)
    static bool load(
        providers::SearchContext&,
        const std::vector<providers::Provider*>&,
        bool stale_ok = false);

    static void save(
        const providers::SearchContext&,
        const std::vector<providers::Provider*>&,
        const std::vector<model::Collection*>&,
        const std::vector<model::Game*>&,
        const QString& fingerprint);

    /// DECKOS: what the library is made from. Taken before a scan, so files that change while it runs
    /// make the saved cache out of date instead of hiding the change.
    static QString buildFingerprint(
        const providers::SearchContext&,
        const std::vector<providers::Provider*>&);

    static void clear();

private:
    static QString cacheFilePath();
};