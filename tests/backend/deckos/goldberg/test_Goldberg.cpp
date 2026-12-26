// DeckOS - GoldBerg installs, archives and trophy files (Goldberg.h, Archive.h, Trophies.h)

#include <QtTest/QtTest>

#include "deckos/Archive.h"
#include "deckos/Goldberg.h"
#include "deckos/Trophies.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEndian>

#include "miniz/miniz.h"


namespace {
bool write(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray read(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/// a ustar header block for one entry
QByteArray tar_header(const QByteArray& name, qint64 size, char type)
{
    QByteArray h(512, '\0');
    h.replace(0, name.size(), name);
    h.replace(100, 7, "0000644");
    h.replace(108, 7, "0000000");
    h.replace(116, 7, "0000000");
    const QByteArray sz = QByteArray::number(size, 8).rightJustified(11, '0');
    h.replace(124, 11, sz);
    h.replace(136, 11, "00000000000");
    h[156] = type;
    h.replace(257, 5, "ustar");
    h.replace(148, 8, "        ");
    int sum = 0;
    for (char c : h) sum += static_cast<unsigned char>(c);
    h.replace(148, 7, QByteArray::number(sum, 8).rightJustified(6, '0') + '\0');
    return h;
}

QByteArray tar_entry(const QByteArray& name, const QByteArray& data)
{
    QByteArray out = tar_header(name, data.size(), '0') + data;
    out.append(QByteArray((512 - data.size() % 512) % 512, '\0'));
    return out;
}

const QByteArray kValveDll = QByteArray("MZ....real steam_api....Valve Corporation....");
const QByteArray kForkDll = QByteArray("MZ....gbe_fork....GSE Saves....");
const QByteArray kLegacyDll = QByteArray("MZ....goldberg....Goldberg SteamEmu Saves....");

const QByteArray kList = R"([
  { "name": "ACH_WIN", "displayName": "Winner", "description": "Win once", "hidden": 0, "icon": "win.jpg", "icon_gray": "win_gray.jpg" },
  { "name": "ACH_SECRET", "displayName": { "english": "Secret", "french": "Secret FR" }, "description": "", "hidden": "1", "icon": "s.jpg", "icongray": "s_gray.jpg" }
])";
} // namespace


class test_Goldberg : public QObject {
    Q_OBJECT

private slots:
    void zip_extract();
    void sevenz_extract();
    void untar();
    void real_archives();
    void dll_kinds();
    void install_fork_and_remove();
    void install_keeps_a_repacks_settings();
    void install_legacy();
    void install_existing();
    void already_has_goldberg();
    void schema_to_list();
    void community_page_to_list();
    void trophy_conf();
    void tropusr_rpcs3();
    void tropusr_vita3k();
    void trophy_sets();
    void title_ids();
};


void test_Goldberg::zip_extract()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    mz_zip_archive zip;
    mz_zip_zero_struct(&zip);
    QVERIFY(mz_zip_writer_init_heap(&zip, 0, 0));
    const QByteArray a("thirty-two bit"), b("sixty-four bit");
    QVERIFY(mz_zip_writer_add_mem(&zip, "steam_api.dll", a.constData(), size_t(a.size()), MZ_DEFAULT_COMPRESSION));
    QVERIFY(mz_zip_writer_add_mem(&zip, "experimental/steam_api64.dll", b.constData(), size_t(b.size()), MZ_DEFAULT_COMPRESSION));
    void* buffer = nullptr;
    size_t size = 0;
    QVERIFY(mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size));
    QVERIFY(write(tmp.path() + "/a.zip", QByteArray(static_cast<const char*>(buffer), int(size))));
    mz_free(buffer);
    mz_zip_writer_end(&zip);

    const QStringList entries = deckos::archive::list(tmp.path() + "/a.zip");
    QCOMPARE(entries, (QStringList { "steam_api.dll", "experimental/steam_api64.dll" }));

    QHash<QString, QString> wanted;
    wanted.insert("STEAM_API.DLL", tmp.path() + "/out/x32.dll");
    wanted.insert("experimental\\steam_api64.dll", tmp.path() + "/out/x64.dll");
    QString error;
    QCOMPARE(deckos::archive::extract(tmp.path() + "/a.zip", wanted, &error), 2);
    QVERIFY(error.isEmpty());
    QCOMPARE(read(tmp.path() + "/out/x32.dll"), a);
    QCOMPARE(read(tmp.path() + "/out/x64.dll"), b);

    wanted.insert("missing.dll", tmp.path() + "/out/missing.dll");
    QCOMPARE(deckos::archive::extract(tmp.path() + "/a.zip", wanted, &error), 2);
    QVERIFY(error.contains("missing.dll"));
}

void test_Goldberg::sevenz_extract()
{
    // made with Windows' tar.exe (libarchive): uncompressed and PPMd 7z archives laid out like the
    // GoldBerg fork's release (release/regular/x32|x64/...); the fork itself is LZMA2 (same decoder)
    const QByteArray expected = read(QFINDTESTDATA("data/steam_api.dll.expected"));
    QCOMPARE(expected.size(), 1500);
    for (const QString& name : { QStringLiteral("data/copy.7z"), QStringLiteral("data/ppmd.7z") }) {
        const QString path = QFINDTESTDATA(name);
        QVERIFY2(!path.isEmpty(), qPrintable(name));
        QString error;
        const QStringList entries = deckos::archive::list(path, &error);
        QVERIFY2(entries.contains("release/regular/x32/steam_api.dll"), qPrintable(entries.join(", ") + error));
        QVERIFY(entries.contains("release/regular/x64/steam_api64.dll"));

        QTemporaryDir tmp;
        QHash<QString, QString> wanted;
        wanted.insert("release/regular/x32/steam_api.dll", tmp.path() + "/steam_api.dll");
        wanted.insert("release/regular/x64/steam_api64.dll", tmp.path() + "/steam_api64.dll");
        QCOMPARE(deckos::archive::extract(path, wanted, &error), 2);
        QCOMPARE(read(tmp.path() + "/steam_api.dll"), expected);
        QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/steam_api64.dll"), QString("fork"));
    }
}

void test_Goldberg::untar()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray long_name = "./ux0/user/00/trophy/conf/NPWR00001_00/" + QByteArray(80, 'x') + ".PNG";
    // a folder, a file, a GNU long name ('L') for the next entry, and one trying to leave the folder
    QByteArray fixed;
    fixed += tar_header("./ux0/user/00/trophy/", 0, '5');
    fixed += tar_entry("./ux0/user/00/trophy/data/NPWR00001_00/TROPUSR.DAT", "state");
    QByteArray longlink = tar_header("././@LongLink", long_name.size() + 1, 'L') + long_name + '\0';
    longlink.append(QByteArray((512 - (long_name.size() + 1) % 512) % 512, '\0'));
    fixed += longlink;
    fixed += tar_entry("short", "icon");
    fixed += tar_entry("../escape.txt", "nope");
    fixed += QByteArray(1024, '\0');
    QVERIFY(write(tmp.path() + "/t.tar", fixed));

    const QString dest = tmp.path() + "/out";
    QCOMPARE(deckos::archive::untar(tmp.path() + "/t.tar", dest), 2);
    QCOMPARE(read(dest + "/ux0/user/00/trophy/data/NPWR00001_00/TROPUSR.DAT"), QByteArray("state"));
    QCOMPARE(read(dest + "/" + QString::fromLatin1(long_name)), QByteArray("icon"));
    QVERIFY(!QFileInfo::exists(tmp.path() + "/escape.txt"));
}

void test_Goldberg::real_archives()
{
    // the real builds, when downloaded beforehand (DECKOS_TEST_GOLDBERG_DIR with fork.7z / legacy.zip;
    // on Windows, antivirus software may take them away - they're Steam emulators)
    const QString dir = qEnvironmentVariable("DECKOS_TEST_GOLDBERG_DIR");
    if (dir.isEmpty() || (!QFileInfo::exists(dir + "/fork.7z") && !QFileInfo::exists(dir + "/legacy.zip")))
        QSKIP("DECKOS_TEST_GOLDBERG_DIR not set");
    QTemporaryDir tmp;
    for (const QString& name : { QStringLiteral("fork.7z"), QStringLiteral("legacy.zip") }) {
        const QString path = dir + "/" + name;
        if (!QFileInfo::exists(path))
            continue;
        QString error;
        const QStringList entries = deckos::archive::list(path, &error);
        QVERIFY2(!entries.isEmpty(), qPrintable(error));
        QString x32, x64;
        for (const QString& e : entries) {
            const QString n = deckos::archive::normalized_entry(e);
            if (n == "steam_api.dll" || n.endsWith("regular/x86/steam_api.dll") || n.endsWith("regular/x32/steam_api.dll")) x32 = e;
            if (n == "steam_api64.dll" || n.endsWith("regular/x64/steam_api64.dll")) x64 = e;
        }
        QVERIFY2(!x32.isEmpty() && !x64.isEmpty(), qPrintable(entries.join(", ")));
        QHash<QString, QString> wanted;
        wanted.insert(x32, tmp.path() + "/" + name + "/steam_api.dll");
        wanted.insert(x64, tmp.path() + "/" + name + "/steam_api64.dll");
        QCOMPARE(deckos::archive::extract(path, wanted, &error), 2);
        const QString kind = deckos::goldberg::dll_kind(tmp.path() + "/" + name + "/steam_api64.dll");
        QCOMPARE(kind, name.startsWith("fork") ? QString("fork") : QString("legacy"));
        QVERIFY(QFileInfo(tmp.path() + "/" + name + "/steam_api.dll").size() > 100000);
    }
}

void test_Goldberg::dll_kinds()
{
    QTemporaryDir tmp;
    QVERIFY(write(tmp.path() + "/a.dll", kValveDll));
    QVERIFY(write(tmp.path() + "/b.dll", kForkDll));
    QVERIFY(write(tmp.path() + "/c.dll", kLegacyDll));
    QVERIFY(write(tmp.path() + "/d.dll", "MZ some crack"));
    QVERIFY(write(tmp.path() + "/e.dll", "MZ..steam_settings..local_save.txt..")); // the original 0.2.5
    QVERIFY(write(tmp.path() + "/f.dll", "MZ..configs.user.ini.."));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/e.dll"), QString("legacy"));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/f.dll"), QString("fork"));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/a.dll"), QString("steam"));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/b.dll"), QString("fork"));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/c.dll"), QString("legacy"));
    QCOMPARE(deckos::goldberg::dll_kind(tmp.path() + "/d.dll"), QString("other"));
}

void test_Goldberg::install_fork_and_remove()
{
    QTemporaryDir tmp;
    const QString build = tmp.path() + "/build";
    QVERIFY(write(build + "/steam_api.dll", kForkDll + "32"));
    QVERIFY(write(build + "/steam_api64.dll", kForkDll + "64"));
    const QString game = tmp.path() + "/My Game";
    const QString bin = game + "/Engine/Binaries/ThirdParty/Steamworks/Steamv153/Win64";
    QVERIFY(write(bin + "/steam_api64.dll", kValveDll));
    QVERIFY(write(game + "/MyGame.exe", "MZ game"));

    QCOMPARE(deckos::goldberg::find_dlls(game).size(), 1);
    QCOMPARE(deckos::goldberg::find_appid(game), 0u);

    deckos::goldberg::Options o;
    o.variant = "fork";
    o.buildDir = build;
    o.version = "test";
    o.appid = 480;
    o.achievementsJson = kList;
    o.images.insert("win.jpg", "jpg-data");
    QString error;
    QVERIFY2(deckos::goldberg::install(game, o, &error), qPrintable(error));

    QCOMPARE(read(bin + "/steam_api64.dll"), kForkDll + "64");
    QCOMPARE(read(bin + "/steam_api64.dll.deckos-original"), kValveDll);
    QCOMPARE(read(bin + "/steam_settings/steam_appid.txt"), QByteArray("480"));
    QVERIFY(read(bin + "/steam_settings/configs.user.ini").contains("local_save_path=./steam_saves"));
    QCOMPARE(read(bin + "/steam_settings/achievements.json"), kList);
    QCOMPARE(read(bin + "/steam_settings/achievement_images/win.jpg"), QByteArray("jpg-data"));
    QCOMPARE(deckos::goldberg::find_appid(game), 480u);
    QVERIFY(!deckos::goldberg::manifest(game).isEmpty());

    // the game earns one
    const QStringList files = deckos::goldberg::unlock_files(game, 480);
    QCOMPARE(files, QStringList { bin + "/steam_saves/480/achievements.json" });
    QVERIFY(write(files.first(), R"({ "ACH_WIN": { "earned": true, "earned_time": 1764500000 }, "ACH_SECRET": { "earned": false, "earned_time": 0 } })"));
    const auto list = deckos::goldberg::achievements(game, 480);
    QCOMPARE(list.size(), 2);
    QCOMPARE(list.at(0).name, QString("ACH_WIN"));
    QCOMPARE(list.at(0).title, QString("Winner"));
    QVERIFY(list.at(0).earned);
    QCOMPARE(list.at(0).earnedTime, qint64(1764500000));
    QCOMPARE(list.at(0).icon, bin + "/steam_settings/achievement_images/win.jpg");
    QCOMPARE(list.at(1).title, QString("Secret"));
    QVERIFY(list.at(1).hidden);
    QVERIFY(!list.at(1).earned);

    // installing again (another variant) first undoes the last one
    QVERIFY2(deckos::goldberg::install(game, o, &error), qPrintable(error));
    QCOMPARE(read(bin + "/steam_api64.dll.deckos-original"), kValveDll);

    QVERIFY2(deckos::goldberg::remove(game, &error), qPrintable(error));
    QCOMPARE(read(bin + "/steam_api64.dll"), kValveDll);
    QVERIFY(!QFileInfo::exists(bin + "/steam_api64.dll.deckos-original"));
    QVERIFY(!QFileInfo::exists(bin + "/steam_settings"));
    QVERIFY(!QFileInfo::exists(game + "/deckos_goldberg.json"));
    QVERIFY(QFileInfo::exists(files.first())); // the saves stay
    QVERIFY(!deckos::goldberg::remove(game, &error));
}

void test_Goldberg::install_keeps_a_repacks_settings()
{
    QTemporaryDir tmp;
    const QString build = tmp.path() + "/build";
    QVERIFY(write(build + "/steam_api.dll", kForkDll));
    QVERIFY(write(build + "/steam_api64.dll", kForkDll));
    const QString game = tmp.path() + "/Repack";
    QVERIFY(write(game + "/steam_api.dll", "MZ some other emulator"));
    const QByteArray ini = "[user::general]\naccount_name=Player\n";
    QVERIFY(write(game + "/steam_settings/configs.user.ini", ini));
    QVERIFY(write(game + "/steam_settings/steam_appid.txt", "570\n"));
    QVERIFY(write(game + "/steam_settings/achievements.json", kList));

    deckos::goldberg::Options o;
    o.variant = "fork";
    o.buildDir = build;
    o.appid = 570;
    o.achievementsJson = "[]"; // the game's own list wins
    QString error;
    QVERIFY2(deckos::goldberg::install(game, o, &error), qPrintable(error));
    const QByteArray now = read(game + "/steam_settings/configs.user.ini");
    QVERIFY(now.contains("account_name=Player"));
    QVERIFY(now.contains("[user::saves]\nlocal_save_path=./steam_saves"));
    QCOMPARE(read(game + "/steam_settings/achievements.json"), kList);
    QCOMPARE(read(game + "/steam_settings/steam_appid.txt"), QByteArray("570"));

    QVERIFY2(deckos::goldberg::remove(game, &error), qPrintable(error));
    QCOMPARE(read(game + "/steam_settings/configs.user.ini"), ini);
    QCOMPARE(read(game + "/steam_settings/steam_appid.txt"), QByteArray("570\n"));
    QCOMPARE(read(game + "/steam_settings/achievements.json"), kList);
    QCOMPARE(read(game + "/steam_api.dll"), QByteArray("MZ some other emulator"));
}

void test_Goldberg::install_legacy()
{
    QTemporaryDir tmp;
    const QString build = tmp.path() + "/build";
    QVERIFY(write(build + "/steam_api.dll", kLegacyDll));
    QVERIFY(write(build + "/steam_api64.dll", kLegacyDll));
    const QString game = tmp.path() + "/Old";
    QVERIFY(write(game + "/bin/steam_api.dll", kValveDll));
    deckos::goldberg::Options o;
    o.variant = "legacy";
    o.buildDir = build;
    o.appid = 220;
    QString error;
    QVERIFY2(deckos::goldberg::install(game, o, &error), qPrintable(error));
    QCOMPARE(read(game + "/bin/local_save.txt"), QByteArray("steam_saves"));
    QCOMPARE(deckos::goldberg::unlock_files(game, 220), QStringList { game + "/bin/steam_saves/220/achievements.json" });
    QVERIFY(deckos::goldberg::remove(game, &error));
    QVERIFY(!QFileInfo::exists(game + "/bin/local_save.txt"));
}

void test_Goldberg::install_existing()
{
    QTemporaryDir tmp;
    const QString game = tmp.path() + "/HasGse";
    QVERIFY(write(game + "/steam_api64.dll", kForkDll));
    QVERIFY(write(game + "/steam_settings/configs.user.ini", "[user::saves]\nlocal_save_path=./GSE Saves\n"));
    deckos::goldberg::Options o;
    o.variant = "existing";
    o.appid = 10;
    QString error;
    QVERIFY2(deckos::goldberg::install(game, o, &error), qPrintable(error));
    QCOMPARE(read(game + "/steam_api64.dll"), kForkDll); // its own build stays
    // its own save folder is kept and read
    QCOMPARE(deckos::goldberg::unlock_files(game, 10), QStringList { game + "/GSE Saves/10/achievements.json" });
    QVERIFY(deckos::goldberg::remove(game, &error));
    QVERIFY(!QFileInfo::exists(game + "/steam_settings/steam_appid.txt"));

    // a game without GoldBerg can't keep "its own"
    const QString plain = tmp.path() + "/Plain";
    QVERIFY(write(plain + "/steam_api64.dll", kValveDll));
    QVERIFY(!deckos::goldberg::install(plain, o, &error));
    QVERIFY(!QFileInfo::exists(plain + "/deckos_goldberg.json"));
}

void test_Goldberg::already_has_goldberg()
{
    using namespace deckos::goldberg;
    QTemporaryDir tmp;
    const auto has = [&tmp](const QString& name) { const QString r = tmp.path() + "/" + name; return has_goldberg(r, find_dlls(r)); };
    // Steam's own dll: not yet
    QVERIFY(write(tmp.path() + "/Plain/steam_api64.dll", kValveDll));
    QVERIFY(write(tmp.path() + "/Plain/steam_appid.txt", "10"));
    QVERIFY(!has("Plain"));
    // put in by hand, either build, also deeper down
    QVERIFY(write(tmp.path() + "/Fork/bin/x64/steam_api64.dll", kForkDll));
    QVERIFY(has("Fork"));
    QVERIFY(write(tmp.path() + "/Legacy/steam_api.dll", kLegacyDll));
    QVERIFY(has("Legacy"));
    // a build whose strings aren't known, by its settings folder; the launcher variant, by its ini
    QVERIFY(write(tmp.path() + "/Unknown/game/steam_api64.dll", "MZ....packed...."));
    QVERIFY(!has("Unknown"));
    QVERIFY(write(tmp.path() + "/Unknown/game/steam_settings/steam_appid.txt", "10"));
    QVERIFY(has("Unknown"));
    QVERIFY(write(tmp.path() + "/Loader/bin/steam_api64.dll", kValveDll));
    QVERIFY(write(tmp.path() + "/Loader/ColdClientLoader.ini", "[SteamClient]"));
    QVERIFY(has("Loader"));

    // DeckOS's own install counts, until an update of the game brings Steam's dll back
    const QString build = tmp.path() + "/build";
    QVERIFY(write(build + "/steam_api.dll", kForkDll));
    QVERIFY(write(build + "/steam_api64.dll", kForkDll));
    Options o;
    o.variant = "fork";
    o.buildDir = build;
    o.appid = 10;
    QString error;
    QVERIFY2(install(tmp.path() + "/Plain", o, &error), qPrintable(error));
    QVERIFY(has("Plain"));
    QVERIFY(QFile::remove(tmp.path() + "/Plain/steam_api64.dll"));
    QVERIFY(write(tmp.path() + "/Plain/steam_api64.dll", kValveDll));
    QVERIFY(!has("Plain"));
}

void test_Goldberg::schema_to_list()
{
    const QByteArray schema = R"({"game":{"gameName":"Spacewar","availableGameStats":{"achievements":[
        {"name":"ACH_WIN_ONE_GAME","defaultvalue":0,"displayName":"Winner","hidden":0,"description":"Win one game.",
         "icon":"https://cdn.example/apps/480/abc.jpg","icongray":"https://cdn.example/apps/480/def.jpg"}]}}})";
    QHash<QString, QString> images;
    const QByteArray list = deckos::goldberg::definitions_from_schema(schema, &images);
    const QJsonArray arr = QJsonDocument::fromJson(list).array();
    QCOMPARE(arr.size(), 1);
    const QJsonObject a = arr.at(0).toObject();
    QCOMPARE(a.value("name").toString(), QString("ACH_WIN_ONE_GAME"));
    QCOMPARE(a.value("icon").toString(), QString("abc.jpg"));
    QCOMPARE(a.value("icon_gray").toString(), QString("def.jpg"));
    QCOMPARE(images.value("abc.jpg"), QString("https://cdn.example/apps/480/abc.jpg"));
    QVERIFY(deckos::goldberg::definitions_from_schema("{}", nullptr).isEmpty());
}

void test_Goldberg::community_page_to_list()
{
    // laid out like steamcommunity.com/stats/<appid>/achievements/ (checked 2026-12-22): the list sits in
    // the render context's queryData, a JSON string inside the page's JSON
    const QByteArray page = R"(<html><script>window.SSR={"WebConfig":{"MEDIA_CDN_COMMUNITY_URL":"https://cdn.example/community_assets/"},)"
        R"("renderContext":{"queryData":"{\"mutations\":[],\"queries\":[{\"state\":{\"data\":{\"appid\":1145360,\"groups\":[{\"id\":0,)"
        R"(\"achievements\":[{\"internal_key\":256,\"api_name\":\"AchClearTartarus\",\"name\":\"Escaped Tartarus\",)"
        R"(\"description\":\"Clear \\\"Tartarus\\\"\",\"hidden\":false,\"icon_achieved\":\"aaa.jpg\",\"icon_unachieved\":\"bbb.jpg\"},)"
        R"({\"internal_key\":257,\"api_name\":\"AchSecret\",\"name\":\"Secret\",\"description\":\"\",\"hidden\":true,)"
        R"(\"icon_achieved\":\"ccc.jpg\",\"icon_unachieved\":\"ddd.jpg\"}]}]}}}]}"}}</script></html>)";
    QHash<QString, QString> images;
    const QByteArray list = deckos::goldberg::definitions_from_community_page(page, 1145360, &images);
    const QJsonArray arr = QJsonDocument::fromJson(list).array();
    QCOMPARE(arr.size(), 2);
    const QJsonObject a = arr.at(0).toObject();
    QCOMPARE(a.value("name").toString(), QString("AchClearTartarus"));
    QCOMPARE(a.value("displayName").toString(), QString("Escaped Tartarus"));
    QCOMPARE(a.value("description").toString(), QString("Clear \"Tartarus\""));
    QCOMPARE(a.value("icon").toString(), QString("aaa.jpg"));
    QCOMPARE(a.value("icon_gray").toString(), QString("bbb.jpg"));
    QCOMPARE(arr.at(1).toObject().value("hidden").toInt(), 1);
    QCOMPARE(images.value("aaa.jpg"), QString("https://cdn.example/community_assets/images/apps/1145360/aaa.jpg"));
    QCOMPARE(images.size(), 4);

    // a page without public stats (Spacewar): nothing
    QVERIFY(deckos::goldberg::definitions_from_community_page("<html><title>Error</title></html>", 480, &images).isEmpty());
}

void test_Goldberg::trophy_conf()
{
    // bytes before the XML (a QByteArray from a C string would stop at the first zero)
    QByteArray sfm("\x00\x01junk", 6);
    sfm += "<!--Sce-Np-Trophy-Signature: abc-->\n<trophyconf version=\"1.1\">"
        "<npcommid>NPWR01234_00</npcommid><title-name>Demon&apos;s Souls</title-name>"
        "<trophy id=\"000\" hidden=\"no\" ttype=\"P\" pid=\"-1\"><name>Platinum</name><detail>All of it</detail></trophy>"
        "<trophy id=\"001\" hidden=\"yes\" ttype=\"B\" pid=\"000\"><name>Secret</name><detail>Shh</detail></trophy>"
        "</trophyconf>";
    deckos::trophies::Set set;
    QVERIFY(deckos::trophies::parse_conf(QByteArray(sfm.constData() + 0, sfm.size()), set));
    QCOMPARE(set.title, QString("Demon's Souls"));
    QCOMPARE(set.commId, QString("NPWR01234_00"));
    QCOMPARE(set.trophies.size(), 2);
    QCOMPARE(set.trophies.at(0).grade, QChar('P'));
    QVERIFY(set.trophies.at(1).hidden);
    QCOMPARE(set.trophies.at(1).name, QString("Secret"));

    // shadPS4 writes the unlocks into its copy
    deckos::trophies::Set ps4;
    QVERIFY(deckos::trophies::parse_conf("<trophyconf><title-name>Bloodborne</title-name>"
        "<trophy id=\"0\" hidden=\"no\" ttype=\"G\" unlockstate=\"true\" timestamp=\"1700000000\"><name>A</name></trophy>"
        "<trophy id=\"1\" hidden=\"no\" ttype=\"S\"><name>B</name></trophy></trophyconf>", ps4));
    QVERIFY(ps4.trophies.at(0).unlocked);
    QCOMPARE(ps4.trophies.at(0).time, qint64(1700000000) * 1000);
    QVERIFY(!ps4.trophies.at(1).unlocked);
    QCOMPARE(ps4.unlockedCount(), 1);
}

void test_Goldberg::tropusr_rpcs3()
{
    // header + 1 table header (type 6, 2 entries of 16 + 0x60 bytes)
    QByteArray dat(0x30 + 32, '\0');
    qToBigEndian<quint32>(0x818F54ADu, reinterpret_cast<uchar*>(dat.data()));
    qToBigEndian<quint32>(1u, reinterpret_cast<uchar*>(dat.data()) + 8);
    const int table = 0x30;
    const quint32 entry_size = 0x60;
    qToBigEndian<quint32>(6u, reinterpret_cast<uchar*>(dat.data()) + table);
    qToBigEndian<quint32>(entry_size, reinterpret_cast<uchar*>(dat.data()) + table + 4);
    qToBigEndian<quint32>(2u, reinterpret_cast<uchar*>(dat.data()) + table + 12);
    qToBigEndian<quint64>(quint64(dat.size()), reinterpret_cast<uchar*>(dat.data()) + table + 16);
    const qint64 unix_ms = 1700000000000LL;
    const quint64 tick = quint64(unix_ms * 1000 + 62135596800LL * 1000000LL);
    for (int i = 0; i < 2; i++) {
        QByteArray rec(16 + int(entry_size), '\0');
        uchar* body = reinterpret_cast<uchar*>(rec.data()) + 16;
        qToBigEndian<quint32>(quint32(i), body);
        qToBigEndian<quint32>(i == 0 ? 1u : 0u, body + 4);
        if (i == 0)
            qToBigEndian<quint64>(tick, body + 24);
        dat += rec;
    }
    const auto state = deckos::trophies::parse_tropusr_rpcs3(dat);
    QCOMPARE(state.size(), 2);
    QVERIFY(state.value(0).first);
    QCOMPARE(state.value(0).second, unix_ms);
    QVERIFY(!state.value(1).first);
    QVERIFY(deckos::trophies::parse_tropusr_rpcs3("nope").isEmpty());
}

void test_Goldberg::tropusr_vita3k()
{
    QByteArray dat(4 + 16 + 16 + 4 + 4 + 4 + 64 + 128 * 8 + 128 * 4, '\0');
    uchar* raw = reinterpret_cast<uchar*>(dat.data());
    qToLittleEndian<quint32>(0x12D5819Au, raw);
    qToLittleEndian<quint32>((1u << 2) | 1u, raw + 4); // trophies 0 and 2
    qToLittleEndian<quint32>(5u, raw + 40);           // 5 trophies
    qToLittleEndian<quint64>(1700000000u, raw + 112 + 2 * 8);
    const auto state = deckos::trophies::parse_tropusr_vita3k(dat);
    QCOMPARE(state.size(), 5);
    QVERIFY(state.value(0).first);
    QVERIFY(!state.value(1).first);
    QVERIFY(state.value(2).first);
    QCOMPARE(state.value(2).second, qint64(1700000000) * 1000);
}

void test_Goldberg::trophy_sets()
{
    QTemporaryDir tmp;
    // RPCS3 / ARMSX3: <root>/config/dev_hdd0/home/00000001/trophy/NPWR00001_00
    const QString ps3 = tmp.path() + "/ARMSX3/config/dev_hdd0/home/00000001/trophy/NPWR00001_00";
    QVERIFY(write(ps3 + "/TROPCONF.SFM", "<trophyconf><title-name>Demon's Souls</title-name>"
                                         "<trophy id=\"000\" ttype=\"B\"><name>First</name><detail>d</detail></trophy></trophyconf>"));
    QVERIFY(write(ps3 + "/TROP000.PNG", "png"));
    const auto sets = deckos::trophies::find_sets("ps3", tmp.path() + "/ARMSX3");
    QCOMPARE(sets.size(), 1);
    QCOMPARE(sets.at(0).commId, QString("NPWR00001_00"));
    QCOMPARE(sets.at(0).trophies.at(0).icon, ps3 + "/TROP000.PNG");
    QCOMPARE(deckos::trophies::match_set(sets, QString(), "Demon's Souls"), 0);
    QCOMPARE(deckos::trophies::match_set(sets, "NPWR00001_00", "x"), 0);
    QCOMPARE(deckos::trophies::match_set(sets, QString(), "Completely different"), -1);

    // Vita3K: ux0/user/00/trophy/conf + data
    const QString vita = tmp.path() + "/vita/ux0/user/00/trophy";
    QVERIFY(write(vita + "/conf/NPWR00002_00/TROPCONF.SFM", "<trophyconf><trophy id=\"000\" ttype=\"G\"/></trophyconf>"));
    QVERIFY(write(vita + "/conf/NPWR00002_00/TROP.SFM", "<trophyconf><title-name>Persona 4 Golden</title-name>"
                                                        "<trophy id=\"000\"><name>Named</name><detail>Det</detail></trophy></trophyconf>"));
    QByteArray dat(4 + 16 + 16 + 4 + 4 + 4 + 64 + 128 * 8 + 128 * 4, '\0');
    qToLittleEndian<quint32>(0x12D5819Au, reinterpret_cast<uchar*>(dat.data()));
    qToLittleEndian<quint32>(1u, reinterpret_cast<uchar*>(dat.data()) + 4);
    qToLittleEndian<quint32>(1u, reinterpret_cast<uchar*>(dat.data()) + 40);
    QVERIFY(write(vita + "/data/NPWR00002_00/TROPUSR.DAT", dat));
    const auto vsets = deckos::trophies::find_sets("vita", tmp.path() + "/vita");
    QCOMPARE(vsets.size(), 1);
    QCOMPARE(vsets.at(0).title, QString("Persona 4 Golden"));
    QCOMPARE(vsets.at(0).trophies.at(0).name, QString("Named"));
    QVERIFY(vsets.at(0).trophies.at(0).unlocked);

    // shadPS4: <user>/home/1000/trophy/NPWR00003_00.xml, icons in <user>/trophy/NPWR00003_00/Icons
    QVERIFY(write(tmp.path() + "/s4/user/home/1000/trophy/NPWR00003_00.xml",
                  "<trophyconf><title-name>Bloodborne</title-name><trophy id=\"0\" ttype=\"P\" unlockstate=\"true\"><name>P</name></trophy></trophyconf>"));
    QVERIFY(write(tmp.path() + "/s4/user/trophy/NPWR00003_00/Icons/TROP000.PNG", "png"));
    const auto s4 = deckos::trophies::find_sets("ps4", tmp.path() + "/s4");
    QCOMPARE(s4.size(), 1);
    QCOMPARE(s4.at(0).commId, QString("NPWR00003_00"));
    QVERIFY(s4.at(0).trophies.at(0).unlocked);
    QVERIFY(s4.at(0).trophies.at(0).icon.endsWith("Icons/TROP000.PNG"));
}

void test_Goldberg::title_ids()
{
    QTemporaryDir tmp;
    QVERIFY(write(tmp.path() + "/Persona.psvita", "PCSE00120\n"));
    QCOMPARE(deckos::trophies::title_id_for(tmp.path() + "/Persona.psvita"), QString("PCSE00120"));
    QVERIFY(write(tmp.path() + "/Demon's Souls [BLUS30443].iso", QByteArray(600, 'x')));
    QCOMPARE(deckos::trophies::title_id_for(tmp.path() + "/Demon's Souls [BLUS30443].iso"), QString("BLUS30443"));
    QDir().mkpath(tmp.path() + "/Folder Game/PS3_GAME/TROPDIR/NPWR09999_00");
    QCOMPARE(deckos::trophies::comm_ids_in(tmp.path() + "/Folder Game"), QStringList { "NPWR09999_00" });
}


QTEST_MAIN(test_Goldberg)
#include "test_Goldberg.moc"
