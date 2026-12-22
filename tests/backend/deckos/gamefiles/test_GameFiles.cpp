// DeckOS
// Tests for deckos::gamefiles: which files and folder Properties › Delete removes for a game.

#include <QtTest/QtTest>

#include "deckos/GameFiles.h"

#include <QDir>
#include <QTemporaryDir>


namespace {
QString write(const QTemporaryDir& dir, const QString& name, const QByteArray& content = QByteArray())
{
    const QString path = dir.filePath(name);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write(content);
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}
} // namespace


class test_GameFiles : public QObject {
    Q_OBJECT

private slots:
    void single_file();
    void cue_tracks();
    void m3u_discs();
    void gdi_tracks();
    void ccd_and_mds();
    void own_folder();
    void protected_folders();
    void titled_folder();
};

void test_GameFiles::single_file()
{
    QTemporaryDir dir;
    const QString rom = write(dir, QStringLiteral("psx/game.chd"));
    QCOMPARE(deckos::gamefiles::related(rom), QStringList { rom });
    QVERIFY(deckos::gamefiles::related(dir.filePath(QStringLiteral("missing.iso"))).isEmpty());
}

void test_GameFiles::cue_tracks()
{
    QTemporaryDir dir;
    const QString t1 = write(dir, QStringLiteral("psx/Game (Track 1).bin"));
    const QString t2 = write(dir, QStringLiteral("psx/game (track 2).BIN"));
    const QString cue = write(dir, QStringLiteral("psx/Game.cue"),
        "FILE \"Game (Track 1).bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n"
        "FILE \"Game (Track 2).bin\" BINARY\r\n  TRACK 02 AUDIO\r\n"
        "FILE \"missing.bin\" BINARY\r\n");
    write(dir, QStringLiteral("psx/Other.bin"));
    // the second track differs in case only (copied from Windows): still found; a missing track is skipped
    // (Windows finds it by the name in the sheet already, so compare without case)
    QCOMPARE(deckos::gamefiles::related(cue).join(QLatin1Char('|')).toLower(),
             (QStringList { cue, t1, t2 }).join(QLatin1Char('|')).toLower());
}

void test_GameFiles::m3u_discs()
{
    QTemporaryDir dir;
    const QString b1 = write(dir, QStringLiteral("psx/Game/Disc 1.bin"));
    const QString c1 = write(dir, QStringLiteral("psx/Game/Disc 1.cue"), "FILE \"Disc 1.bin\" BINARY\n");
    const QString c2 = write(dir, QStringLiteral("psx/Game/Disc 2.chd"));
    const QString m3u = write(dir, QStringLiteral("psx/Game.m3u"), "# discs\nGame/Disc 1.cue\nGame\\Disc 2.chd\n\n");
    QCOMPARE(deckos::gamefiles::related(m3u), (QStringList { m3u, c1, b1, c2 }));
}

void test_GameFiles::gdi_tracks()
{
    QTemporaryDir dir;
    const QString t1 = write(dir, QStringLiteral("dc/Game/track01.bin"));
    const QString t3 = write(dir, QStringLiteral("dc/Game/track 03.raw"));
    const QString gdi = write(dir, QStringLiteral("dc/Game/Game.gdi"),
        "2\n1 0 4 2352 track01.bin 0\n3 45000 4 2352 \"track 03.raw\" 0\n");
    QCOMPARE(deckos::gamefiles::related(gdi), (QStringList { gdi, t1, t3 }));
}

void test_GameFiles::ccd_and_mds()
{
    QTemporaryDir dir;
    const QString img = write(dir, QStringLiteral("ps2/Game.img"));
    const QString sub = write(dir, QStringLiteral("ps2/Game.sub"));
    const QString ccd = write(dir, QStringLiteral("ps2/Game.ccd"));
    QCOMPARE(deckos::gamefiles::related(ccd), (QStringList { ccd, img, sub }));

    const QString mdf = write(dir, QStringLiteral("ps2/Other.mdf"));
    const QString mds = write(dir, QStringLiteral("ps2/Other.mds"));
    QCOMPARE(deckos::gamefiles::related(mds), (QStringList { mds, mdf }));
}

void test_GameFiles::own_folder()
{
    QTemporaryDir dir;
    const QString roms = QDir::cleanPath(dir.path() + QStringLiteral("/a/b/roms"));
    const QString psx = roms + QStringLiteral("/psx");
    const QStringList prot { roms, psx };

    const QString d1 = write(dir, QStringLiteral("a/b/roms/psx/Game/Disc 1.chd"));
    const QString d2 = write(dir, QStringLiteral("a/b/roms/psx/Game/Disc 2.chd"));
    write(dir, QStringLiteral("a/b/roms/psx/Game/Thumbs.db"));
    QCOMPARE(deckos::gamefiles::own_folder({ d1, d2 }, prot), psx + QStringLiteral("/Game"));

    // something else in there: not the game's own
    write(dir, QStringLiteral("a/b/roms/psx/Game/readme.txt"));
    QCOMPARE(deckos::gamefiles::own_folder({ d1, d2 }, prot), QString());

    // a ROM straight in a system folder: never that folder
    const QString loose = write(dir, QStringLiteral("a/b/roms/psx/Loose.chd"));
    QCOMPARE(deckos::gamefiles::own_folder({ loose }, prot), QString());
}

void test_GameFiles::protected_folders()
{
    const QStringList prot { QStringLiteral("/storage/emulated/0/ROMs"), QStringLiteral("/storage/emulated/0/ROMs/psx") };
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/emulated/0/ROMs"), prot));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/emulated/0/roms/PSX"), prot));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/emulated/0"), prot)); // holds them, and too short
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("C:/Users"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("C:/Games"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/1234-ABCD"), {}));
    QVERIFY(!deckos::gamefiles::is_protected(QStringLiteral("/storage/1234-ABCD/Game"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/1234-ABCD/Download"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QDir::homePath(), {}));
    QVERIFY(deckos::gamefiles::is_protected(QDir::homePath() + QStringLiteral("/Downloads"), {}));
    QVERIFY(deckos::gamefiles::is_protected(QStringLiteral("/storage/emulated/0/Download"), {}));
    QVERIFY(!deckos::gamefiles::is_protected(QStringLiteral("C:/Games/Hades"), {}));
    QVERIFY(!deckos::gamefiles::is_protected(QStringLiteral("/storage/emulated/0/ROMs/psx/Game"), prot));
    QVERIFY(!deckos::gamefiles::is_protected(QStringLiteral("C:/Games/Steam/Hades"), prot));
}


void test_GameFiles::titled_folder()
{
    using deckos::gamefiles::is_titled_folder;
    const QString pc = QStringLiteral("/storage/emulated/0/PC");
    QVERIFY(is_titled_folder(pc + QStringLiteral("/Hades"), QStringLiteral("Hades"), {}));
    QVERIFY(is_titled_folder(pc + QStringLiteral("/ELDEN RING"), QStringLiteral("Elden Ring"), { pc + QStringLiteral("/Hades") }));
    // a folder holding every game, linked through the shortcut's path
    QVERIFY(!is_titled_folder(pc + QStringLiteral("/Games"), QStringLiteral("Hades"), {}));
    QVERIFY(!is_titled_folder(pc + QStringLiteral("/Games"), QStringLiteral("Games"), {}));
    // another game's folder is the same one, or inside
    QVERIFY(!is_titled_folder(pc + QStringLiteral("/Hades"), QStringLiteral("Hades"), { pc + QStringLiteral("/hades") }));
    QVERIFY(!is_titled_folder(pc + QStringLiteral("/Hades"), QStringLiteral("Hades"), { pc + QStringLiteral("/Hades/Other") }));
    QVERIFY(is_titled_folder(pc + QStringLiteral("/Hades"), QStringLiteral("Hades"), { pc + QStringLiteral("/Hades II") }));
    // titles with no letters or digits match nothing
    QVERIFY(!is_titled_folder(pc + QStringLiteral("/---"), QStringLiteral("!!!"), {}));
}


QTEST_MAIN(test_GameFiles)
#include "test_GameFiles.moc"
