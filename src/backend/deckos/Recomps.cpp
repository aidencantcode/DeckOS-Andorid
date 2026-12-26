// DeckOS
// See Recomps.h

#include "Recomps.h"

#include "Log.h"
#include "Paths.h"
#include "Updates.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>


namespace {
constexpr qint64 DAY = 24 * 3600;
const char* const CATALOG = "https://recomplauncher.com/pc-catalog.json";

QString kept_path() { return paths::writableConfigDir() + QStringLiteral("/deckos/recomps.json"); }

/// only addresses the interface may load pictures from
QString https(const QJsonValue& v)
{
    const QString s = v.toString();
    return s.startsWith(QLatin1String("https://")) ? s : QString();
}
} // namespace


namespace deckos {
namespace recomps {

QString asset_pattern(const QString& glob)
{
    if (glob.isEmpty())
        return QStringLiteral("\\.apk$");
    QStringList parts;
    for (const QString& p : glob.split(QLatin1Char('*')))
        parts << QRegularExpression::escape(p);
    return QLatin1Char('^') + parts.join(QStringLiteral(".*")) + QLatin1Char('$');
}

QVariantList from_catalog(const QByteArray& json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    QHash<QString, QString> systems;
    for (const QJsonValue& v : root.value(QStringLiteral("origins")).toArray())
        systems.insert(v.toObject().value(QStringLiteral("id")).toString(), v.toObject().value(QStringLiteral("name")).toString());

    static const QRegularExpression repo_rx(QStringLiteral("^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$"));
    static const QRegularExpression package_rx(QStringLiteral("^[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)+$"));
    static const QRegularExpression sig_rx(QStringLiteral("^[0-9a-f]{64}$"));
    QVariantList out;
    for (const QJsonValue& v : root.value(QStringLiteral("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        const QString package = a.value(QStringLiteral("android_package")).toString();
        const QString repo = a.value(QStringLiteral("repo")).toString();
        const QString sig = a.value(QStringLiteral("android_sig")).toString().toLower();
        // only what DeckOS can install and check: GitHub, a known signature, a build for this kind of device
        if (!package_rx.match(package).hasMatch() || !repo_rx.match(repo).hasMatch() || !sig_rx.match(sig).hasMatch()
            || !a.value(QStringLiteral("host")).toString().isEmpty() || a.value(QStringLiteral("project_gone")).toBool())
            continue;
        const QJsonArray abis = a.value(QStringLiteral("android_abis")).toArray();
        if (!abis.isEmpty() && !abis.contains(QStringLiteral("arm64-v8a")))
            continue;
        const QJsonObject about = a.value(QStringLiteral("about")).toObject();
        const QString origin = a.value(QStringLiteral("origin")).toString();
        QVariantList shots;
        for (const QJsonValue& m : a.value(QStringLiteral("media")).toArray()) {
            const QString url = https(m.isObject() ? m.toObject().value(QStringLiteral("url")) : m);
            if (!url.isEmpty() && shots.size() < 8)
                shots << url;
        }
        out << QVariantMap {
            { QStringLiteral("id"), QStringLiteral("recomp:") + a.value(QStringLiteral("id")).toString() },
            { QStringLiteral("package"), package },
            { QStringLiteral("name"), a.value(QStringLiteral("name")).toString() },
            { QStringLiteral("game"), a.value(QStringLiteral("game")).toString() },
            { QStringLiteral("origin"), origin },
            { QStringLiteral("system"), systems.value(origin, origin.toUpper()) },
            { QStringLiteral("genre"), a.value(QStringLiteral("genre")).toString() },
            { QStringLiteral("blurb"), a.value(QStringLiteral("blurb")).toString() },
            { QStringLiteral("about"), about.value(QStringLiteral("summary")).toString().left(900) },
            { QStringLiteral("author"), a.value(QStringLiteral("author")).toString() },
            { QStringLiteral("needs"), a.value(QStringLiteral("needs")).toString() },
            { QStringLiteral("repo"), repo },
            { QStringLiteral("tag"), a.value(QStringLiteral("android_tag")).toString() },
            { QStringLiteral("asset"), a.value(QStringLiteral("assets")).toObject().value(QStringLiteral("android")).toString() },
            { QStringLiteral("version"), a.value(QStringLiteral("android_version")).toString() },
            { QStringLiteral("versionCode"), a.value(QStringLiteral("android_version_code")).toDouble() },
            { QStringLiteral("minSdk"), a.value(QStringLiteral("android_min_sdk")).toInt() },
            { QStringLiteral("sig"), sig },
            { QStringLiteral("size"), a.value(QStringLiteral("android_size")).toString() },
            { QStringLiteral("released"), a.value(QStringLiteral("released")).toString() },
            { QStringLiteral("added"), a.value(QStringLiteral("added")).toString() },
            { QStringLiteral("players"), a.value(QStringLiteral("players")).toInt() },
            { QStringLiteral("stars"), a.value(QStringLiteral("stars")).toInt() },
            { QStringLiteral("icon"), https(a.value(QStringLiteral("icon"))) },
            { QStringLiteral("cover"), https(a.value(QStringLiteral("cover"))) },
            { QStringLiteral("grid"), https(a.value(QStringLiteral("grid"))) },
            { QStringLiteral("hero"), https(a.value(QStringLiteral("hero"))) },
            { QStringLiteral("logo"), https(a.value(QStringLiteral("logo"))) },
            { QStringLiteral("shots"), shots },
        };
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("players")).toInt() > b.toMap().value(QStringLiteral("players")).toInt();
    });
    return out;
}

} // namespace recomps


Recomps::Recomps(Updates* updates, QObject* parent)
    : QObject(parent)
    , m_updates(updates)
    , m_net(new QNetworkAccessManager(this))
{
    // looking for updates reads the catalogue again too, once the owner uses it
    connect(updates, &Updates::checkStarted, this, [this]() {
        if (QFileInfo::exists(kept_path()))
            load();
    });
}

QString Recomps::source() const { return QStringLiteral("recomplauncher.com"); }

QVariantMap Recomps::item(const QString& id) const
{
    for (const QVariant& v : m_items)
        if (v.toMap().value(QStringLiteral("id")).toString() == id)
            return v.toMap();
    return QVariantMap();
}

void Recomps::take(const QVariantList& items)
{
    m_items = items;
    m_state = QStringLiteral("ready");
    m_updates->setRecomps(m_items);
    emit changed();
}

void Recomps::load(bool force)
{
    if (!m_read) {
        m_read = true;
        QFile f(kept_path());
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            m_etag = o.value(QStringLiteral("etag")).toString().toLatin1();
            m_checked = qint64(o.value(QStringLiteral("checked")).toDouble());
            const QVariantList items = o.value(QStringLiteral("items")).toArray().toVariantList();
            if (!items.isEmpty())
                take(items);
        }
    }
    if (!m_busy && (force || m_items.isEmpty() || QDateTime::currentSecsSinceEpoch() - m_checked > DAY))
        fetch();
}

void Recomps::fetch()
{
    m_busy = true;
    if (m_items.isEmpty()) {
        m_state = QStringLiteral("loading");
        emit changed();
    }
    QNetworkRequest request { QUrl(QString::fromLatin1(CATALOG)) };
    request.setRawHeader("User-Agent", "DeckOS");
    if (!m_etag.isEmpty() && !m_items.isEmpty())
        request.setRawHeader("If-None-Match", m_etag);
    request.setTransferTimeout(60000);
    QNetworkReply* reply = m_net->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 304) {
            m_checked = QDateTime::currentSecsSinceEpoch();
            m_busy = false;
            save();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            Log::warning(LOGMSG("Recomps: the catalogue answered %1 (%2)").arg(QString::number(status), reply->errorString()));
            m_busy = false;
            if (m_items.isEmpty()) {
                m_state = QStringLiteral("error");
                emit changed();
            }
            return;
        }
        const QByteArray etag = reply->rawHeader("ETag");
        auto* watcher = new QFutureWatcher<QVariantList>(this); // 19 MB of JSON: not on the interface's thread
        connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher, etag]() {
            watcher->deleteLater();
            m_busy = false;
            const QVariantList items = watcher->result();
            Log::info(LOGMSG("Recomps: %1 Android ports in the catalogue").arg(items.size()));
            if (items.isEmpty()) {
                m_state = m_items.isEmpty() ? QStringLiteral("error") : m_state;
                emit changed();
                return;
            }
            m_etag = etag;
            m_checked = QDateTime::currentSecsSinceEpoch();
            take(items);
            save();
        });
        watcher->setFuture(QtConcurrent::run(&recomps::from_catalog, reply->readAll()));
    });
}

void Recomps::save() const
{
    const QJsonObject o { { QStringLiteral("etag"), QString::fromLatin1(m_etag) }, { QStringLiteral("checked"), double(m_checked) },
                          { QStringLiteral("items"), QJsonArray::fromVariantList(m_items) } };
    QDir().mkpath(QFileInfo(kept_path()).absolutePath());
    QSaveFile f(kept_path());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

} // namespace deckos
