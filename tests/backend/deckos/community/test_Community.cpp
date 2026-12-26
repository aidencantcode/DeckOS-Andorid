// DeckOS
// Tests for the parts of the Community tab, the Store's Recomps, Storage and controller repeat that need
// no network: reading a hub page, matching a game by its name, cutting the catalogue down.

#include <QtTest/QtTest>

#include "deckos/Community.h"
#include "deckos/KeyPacer.h"
#include "deckos/Recomps.h"
#include "deckos/StorageUsage.h"

using namespace deckos;


class test_Community : public QObject {
    Q_OBJECT

private slots:
    void hub_page();
    void names_data();
    void names();
    void matching();
    void catalog();
    void catalog_refuses();
    void asset_names();
    void key_repeat();
    void drive();
};

void test_Community::hub_page()
{
    // the shape of steamcommunity.com/app/<id>/homecontent/ (2026-12-26), shortened
    const QString html = QStringLiteral(
        "<div id=\"page1\">"
        "<div data-modal-content-url=\"https://steamcommunity.com/sharedfiles/filedetails/?id=11&amp;insideModal=1\" data-publishedfileid=\"0\"></div>"
        "<div class=\"apphub_Card modalContentLink\" data-publishedfileid=\"11\" data-modal-content-url=\"https://steamcommunity.com/sharedfiles/filedetails/?id=11&amp;insideModal=1\">"
        "<div class=\"apphub_CardContentMain\"><div class=\"apphub_CardContentPreviewImageBorder\">"
        "<img class=\"apphub_CardContentPreviewImage\" src=\"https://images.steamusercontent.com/ugc/1/A/?imw=1024&amp;imh=576\"></div>"
        "<div class=\"apphub_CardRating rateUp\"> 42 </div><div class=\"apphub_CardContentType\">Screenshot</div>"
        "<div class=\"apphub_CardContentTitle ellipsis\">Fish &amp; Chips</div></div></div>"
        "<div class=\"apphub_Card modalContentLink\" data-publishedfileid=\"12\">"
        "<img class=\"apphub_CardContentPreviewImage\" src=\"https://img.youtube.com/vi/abcDEF12345/0.jpg\">"
        "<div class=\"apphub_CardContentType\">Video</div></div>"
        "<div class=\"apphub_Card modalContentLink\" data-publishedfileid=\"13\"><div class=\"apphub_CardContentType\">Review</div></div>"
        "</div>");
    const QVariantList cards = community::parse_hub(html);
    QCOMPARE(cards.size(), 2); // the one without a picture is dropped

    const QVariantMap shot = cards[0].toMap();
    QCOMPARE(shot.value("type").toString(), QStringLiteral("screenshot"));
    QCOMPARE(shot.value("id").toString(), QStringLiteral("11"));
    QCOMPARE(shot.value("title").toString(), QStringLiteral("Fish & Chips"));
    QCOMPARE(shot.value("rating").toString(), QStringLiteral("42"));
    QCOMPARE(shot.value("link").toString(), QStringLiteral("https://steamcommunity.com/sharedfiles/filedetails/?id=11&insideModal=1"));
    QVERIFY(shot.value("full").toString().startsWith(QLatin1String("https://images.steamusercontent.com/ugc/1/A/?imw=1920")));

    const QVariantMap video = cards[1].toMap();
    QCOMPARE(video.value("type").toString(), QStringLiteral("video"));
    QCOMPARE(video.value("videoId").toString(), QStringLiteral("abcDEF12345"));
    QCOMPARE(video.value("link").toString(), QStringLiteral("https://www.youtube.com/watch?v=abcDEF12345"));

    QVERIFY(community::parse_hub(QString()).isEmpty());
    QVERIFY(community::parse_hub(QStringLiteral("<html>Access denied</html>")).isEmpty());
}

void test_Community::names_data()
{
    QTest::addColumn<QString>("a");
    QTest::addColumn<QString>("b");
    QTest::newRow("region") << "Chrono Trigger (USA) [!]" << QStringLiteral("CHRONO TRIGGER\u00ae");
    QTest::newRow("article") << "Legend of Zelda, The - The Minish Cap (USA)" << "The Legend of Zelda: The Minish Cap";
    QTest::newRow("and") << "Ratchet & Clank" << "Ratchet and Clank";
    QTest::newRow("accent") << QStringLiteral("Pok\u00e9mon Red") << "Pokemon Red";
}

void test_Community::names()
{
    QFETCH(QString, a);
    QFETCH(QString, b);
    QVERIFY(!community::match_key(a).isEmpty());
    QCOMPARE(community::match_key(a), community::match_key(b));
}

void test_Community::matching()
{
    using community::best_match;
    // the exact name wins over an edition that comes first
    QCOMPARE(best_match("Dark Souls", { "Dark Souls: Remastered", "DARK SOULS" }), 1);
    QCOMPARE(best_match("Dark Souls (USA)", { "Dark Souls II", "Dark Souls: Remastered" }), 1);
    // another game of the series is no match
    QCOMPARE(best_match("Final Fantasy", { "Final Fantasy VII", "Final Fantasy X/X-2 HD Remaster" }), -1);
    QCOMPARE(best_match("", { "Anything" }), -1);
    QCOMPARE(best_match("Metroid Fusion", {}), -1);
}

namespace {
QByteArray app(const QByteArray& id, const QByteArray& extra = QByteArray(), const QByteArray& package = "org.fans.port",
               const QByteArray& repo = "fans/port", const QByteArray& sig = QByteArray(64, 'a'))
{
    return "{\"id\":\"" + id + "\",\"name\":\"" + id + "\",\"origin\":\"n64\",\"android_package\":\"" + package
        + "\",\"repo\":\"" + repo + "\",\"android_sig\":\"" + sig + "\"" + extra + "}";
}
QVariantList parse(const QByteArrayList& apps)
{
    return recomps::from_catalog("{\"origins\":[{\"id\":\"n64\",\"name\":\"Nintendo 64\"}],\"apps\":[" + apps.join(',') + "]}");
}
} // namespace

void test_Community::catalog()
{
    const QVariantList list = parse({ app("few", ",\"players\":3"),
        app("many", ",\"players\":90,\"cover\":\"http://plain.example/a.jpg\",\"hero\":\"https://cdn.example/h.jpg\"") });
    QCOMPARE(list.size(), 2);
    const QVariantMap first = list[0].toMap();
    QCOMPARE(first.value("id").toString(), QStringLiteral("recomp:many")); // most played first
    QCOMPARE(first.value("system").toString(), QStringLiteral("Nintendo 64"));
    QCOMPARE(first.value("hero").toString(), QStringLiteral("https://cdn.example/h.jpg"));
    QVERIFY(first.value("cover").toString().isEmpty()); // pictures over https only
}

void test_Community::catalog_refuses()
{
    QVERIFY(parse({ app("a", "", "") }).isEmpty());                               // no Android build
    QVERIFY(parse({ app("a", "", "org.fans.port; echo hi") }).isEmpty());         // not a package name
    QVERIFY(parse({ app("a", "", "org.fans.port", "../../elsewhere") }).isEmpty()); // not a repository
    QVERIFY(parse({ app("a", "", "org.fans.port", "fans/port", "") }).isEmpty()); // no signature to check
    QVERIFY(parse({ app("a", ",\"host\":\"gitlab\"") }).isEmpty());
    QVERIFY(parse({ app("a", ",\"project_gone\":true") }).isEmpty());
    QVERIFY(parse({ app("a", ",\"android_abis\":[\"x86_64\"]") }).isEmpty());
    QVERIFY(recomps::from_catalog("<html>").isEmpty());
}

void test_Community::asset_names()
{
    const QRegularExpression rx(recomps::asset_pattern(QStringLiteral("Dusklight-*-android-arm64.apk")));
    QVERIFY(rx.isValid());
    QVERIFY(rx.match("Dusklight-1.2.0-android-arm64.apk").hasMatch());
    QVERIFY(!rx.match("Dusklight-1.2.0-android-arm64.apk.sha256").hasMatch());
    QVERIFY(!rx.match("Dusklight-1.2.0-android-arm64xapk").hasMatch()); // the dot is a dot
    QVERIFY(QRegularExpression(recomps::asset_pattern(QString())).match("any.apk").hasMatch());
}

void test_Community::key_repeat()
{
    QVERIFY(KeyPacer::intervalFor(0) > KeyPacer::intervalFor(1)); // a pause first
    for (int i = 1; i < 60; i++) {
        QVERIFY(KeyPacer::intervalFor(i + 1) <= KeyPacer::intervalFor(i));
        QVERIFY(KeyPacer::intervalFor(i) >= 30);
    }
}

void test_Community::drive()
{
    const QString drive = StorageUsage::driveOf(QCoreApplication::applicationFilePath());
    QVERIFY(!drive.isEmpty());
    QVERIFY(QCoreApplication::applicationFilePath().startsWith(drive, Qt::CaseInsensitive));
}


QTEST_MAIN(test_Community)
#include "test_Community.moc"
