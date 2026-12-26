// DeckOS
// Settings › Storage and Library › Other (`deckos.storage`): what takes the space on each drive, the way
// Steam's Storage page shows it. Games with every file they need (a .cue's tracks, a Steam game's folder),
// installed apps with their data (Android's own numbers; they need "Usage access", without it an app counts
// as the size of its APK), how full each drive is, and when each thing was last used.

#pragma once

#include <QAtomicInt>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVariantList>

namespace model { class ApiObject; class Game; }


namespace deckos {

class Goldberg;
class RomLibrary;

class StorageUsage : public QObject {
    Q_OBJECT
    /// [{ path, name, total, free, games, apps, other, removable }] (bytes)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
    /// [{ key, kind ("game", "app"), title, system, size, lastPlayed (ms, 0 never), playSeconds, image, icon,
    /// package, drive (its path), files (count), systemApp }]
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY busyChanged)
    /// app sizes include their data
    Q_PROPERTY(bool exactApps READ exactApps NOTIFY changed)
    /// every app: [{ package, title, system (part of Android), launchable, size, lastPlayed }], by name
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)

public:
    StorageUsage(model::ApiObject* api, RomLibrary* library, Goldberg* goldberg, QObject* parent = nullptr);
    ~StorageUsage() override;

    const QVariantList& drives() const { return m_drives; }
    const QVariantList& items() const { return m_items; }
    bool busy() const { return m_busy; }
    qreal progress() const { return m_progress; }
    bool exactApps() const { return m_exact; }
    const QVariantList& apps() const { return m_apps; }

    /// measures everything again (in the background)
    Q_INVOKABLE void refresh();
    /// reads the app list alone (quick)
    Q_INVOKABLE void loadApps();
    /// the game of an item, null when it is gone
    Q_INVOKABLE QObject* game(const QString& key) const;
    /// DECKOS: the folders a game is in: [{ path, kind ("rom", or a PC game's "install" and "shortcut") }]
    Q_INVOKABLE QVariantList foldersOf(QObject* game) const;
    /// shows a folder in the device's file manager. "" when done, else what's wrong
    Q_INVOKABLE QString openFolder(const QString& path);
    /// an item was deleted: out of the list, its space free
    Q_INVOKABLE void forget(const QString& key);
    Q_INVOKABLE void openApp(const QString& package);
    /// Android's own page of the app (force stop, permissions...)
    Q_INVOKABLE void openAppInfo(const QString& package);
    /// Android asks before it uninstalls
    Q_INVOKABLE void uninstall(const QString& package);
    Q_INVOKABLE void allowUsageAccess();

    /// the drive a path is on: its root and how it is called there (public for the tests)
    static QString driveOf(const QString& path);

    /// DeckOS is in front again: an app may have been uninstalled
    void onAppActive();

signals:
    void changed();
    void busyChanged();
    void appsChanged();

private:
    model::ApiObject* const m_api;
    RomLibrary* const m_library;
    Goldberg* const m_goldberg;
    QVariantList m_drives, m_items, m_apps;
    QHash<QString, QPointer<QObject>> m_games;
    bool m_busy = false, m_exact = false, m_recheck = false, m_again = false;
    qreal m_progress = 0;
    QAtomicInt m_run;
};

} // namespace deckos
