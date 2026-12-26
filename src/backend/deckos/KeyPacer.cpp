// DeckOS
// See KeyPacer.h

#include "KeyPacer.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QQuickWindow>


namespace {
constexpr int FIRST_PAUSE = 300;     // before the first repeat
constexpr int SLOW = 115;            // the first repeats...
constexpr int FAST = 62;             // ...and the pace they reach
constexpr int LONGEST_WAIT = 180;    // a step that changes nothing on screen draws no frame: go on after this

bool is_direction(int key)
{
    return key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right;
}
} // namespace


namespace deckos {

KeyPacer::KeyPacer(QObject* parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &KeyPacer::step);
    if (qApp)
        qApp->installEventFilter(this);
}

int KeyPacer::intervalFor(int count)
{
    if (count <= 0)
        return FIRST_PAUSE;
    return qMax(FAST, SLOW - (count - 1) * 9);
}

void KeyPacer::watch(QQuickWindow* window)
{
    if (m_window == window)
        return;
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = window;
    connect(window, &QQuickWindow::frameSwapped, this, [this]() { m_drawn = true; }, Qt::QueuedConnection);
}

void KeyPacer::stop()
{
    m_timer.stop();
    m_key = 0;
}

void KeyPacer::step()
{
    if (!m_window || !m_key || !m_window->isActive()) {
        stop();
        return;
    }
    if (!m_drawn && m_since_step.elapsed() < LONGEST_WAIT) {
        m_timer.start(8); // the last step isn't on screen yet
        return;
    }
    m_drawn = false;
    m_since_step.restart();
    m_count++;
    const int key = m_key;
    m_timer.start(intervalFor(m_count));
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(), true);
    m_sending = true;
    QCoreApplication::sendEvent(m_window, &press);
    m_sending = false;
}

bool KeyPacer::eventFilter(QObject* target, QEvent* event)
{
    const QEvent::Type type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease) {
        if (type == QEvent::WindowDeactivate || type == QEvent::ApplicationStateChange)
            stop();
        return false;
    }
    if (m_sending)
        return false;
    // keys reach the window first and are sent on to the item with the focus: only the window's count
    auto* const window = qobject_cast<QQuickWindow*>(target);
    if (!window)
        return false;
    auto* const key = static_cast<QKeyEvent*>(event);
    if (!is_direction(key->key())) {
        if (type == QEvent::KeyPress && !key->isAutoRepeat())
            stop(); // A, B...: whatever opens doesn't get the held direction
        return false;
    }
    if (key->isAutoRepeat())
        return true; // the system's own repeat: replaced by step()
    if (type == QEvent::KeyRelease) {
        if (key->key() == m_key)
            stop();
        return false;
    }
    watch(window);
    m_key = key->key();
    m_count = 0;
    m_drawn = false;
    m_since_step.start();
    m_timer.start(intervalFor(0));
    return false;
}

} // namespace deckos
