// DeckOS
// Settings › Permissions and Access: what Android lets DeckOS do, and asking for each permission in one
// place (com/deckos/ingame/Permissions.java). Read again whenever DeckOS comes back to the front (the
// user may have just allowed something in Android's settings) and shortly after asking.

#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantMap>


namespace deckos {

class Permissions : public QObject {
    Q_OBJECT
    /// { android, storage, overlay, usage, notifications, battery, install, writeSettings, pserver, su,
    ///   rootGranted } (booleans; on PC only android = false)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    explicit Permissions(QObject* parent = nullptr);

    Q_INVOKABLE void refresh();
    /// storage, overlay, usage, notifications, battery, install, writeSettings, root, app (DeckOS's
    /// page in Android's settings)
    Q_INVOKABLE void request(const QString& name);

    const QVariantMap& state() const { return m_state; }

signals:
    void changed();

private:
    QVariantMap m_state;
    QTimer m_later;
    int m_rechecks = 0;
};

} // namespace deckos
