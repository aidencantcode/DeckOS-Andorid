// DeckOS
// Holding a direction on the controller, done like a console: a short pause, then an even, slightly
// accelerating repeat that never gets ahead of the screen. Android repeats a held key every 50 ms whether
// or not the last step was drawn; on a heavy page the steps piled up, and the selection stuttered and ran
// on after the button was let go.

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QQuickWindow;


namespace deckos {

class KeyPacer : public QObject {
    Q_OBJECT
public:
    explicit KeyPacer(QObject* parent = nullptr);

    /// the pause before a repeat, `count` being how many went before (0: the first one)
    static int intervalFor(int count);

protected:
    bool eventFilter(QObject* target, QEvent* event) override;

private:
    QPointer<QQuickWindow> m_window;
    QTimer m_timer;
    QElapsedTimer m_since_step;
    int m_key = 0;
    int m_count = 0;
    bool m_drawn = true;        // the last step was on screen
    bool m_sending = false;     // our own repeat is passing through the filter

    void watch(QQuickWindow* window);
    void step();
    void stop();
};

} // namespace deckos
