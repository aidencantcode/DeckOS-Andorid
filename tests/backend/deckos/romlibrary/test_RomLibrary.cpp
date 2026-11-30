// DeckOS
// Tests for the ROM folder scanner and the system catalog (deckos/RomLibrary, deckos/Catalog).

#include <QtTest/QtTest>

#include "Log.h"
#include "deckos/Catalog.h"
#include "deckos/RomLibrary.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>


namespace {
const char CATALOG_JSON[] =
    "{\"systems\": ["
    " {\"id\": \"snes\", \"name\": \"Super Nintendo Entertainment System\", \"shortName\": \"SNES\","
    "  \"folders\": [\"snes\", \"Super Nintendo\"], \"extensions\": [\"sfc\", \"smc\"],"
    "  \"emulators\": [{\"id\": \"snes.ra64.snes9x\", \"name\": \"RetroArch64 Snes9x\", \"package\": \"com.retroarch.aarch64\","
    "   \"isDefault\": true, \"retroArch\": true,"
    "   \"args\": \"-n com.retroarch.aarch64/com.retroarch.browser.retroactivity.RetroActivityFuture --es ROM \\\"{file.path}\\\" --es LIBRETRO \\\"snes9x\\\"\"}]},"
    " {\"id\": \"ps1\", \"name\": \"Sony PlayStation\", \"shortName\": \"PS1\","
    "  \"folders\": [\"psx\", \"PlayStation\"], \"extensions\": [\"cue\", \"bin\", \"chd\", \"m3u\"], \"emulators\": []},"
    " {\"id\": \"gba\", \"name\": \"Game Boy Advance\", \"shortName\": \"GBA\","
    "  \"folders\": [\"gba\", \"Game Boy Advance\"], \"extensions\": [\"gba\"], \"emulators\": []}"
    "]}";

void touch(const QString& path, const QByteArray& content = {})
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

const deckos::ScannedSystem* find(const std::vector<deckos::ScannedSystem>& list, const QString& id)
{
    for (const auto& sys : list)
        if (sys.id == id) return &sys;
    return nullptr;
}

QStringList names(const QStringList& paths)
{
    QStringList out;
    for (const QString& p : paths)
        out << QFileInfo(p).fileName();
    return out;
}
} // namespace


class test_RomLibrary : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void folder_aliases();
    void launch_command_expands_cores();
    void scan_finds_systems_and_games();
    void scan_hides_playlist_and_cue_parts();
    void scan_picked_system_folder();
    void scan_only_some_systems();
    void titles();
    void catalog_merge();
    void catalog_patches_and_types();
    void real_catalog();
    void scan_game_folders();
    void scan_linked_folders();
    void scan_child_system();

private:
    QTemporaryDir m_dir;
    QString m_catalog_path;
};

void test_RomLibrary::initTestCase()
{
    Log::init_qttest();
    QVERIFY(m_dir.isValid());
    m_catalog_path = m_dir.filePath(QStringLiteral("systems.json"));
    touch(m_catalog_path, CATALOG_JSON);
}

void test_RomLibrary::folder_aliases()
{
    const deckos::Catalog catalog(m_catalog_path);
    QCOMPARE(catalog.systems().size(), 3);
    QVERIFY(catalog.byFolderName(QStringLiteral("SNES")));
    QCOMPARE(catalog.byFolderName(QStringLiteral("SNES"))->id, QStringLiteral("snes"));
    QCOMPARE(catalog.byFolderName(QStringLiteral("super nintendo"))->id, QStringLiteral("snes"));
    QCOMPARE(catalog.byFolderName(QStringLiteral("Game-Boy_Advance"))->id, QStringLiteral("gba"));
    QCOMPARE(catalog.byFolderName(QStringLiteral("PS1"))->id, QStringLiteral("ps1")); // short name counts
    QVERIFY(!catalog.byFolderName(QStringLiteral("music")));
}

void test_RomLibrary::launch_command_expands_cores()
{
    const deckos::Catalog catalog(m_catalog_path);
    const deckos::CatalogEmulator* emu = catalog.byId(QStringLiteral("snes"))->emulator(QStringLiteral("snes.ra64.snes9x"));
    QVERIFY(emu);
    const QString cmd = deckos::launch_command(*emu);
    QVERIFY(cmd.startsWith(QStringLiteral("am start -n com.retroarch.aarch64/")));
    QVERIFY(cmd.contains(QStringLiteral("--es LIBRETRO \"/data/data/com.retroarch.aarch64/cores/snes9x_libretro_android.so\"")));
    // the user's own RetroArch config, not a blank default
    QVERIFY(cmd.contains(QStringLiteral("--es CONFIGFILE \"/storage/emulated/0/Android/data/com.retroarch.aarch64/files/retroarch.cfg\"")));
    QVERIFY(cmd.contains(QStringLiteral("--es ROM \"{file.path}\"")));

    deckos::CatalogEmulator standalone;
    standalone.args = QStringLiteral("-n org.ppsspp.ppsspp/.PpssppActivity -d \"{file.uri}\"");
    QCOMPARE(deckos::launch_command(standalone), QStringLiteral("am start -n org.ppsspp.ppsspp/.PpssppActivity -d \"{file.uri}\""));

    // a RetroArch entry that has its CONFIGFILE already keeps it, once
    deckos::CatalogEmulator with_config = *emu;
    with_config.args += QStringLiteral(" -e CONFIGFILE /sdcard/my.cfg");
    QCOMPARE(deckos::launch_command(with_config).count(QStringLiteral("CONFIGFILE")), 1);

    // a placeholder that lost its opening brace in the catalog is repaired
    deckos::CatalogEmulator broken;
    broken.args = QStringLiteral("-n a.b/.C --es ROM \"file.path}\"");
    QCOMPARE(deckos::launch_command(broken), QStringLiteral("am start -n a.b/.C --es ROM \"{file.path}\""));
}

void test_RomLibrary::catalog_merge()
{
    const QString extra = m_dir.filePath(QStringLiteral("extra.json"));
    touch(extra,
        "{\"systems\": ["
        " {\"id\": \"snes\", \"folders\": [\"Super Famicom\"], \"gameFolders\": [\"GAME/x.bin\"],"
        "  \"emulators\": [{\"id\": \"snes.new\", \"name\": \"New\", \"package\": \"a.b\", \"isDefault\": true, \"args\": \"-n a.b/.C\"}]},"
        " {\"id\": \"ps4\", \"name\": \"Sony PlayStation 4\", \"shortName\": \"PS4\", \"folders\": [\"ps4\"],"
        "  \"extensions\": [], \"gameFolders\": [\"eboot.bin\"], \"emulators\": []}"
        "]}");
    deckos::Catalog catalog(m_catalog_path);
    catalog.merge(extra);
    QCOMPARE(catalog.systems().size(), 4);
    const deckos::CatalogSystem* snes = catalog.byId(QStringLiteral("snes"));
    QCOMPARE(snes->name, QStringLiteral("Super Nintendo Entertainment System")); // name kept
    QCOMPARE(catalog.byFolderName(QStringLiteral("super famicom"))->id, QStringLiteral("snes"));
    QCOMPARE(snes->gameFolders, QStringList { QStringLiteral("GAME/x.bin") });
    QCOMPARE(snes->emulators.size(), 2);
    QCOMPARE(snes->emulators.first().id, QStringLiteral("snes.new")); // the new default comes first
    QVERIFY(!snes->emulator(QStringLiteral("snes.ra64.snes9x"))->isDefault);
    QCOMPARE(catalog.byFolderName(QStringLiteral("PS4"))->id, QStringLiteral("ps4"));
}

void test_RomLibrary::catalog_patches_and_types()
{
    const QString extra = m_dir.filePath(QStringLiteral("patches.json"));
    touch(extra,
        "{\"systems\": ["
        " {\"id\": \"snes\", \"remove\": [\"snes.gone\"], \"emulators\": ["
        "  {\"id\": \"snes.ra64.snes9x\", \"name\": \"Snes9x\", \"recommended\": true, \"note\": \"Fast\", \"extensions\": [\"SFC\"]},"
        "  {\"id\": \"snes.unknown\", \"name\": \"Not added\"},"
        "  {\"id\": \"snes.spoof\", \"name\": \"Spoofed\", \"package\": \"com.ludashi.benchmark\", \"args\": \"-n x/.Y\"},"
        "  {\"id\": \"snes.gone\", \"name\": \"Gone\", \"package\": \"g.o\", \"args\": \"-n g.o/.N\"}"
        " ]}"
        "]}");
    deckos::Catalog catalog(m_catalog_path);
    catalog.merge(extra);
    const deckos::CatalogSystem* snes = catalog.byId(QStringLiteral("snes"));
    QVERIFY(snes);
    // a patch (no "args") relabels and keeps the command; an unknown id isn't added by one
    const deckos::CatalogEmulator* ra = snes->emulator(QStringLiteral("snes.ra64.snes9x"));
    QVERIFY(ra);
    QCOMPARE(ra->name, QStringLiteral("Snes9x"));
    QVERIFY(ra->recommended);
    QCOMPARE(ra->note, QStringLiteral("Fast"));
    QVERIFY(ra->args.contains(QStringLiteral("snes9x")));
    QVERIFY(ra->isDefault);
    QVERIFY(!snes->emulator(QStringLiteral("snes.unknown")));
    // "remove" runs before the new entries: an id both removed and added stays added
    QVERIFY(snes->emulator(QStringLiteral("snes.gone")));
    // a build under a benchmark's package name is a variant
    QVERIFY(snes->emulator(QStringLiteral("snes.spoof"))->variant);
    QVERIFY(!ra->variant);
    // file types: lower case; no list = everything; no type (a game folder) = taken
    QCOMPARE(ra->extensions, QStringList { QStringLiteral("sfc") });
    QVERIFY(ra->takes(QStringLiteral("sfc")));
    QVERIFY(!ra->takes(QStringLiteral("smc")));
    QVERIFY(ra->takes(QString()));
    QVERIFY(snes->emulator(QStringLiteral("snes.spoof"))->takes(QStringLiteral("smc")));

    const QString removal = m_dir.filePath(QStringLiteral("removal.json"));
    touch(removal, "{\"systems\": [{\"id\": \"snes\", \"remove\": [\"snes.spoof\"]}]}");
    catalog.merge(removal);
    QVERIFY(!catalog.byId(QStringLiteral("snes"))->emulator(QStringLiteral("snes.spoof")));
}

// the catalogs that ship: every emulator can be started, ids are unique, and the hand-written fixes hold
void test_RomLibrary::real_catalog()
{
    const QString dir = QFileInfo(QStringLiteral(__FILE__)).absolutePath() + QStringLiteral("/../../../../src/backend/deckos/catalog/");
    if (!QFileInfo::exists(dir + QStringLiteral("systems.json")))
        QSKIP("the source tree's catalog isn't next to this build");
    deckos::Catalog catalog(dir + QStringLiteral("systems.json"));
    const int generated = catalog.systems().size();
    catalog.merge(dir + QStringLiteral("deckos-systems.json"));
    QVERIFY(catalog.systems().size() > generated); // ps4, ps5, switch2

    for (const deckos::CatalogSystem& sys : catalog.systems()) {
        QSet<QString> ids;
        for (const deckos::CatalogEmulator& emu : sys.emulators) {
            QVERIFY2(!ids.contains(emu.id), qPrintable(emu.id + QStringLiteral(" twice")));
            ids.insert(emu.id);
            QVERIFY2(!emu.package.isEmpty(), qPrintable(emu.id));
            QVERIFY2(emu.args.contains(QStringLiteral("-n ")), qPrintable(emu.id));
            for (const QString& ext : emu.extensions)
                QVERIFY2(sys.extensions.contains(ext), qPrintable(emu.id + QStringLiteral(" takes .") + ext));
        }
    }
    const deckos::CatalogSystem* sw2 = catalog.byFolderName(QStringLiteral("Nintendo Switch 2"));
    QVERIFY(sw2);
    QCOMPARE(sw2->id, QStringLiteral("switch2"));
    QCOMPARE(catalog.byFolderName(QStringLiteral("switch"))->id, QStringLiteral("switch"));
    QVERIFY(!catalog.byId(QStringLiteral("ps3"))->emulator(QStringLiteral("ps3.com.armsx3.pkg")));
    QVERIFY(!catalog.byId(QStringLiteral("xbox360"))->emulator(QStringLiteral("xbox360.emu.x360.mobile")));
    QCOMPARE(catalog.byId(QStringLiteral("xbox360"))->emulator(QStringLiteral("xbox360.x360mobile"))->package, QStringLiteral("emu.x360mobile.com"));
    const deckos::CatalogSystem* windows = catalog.byId(QStringLiteral("windows"));
    QVERIFY(windows->emulator(QStringLiteral("windows.gamenative"))->takes(QStringLiteral("steam")));
    QVERIFY(!windows->emulator(QStringLiteral("windows.winlator.ludashi"))->takes(QStringLiteral("steam")));
    QVERIFY(windows->emulator(QStringLiteral("windows.gamehub.ludashi"))->variant);
    QCOMPARE(catalog.byFolderName(QStringLiteral("steam"))->id, QStringLiteral("windows"));
}

void test_RomLibrary::scan_game_folders()
{
    const QString extra = m_dir.filePath(QStringLiteral("folders.json"));
    touch(extra,
        "{\"systems\": [{\"id\": \"ps3\", \"name\": \"Sony PlayStation 3\", \"shortName\": \"PS3\", \"folders\": [\"ps3\"],"
        "  \"extensions\": [\"iso\"], \"gameFolders\": [\"PS3_GAME/USRDIR/EBOOT.BIN\"], \"emulators\": []}]}");
    deckos::Catalog catalog(m_catalog_path);
    catalog.merge(extra);

    QTemporaryDir roms;
    touch(roms.filePath(QStringLiteral("ps3/Demon's Souls [BLUS30443]/PS3_GAME/USRDIR/EBOOT.BIN")));
    touch(roms.filePath(QStringLiteral("ps3/Demon's Souls [BLUS30443]/PS3_GAME/USRDIR/data.iso"))); // inside a game: not a game
    touch(roms.filePath(QStringLiteral("ps3/Region/Ratchet v1.02 (USA)/PS3_GAME/USRDIR/EBOOT.BIN")));
    touch(roms.filePath(QStringLiteral("ps3/Loose Game.iso")));
    touch(roms.filePath(QStringLiteral("ps3/Not A Game/readme.txt")));

    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, {}, {});
    const deckos::ScannedSystem* ps3 = find(result, QStringLiteral("ps3"));
    QVERIFY(ps3);
    QCOMPARE(names(ps3->files), (QStringList {
        QStringLiteral("Demon's Souls [BLUS30443]"), QStringLiteral("Loose Game.iso"), QStringLiteral("Ratchet v1.02 (USA)") }));
    QCOMPARE(ps3->folderGames.size(), 2);
    QCOMPARE(deckos::game_titles(ps3->files, ps3->folderGames), (QStringList {
        QStringLiteral("Demon's Souls"), QStringLiteral("Loose Game"), QStringLiteral("Ratchet v1.02") }));
}

void test_RomLibrary::scan_linked_folders()
{
    // several folders picked for one system; "-" (no folder) is skipped; the folder found by name isn't read
    QTemporaryDir roms, card, internal;
    touch(roms.filePath(QStringLiteral("snes/By Name.sfc")));
    touch(card.filePath(QStringLiteral("A (USA).sfc")));
    touch(internal.filePath(QStringLiteral("more/B (USA).sfc")));
    const deckos::Catalog catalog(m_catalog_path);
    std::map<QString, QStringList> links;
    links[QStringLiteral("snes")] = QStringList { QStringLiteral("-"), card.path(), internal.path() };
    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, {}, links);
    const deckos::ScannedSystem* snes = find(result, QStringLiteral("snes"));
    QVERIFY(snes);
    QStringList found = names(snes->files);
    found.sort();
    QCOMPARE(found, (QStringList { QStringLiteral("A (USA).sfc"), QStringLiteral("B (USA).sfc") }));
}

void test_RomLibrary::scan_child_system()
{
    // a child system (no folder names of its own) reads only its picked folder; its parent keeps its own
    const QString extra = m_dir.filePath(QStringLiteral("child.json"));
    touch(extra,
        "{\"systems\": [{\"id\": \"child-snes-hacks\", \"name\": \"Hacks\", \"shortName\": \"Hacks\", \"parent\": \"snes\","
        "  \"folders\": [], \"extensions\": [\"sfc\"], \"emulators\": []}]}");
    deckos::Catalog catalog(m_catalog_path);
    catalog.merge(extra);
    QTemporaryDir roms, hacks;
    touch(roms.filePath(QStringLiteral("snes/Real.sfc")));
    touch(hacks.filePath(QStringLiteral("Hack.sfc")));
    std::map<QString, QStringList> links;
    links[QStringLiteral("child-snes-hacks")] = QStringList { hacks.path() };
    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, {}, links);
    const deckos::ScannedSystem* snes = find(result, QStringLiteral("snes"));
    const deckos::ScannedSystem* child = find(result, QStringLiteral("child-snes-hacks"));
    QVERIFY(snes);
    QVERIFY(child);
    QCOMPARE(names(snes->files), QStringList { QStringLiteral("Real.sfc") });
    QCOMPARE(names(child->files), QStringList { QStringLiteral("Hack.sfc") });
}

void test_RomLibrary::scan_finds_systems_and_games()
{
    QTemporaryDir roms;
    touch(roms.filePath(QStringLiteral("snes/Chrono Trigger (USA).sfc")));
    touch(roms.filePath(QStringLiteral("snes/Super Mario World (USA).smc")));
    touch(roms.filePath(QStringLiteral("snes/readme.txt")));                 // wrong extension
    touch(roms.filePath(QStringLiteral("snes/media/boxart.sfc")));           // artwork folder
    touch(roms.filePath(QStringLiteral("snes/.hidden.sfc")));                // hidden file
    touch(roms.filePath(QStringLiteral("snes/RPGs/Earthbound (USA).sfc")));  // subfolder
    touch(roms.filePath(QStringLiteral("Game Boy Advance/Metroid Fusion (USA).gba")));
    touch(roms.filePath(QStringLiteral("unknown/whatever.sfc")));            // not a system folder

    const deckos::Catalog catalog(m_catalog_path);
    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, {});
    QCOMPARE(static_cast<int>(result.size()), 2);

    const deckos::ScannedSystem* snes = find(result, QStringLiteral("snes"));
    QVERIFY(snes);
    QCOMPARE(names(snes->files), (QStringList {
        QStringLiteral("Chrono Trigger (USA).sfc"),
        QStringLiteral("Earthbound (USA).sfc"),
        QStringLiteral("Super Mario World (USA).smc"),
    }));
    const deckos::ScannedSystem* gba = find(result, QStringLiteral("gba"));
    QVERIFY(gba);
    QCOMPARE(gba->files.size(), 1);
}

void test_RomLibrary::scan_hides_playlist_and_cue_parts()
{
    QTemporaryDir roms;
    touch(roms.filePath(QStringLiteral("psx/FF7 (Disc 1).cue")), "FILE \"FF7 (Disc 1).bin\" BINARY\n  TRACK 01 MODE2/2352\n");
    touch(roms.filePath(QStringLiteral("psx/FF7 (Disc 1).bin")));
    touch(roms.filePath(QStringLiteral("psx/FF7 (Disc 2).cue")), "FILE \"FF7 (Disc 2).bin\" BINARY\n");
    touch(roms.filePath(QStringLiteral("psx/FF7 (Disc 2).bin")));
    touch(roms.filePath(QStringLiteral("psx/FF7.m3u")), "FF7 (Disc 1).cue\n# comment\nFF7 (Disc 2).cue\n");
    touch(roms.filePath(QStringLiteral("psx/Crash.cue")), "FILE \"Crash.bin\" BINARY\n");
    touch(roms.filePath(QStringLiteral("psx/Crash.bin")));

    const deckos::Catalog catalog(m_catalog_path);
    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, {});
    const deckos::ScannedSystem* ps1 = find(result, QStringLiteral("ps1"));
    QVERIFY(ps1);
    QCOMPARE(names(ps1->files), (QStringList { QStringLiteral("Crash.cue"), QStringLiteral("FF7.m3u") }));
}

void test_RomLibrary::scan_picked_system_folder()
{
    // the user picked ".../ROMs/snes" itself instead of ".../ROMs"
    QTemporaryDir roms;
    touch(roms.filePath(QStringLiteral("snes/Game (USA).sfc")));
    const deckos::Catalog catalog(m_catalog_path);
    const auto result = deckos::scan_rom_folders(catalog, { roms.filePath(QStringLiteral("snes")) }, {});
    QCOMPARE(static_cast<int>(result.size()), 1);
    QCOMPARE(result.front().id, QStringLiteral("snes"));
    QCOMPARE(result.front().files.size(), 1);
}

void test_RomLibrary::scan_only_some_systems()
{
    QTemporaryDir roms;
    touch(roms.filePath(QStringLiteral("snes/A.sfc")));
    touch(roms.filePath(QStringLiteral("gba/B.gba")));
    const deckos::Catalog catalog(m_catalog_path);
    const auto result = deckos::scan_rom_folders(catalog, { roms.path() }, { QStringLiteral("gba") });
    QCOMPARE(static_cast<int>(result.size()), 1);
    QCOMPARE(result.front().id, QStringLiteral("gba"));
}

void test_RomLibrary::titles()
{
    const QStringList titles = deckos::game_titles({
        QStringLiteral("/r/Chrono Trigger (USA) [!].sfc"),
        QStringLiteral("/r/Legend of Zelda, The - A Link to the Past (USA).sfc"),
        QStringLiteral("/r/Tetris (USA).gb"),
        QStringLiteral("/r/Tetris (Europe).gb"),
        QStringLiteral("/r/(Hack) .sfc"),
    });
    QCOMPARE(titles.at(0), QStringLiteral("Chrono Trigger"));
    QCOMPARE(titles.at(1), QStringLiteral("The Legend of Zelda - A Link to the Past"));
    QCOMPARE(titles.at(2), QStringLiteral("Tetris (USA)"));    // same clean name twice: tags stay
    QCOMPARE(titles.at(3), QStringLiteral("Tetris (Europe)"));
    QCOMPARE(titles.at(4), QStringLiteral("(Hack) "));          // nothing left after cleaning: file name
}


QTEST_MAIN(test_RomLibrary)
#include "test_RomLibrary.moc"
