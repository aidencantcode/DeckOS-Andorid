// DeckOS
// See Permissions.h

#include "Permissions.h"

#include "Log.h"

#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef Q_OS_ANDROID
#include <QtAndroidExtras/QAndroidJniObject>
#endif


namespace {
#ifdef Q_OS_ANDROID
constexpr auto JNI_PERMISSIONS = "com/deckos/ingame/Permissions";
#endif
} // namespace


namespace deckos {

Permissions::Permissions(QObject* parent)
    : QObject(parent)
{
    // after asking: Android's page or dialog answers in its own time, so look again a few times
    m_later.setInterval(1500);
    connect(&m_later, &QTimer::timeout, this, [this]() {
        refresh();
        if (++m_rechecks >= 6)
            m_later.stop();
    });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive)
            refresh();
    });
    refresh();
}

void Permissions::refresh()
{
    QVariantMap next;
#ifdef Q_OS_ANDROID
    const QString json = QAndroidJniObject::callStaticObjectMethod(JNI_PERMISSIONS, "state", "()Ljava/lang/String;").toString();
    next = QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap();
    next.insert(QStringLiteral("android"), true);
#else
    next.insert(QStringLiteral("android"), false);
#endif
    if (next == m_state)
        return;
    m_state = next;
    emit changed();
}

void Permissions::request(const QString& name)
{
    Log::info(QStringLiteral("Permissions"), LOGMSG("Asking for `%1`").arg(name));
#ifdef Q_OS_ANDROID
    QAndroidJniObject::callStaticMethod<void>(JNI_PERMISSIONS, "request", "(Ljava/lang/String;)V",
                                              QAndroidJniObject::fromString(name).object<jstring>());
#endif
    m_rechecks = 0;
    m_later.start();
}

} // namespace deckos
