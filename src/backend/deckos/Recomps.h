// DeckOS
// The Store's Recomps tab (`deckos.recomps`): console and PC games rebuilt as native Android apps by fans.
// The list is RecompLauncher's public catalogue (recomplauncher.com/pc-catalog.json, about 5 MB
// compressed), read at most once a day and cut down to the projects with an Android APK. The APK itself
// comes from the project's own GitHub release and is only installed when it carries the signature the
// catalogue names. Downloading and installing is Updates' job, like an emulator's. No game files anywhere:
// most of them ask for the player's own copy ("needs").

#pragma once

#include <QObject>
#include <QVariantList>

class QNetworkAccessManager;


namespace deckos {

class Updates;

namespace recomps {
/// the Android entries of the catalogue, most played first (see Recomps::items)
QVariantList from_catalog(const QByteArray& json);
/// "Dusklight-*-android-arm64.apk" -> a regular expression for the whole file name
QString asset_pattern(const QString& glob);
} // namespace recomps


class Recomps : public QObject {
    Q_OBJECT
    /// { id ("recomp:<id>"), package, name, game, origin ("n64"), system ("Nintendo 64"), genre, blurb, about,
    /// author, needs, repo, tag, asset, version, versionCode, minSdk, sig, size, released, added, players,
    /// stars, icon, cover, hero, logo, grid, shots }
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    /// "", "loading", "ready", "error"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString source READ source CONSTANT)

public:
    Recomps(Updates* updates, QObject* parent = nullptr);

    const QVariantList& items() const { return m_items; }
    const QString& state() const { return m_state; }
    QString source() const;

    /// the Store shows them: the kept list at once, a new one when it is older than a day
    Q_INVOKABLE void load(bool force = false);
    Q_INVOKABLE QVariantMap item(const QString& id) const;

signals:
    void changed();

private:
    Updates* const m_updates;
    QNetworkAccessManager* const m_net;
    QVariantList m_items;
    QString m_state;
    QByteArray m_etag;
    qint64 m_checked = 0;
    bool m_read = false, m_busy = false;

    void take(const QVariantList& items);
    void fetch();
    void save() const;
};

} // namespace deckos
