#include "engines/mugen/MugenRunPlan.h"

#include "core/debug/ProcessMemory.h"
#include "core/project/Project.h"
#include "engines/mugen/MugenEngine.h"
#include "engines/mugen/MugenInstall.h"
#include "engines/mugen/MugenRunCheck.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

void writeFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray readAll(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

const QByteArray Character = "[Info]\nname = \"x\"\n[Files]\ncns = x.cns\nsprite = x.sff\n";
const QByteArray Stage = "[Info]\nname = \"s\"\n[BGdef]\nspr = s.sff\n";

QStringList picksOf(const RunPlan& plan)
{
    QStringList out;
    for (const RunPlayer& player : plan.players)
        out << QStringLiteral("%1:%2:%3").arg(player.number).arg(player.name).arg(player.found ? "found" : "pick");
    return out;
}

QStringList problemsOf(const Project& project, const RunCopy& copy, const QString& executable)
{
    return runProblems(project, copy, executable, engineKindOf(executable));
}

} // namespace

class MugenRunPlanTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_engine.isValid());
        m_exe = m_engine.filePath(QStringLiteral("mugen.exe"));
        writeFile(m_exe, "");
        writeFile(m_engine.filePath(QStringLiteral("chars/kfm/kfm.def")), Character);
        writeFile(m_engine.filePath(QStringLiteral("chars/kfm/kfm720.def")), Character);
        writeFile(m_engine.filePath(QStringLiteral("chars/kfm/intro.def")), "[SceneDef]\nspr = intro.sff\n");
        writeFile(m_engine.filePath(QStringLiteral("chars/Goku/Goku.def")), Character);
        writeFile(m_engine.filePath(QStringLiteral("chars/ofs_3/ofs_3.def")), Character); // another run's copy
        writeFile(m_engine.filePath(QStringLiteral("chars/empty/readme.txt")), "");
        writeFile(m_engine.filePath(QStringLiteral("stages/ofs_0.def")), "[Info]\nname = \"s\"\n");
    }

    void characters()
    {
        QCOMPARE(engineCharacters(m_engine.path()),
                 (QStringList{QStringLiteral("Goku"), QStringLiteral("kfm"), QStringLiteral("kfm/kfm720.def")}));
        QVERIFY(hasCharacter(m_engine.path(), QStringLiteral("kfm")));
        QVERIFY(hasCharacter(m_engine.path(), QStringLiteral("KFM"))); // letter case doesn't matter, also on Linux
        QVERIFY(hasCharacter(m_engine.path(), QStringLiteral("kfm/kfm720.def")));
        QVERIFY(hasCharacter(m_engine.path(), QStringLiteral("chars/kfm/kfm.def")));
        QVERIFY(!hasCharacter(m_engine.path(), QStringLiteral("ofs_0")));
        QVERIFY(!hasCharacter(m_engine.path(), QStringLiteral("empty")));
        QVERIFY(!hasCharacter(m_engine.path(), QString()));
    }

    void stageInCharacterSlots()
    {
        const RunPlan plan =
            planRunArguments(QStringLiteral("stage"), QStringLiteral("ofs_0"), m_exe, QStringLiteral("%0 %0"));
        QCOMPARE(plan.arguments, (QStringList{QString(), QString(), QStringLiteral("-s"), QStringLiteral("ofs_0")}));
        QCOMPARE(picksOf(plan), (QStringList{"1::pick", "2::pick"}));
        QVERIFY(plan.needsPlayers());
        QCOMPARE(plan.characters.size(), 3);
    }

    void stageCases_data()
    {
        QTest::addColumn<QString>("parameters");
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QStringList>("players");
        QTest::newRow("the stage preset")
            << "kfm kfm -s %0" << QStringList{"kfm", "kfm", "-s", "ofs_0"} << QStringList{"1:kfm:found", "2:kfm:found"};
        QTest::newRow("a missing opponent") << "kfm nobody -s %0" << QStringList{"kfm", "nobody", "-s", "ofs_0"}
                                            << QStringList{"1:kfm:found", "2:nobody:pick"};
        QTest::newRow("char vs kfm") << "%0 kfm" << QStringList{"", "kfm", "-s", "ofs_0"}
                                     << QStringList{"1::pick", "2:kfm:found"};
        QTest::newRow("no players") << "-s %0" << QStringList{"", "", "-s", "ofs_0"}
                                    << QStringList{"1::pick", "2::pick"};
        QTest::newRow("one player") << "Goku -p1.ai 1" << QStringList{"Goku", "", "-p1.ai", "1", "-s", "ofs_0"}
                                    << QStringList{"1:Goku:found", "2::pick"};
        QTest::newRow("Ikemen GO style") << "-p1 %0 -p2 kfm" << QStringList{"-p1", "", "-p2", "kfm", "-s", "ofs_0"}
                                         << QStringList{"1::pick", "2:kfm:found"};
        QTest::newRow("a motif slot") << "kfm kfm -r %0" << QStringList{"kfm", "kfm", "-s", "ofs_0"}
                                      << QStringList{"1:kfm:found", "2:kfm:found"};
        QTest::newRow("flags keep their place")
            << "-windowed %0 %0 -rounds 1" << QStringList{"-windowed", "", "", "-rounds", "1", "-s", "ofs_0"}
            << QStringList{"1::pick", "2::pick"};
        QTest::newRow("an Ikemen GO flag")
            << "-togglelifebars %0 %0" << QStringList{"-togglelifebars", "", "", "-s", "ofs_0"}
            << QStringList{"1::pick", "2::pick"};
        QTest::newRow("a -s on its own") << "kfm kfm -s" << QStringList{"kfm", "kfm", "-s", "ofs_0"}
                                         << QStringList{"1:kfm:found", "2:kfm:found"};
        QTest::newRow("a -p1 on its own")
            << "kfm -p1" << QStringList{"kfm", "", "-s", "ofs_0"} << QStringList{"1:kfm:found", "2::pick"};
    }

    void stageCases()
    {
        QFETCH(QString, parameters);
        QFETCH(QStringList, arguments);
        QFETCH(QStringList, players);
        const RunPlan plan = planRunArguments(QStringLiteral("stage"), QStringLiteral("ofs_0"), m_exe, parameters);
        QCOMPARE(plan.arguments, arguments);
        QCOMPARE(picksOf(plan), players);
    }

    void ikemenStage()
    {
        const QString ikemen = m_engine.filePath(QStringLiteral("Ikemen_GO.exe"));
        const RunPlan plan =
            planRunArguments(QStringLiteral("stage"), QStringLiteral("ofs_0"), ikemen, QStringLiteral("-s %0"));
        QCOMPARE(plan.arguments, (QStringList{"-s", "ofs_0", "-p1", "", "-p2", ""}));
    }

    void characterCases_data()
    {
        QTest::addColumn<QString>("parameters");
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QStringList>("players");
        QTest::newRow("char vs kfm") << "%0 kfm" << QStringList{"ofs_3", "kfm"}
                                     << QStringList{"1:ofs_3:found", "2:kfm:found"};
        QTest::newRow("a missing opponent")
            << "%0 nobody" << QStringList{"ofs_3", "nobody"} << QStringList{"1:ofs_3:found", "2:nobody:pick"};
        QTest::newRow("the stage preset")
            << "kfm kfm -s %0" << QStringList{"ofs_3", "kfm"} << QStringList{"1:ofs_3:found", "2:kfm:found"};
        QTest::newRow("only the project") << "%0" << QStringList{"ofs_3"} << QStringList{"1:ofs_3:found"};
        QTest::newRow("no player") << "-rounds 1" << QStringList{"ofs_3", "-rounds", "1"}
                                   << QStringList{"1:ofs_3:found"};
        // The stage and screenpack options both named the project: both go, one after the other.
        QTest::newRow("both options") << "-s %0 -r %0" << QStringList{"ofs_3"} << QStringList{"1:ofs_3:found"};
        QTest::newRow("both options and players")
            << "%0 kfm -s %0 -r %0" << QStringList{"ofs_3", "kfm"} << QStringList{"1:ofs_3:found", "2:kfm:found"};
        // Player 1 is the lowest number, wherever it is on the line.
        QTest::newRow("players out of order") << "-p2 kfm -p1 Goku" << QStringList{"-p2", "kfm", "-p1", "ofs_3"}
                                              << QStringList{"1:ofs_3:found", "2:kfm:found"};
    }

    void characterCases()
    {
        QFETCH(QString, parameters);
        QFETCH(QStringList, arguments);
        QFETCH(QStringList, players);
        const RunPlan plan = planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_3"), m_exe, parameters);
        QCOMPARE(plan.arguments, arguments);
        QCOMPARE(picksOf(plan), players);
    }

    void motif()
    {
        RunPlan plan =
            planRunArguments(QStringLiteral("motif"), QStringLiteral("ofs_0"), m_exe, QStringLiteral("-r %0"));
        QCOMPARE(plan.arguments, (QStringList{"-r", "ofs_0"}));
        QVERIFY(plan.players.isEmpty());
        plan = planRunArguments(QStringLiteral("motif"), QStringLiteral("ofs_0"), m_exe, QStringLiteral("%0 kfm"));
        QCOMPARE(plan.arguments, (QStringList{"", "kfm", "-r", "ofs_0"}));
        QCOMPARE(picksOf(plan), (QStringList{"1::pick", "2:kfm:found"}));
    }

    void problems()
    {
        QTemporaryDir engine;
        const QString exe = engine.filePath(QStringLiteral("mugen.exe"));
        writeFile(exe, "");
        writeFile(engine.filePath(QStringLiteral("data/common1.cns")), "");
        writeFile(engine.filePath(QStringLiteral("chars/hero/hero.def")),
                  "[Info]\nname = \"Hero\"\nmugenversion = 1.0\n[Files]\ncns = hero.cns\nstcommon = common1.cns\n"
                  "sprite = hero.sff\nanim = hero.air\n");
        writeFile(engine.filePath(QStringLiteral("chars/hero/hero.cns")), "[Data]\nlife = 1000\n");
        writeFile(engine.filePath(QStringLiteral("chars/hero/hero.air")), "[Begin Action 0]\n0,0, 0,0, -1\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> hero(
            mugen.openProject(engine.filePath(QStringLiteral("chars/hero/hero.def")), &error));
        QVERIFY2(hero, qPrintable(error));
        RunCopy inPlace;
        inPlace.name = QStringLiteral("hero");
        inPlace.inPlace = true;
        // The sprite file is missing. The common states come from the data folder.
        QStringList found = problemsOf(*hero, inPlace, exe);
        QCOMPARE(found.size(), 1);
        QVERIFY2(found.first().startsWith(QStringLiteral("sprite = hero.sff")), qPrintable(found.first()));
        writeFile(engine.filePath(QStringLiteral("chars/hero/hero.sff")), "");
        QVERIFY(problemsOf(*hero, inPlace, exe).isEmpty());

        // WinMUGEN, known by the library it loads, is older than a character for 1.0.
        Debug::setImportReader([exe](const QString& path) {
            return QFileInfo(path) == QFileInfo(exe) ? QStringList{QStringLiteral("alleg40.dll")} : QStringList();
        });
        found = problemsOf(*hero, inPlace, exe);
        Debug::setImportReader({});
        QCOMPARE(found.size(), 1);
        QVERIFY2(found.first().contains(QStringLiteral("WinMUGEN")), qPrintable(found.first()));

        // A character for Ikemen GO in M.U.G.E.N, and the same in Ikemen GO, which reads its common1.cns.zss.
        writeFile(engine.filePath(QStringLiteral("chars/ik/ik.def")),
                  "[Info]\nname = \"Ik\"\nikemenversion = 1.0\n[Files]\ncns = ik.cns\nstcommon = common2.cns\n");
        writeFile(engine.filePath(QStringLiteral("chars/ik/ik.cns")), "[Data]\nlife = 1000\n");
        writeFile(engine.filePath(QStringLiteral("data/common2.cns.zss")), "");
        std::unique_ptr<Project> ik(mugen.openProject(engine.filePath(QStringLiteral("chars/ik/ik.def")), &error));
        QVERIFY2(ik, qPrintable(error));
        found = problemsOf(*ik, inPlace, exe);
        QVERIFY2(found.size() == 2, qPrintable(found.join('\n')));
        QVERIFY(found.first().contains(QStringLiteral("made for Ikemen GO")));
        const QString ikemen = engine.filePath(QStringLiteral("Ikemen_GO.exe"));
        writeFile(ikemen, "");
        QVERIFY2(problemsOf(*ik, inPlace, ikemen).isEmpty(), qPrintable(problemsOf(*ik, inPlace, ikemen).join('\n')));

        // A stage's sprite file, from the engine folder.
        writeFile(engine.filePath(QStringLiteral("stages/ball.def")),
                  "[Info]\nname = \"Ball\"\n[StageInfo]\nzoffset = 200\n[BGdef]\nspr = stages/ball.sff\n");
        std::unique_ptr<Project> ball(mugen.openProject(engine.filePath(QStringLiteral("stages/ball.def")), &error));
        QVERIFY2(ball, qPrintable(error));
        found = problemsOf(*ball, inPlace, exe);
        QCOMPARE(found.size(), 1);
        QVERIFY2(found.first().startsWith(QStringLiteral("spr = stages/ball.sff")), qPrintable(found.first()));
        writeFile(engine.filePath(QStringLiteral("stages/ball.sff")), "");
        QVERIFY(problemsOf(*ball, inPlace, exe).isEmpty());
    }

    // M.U.G.E.N 1.0 and 1.1 are told apart by the version their program carries.
    void engineVersions()
    {
        QTemporaryDir engine;
        auto utf16 = [](const char* text) -> QByteArray {
            QByteArray out;
            for (; *text; ++text)
                out += QByteArray(1, *text) + '\0';
            return out + QByteArray(2, '\0');
        };
        auto version = [](quint16 major, quint16 minor) -> QByteArray {
            QByteArray out;
            const quint32 value = quint32(major) << 16 | minor;
            for (int shift = 0; shift < 32; shift += 8)
                out += char((value >> shift) & 0xff);
            return out;
        };
        const QByteArray signature("\xbd\x04\xef\xfe", 4);
        // A version resource like the ones of M.U.G.E.N and Ikemen GO. A stray signature before it doesn't count.
        auto program = [&](const char* name, quint16 major, quint16 minor, const char* company) -> QString {
            QByteArray block(6, '\0');
            block += utf16("VS_VERSION_INFO") + QByteArray(2, '\0');
            block += signature + QByteArray("\x00\x00\x01\x00", 4) + version(major, minor) + QByteArray(40, '\0');
            block += utf16("CompanyName") + utf16(company);
            block[0] = char(block.size() & 0xff);
            block[1] = char(block.size() >> 8);
            const QByteArray bytes = QByteArray(64, '\0') + signature + QByteArray(4, '\0') + version(5, 0) +
                                     QByteArray(64, '\0') + block + QByteArray(64, '\0');
            const QString path = engine.filePath(QLatin1String(name));
            writeFile(path, bytes);
            return path;
        };
        const QString old = program("one/mugen.exe", 1, 0, "Elecbyte");
        const QString newer = program("two/mugen.exe", 1, 1, "Elecbyte");
        QCOMPARE(engineKindOf(old), EngineKind::Mugen10);
        QCOMPARE(engineKindOf(newer), EngineKind::Mugen11);
        QCOMPARE(engineKindOf(engine.filePath("one/Ikemen_GO.exe")), EngineKind::Ikemen);
        // Ikemen GO 1.0 carries 1.0 too. Renamed, it is known by what its program says or by its scripts folder.
        QCOMPARE(engineKindOf(program("three/game.exe", 1, 0, "Ikemen GO")), EngineKind::Ikemen);
        QCOMPARE(engineKindOf(program("four/game.exe", 1, 0, "Someone")), EngineKind::Mugen);
        writeFile(engine.filePath("five/external/script/main.lua"), "");
        QCOMPARE(engineKindOf(program("five/game.exe", 1, 0, "Elecbyte")), EngineKind::Ikemen);

        writeFile(engine.filePath("one/chars/new/new.def"),
                  "[Info]\nname = \"New\"\nmugenversion = 1.1\n[Files]\ncns = new.cns\n");
        writeFile(engine.filePath("one/chars/new/new.cns"), "[Data]\nlife = 1000\n");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> character(mugen.openProject(engine.filePath("one/chars/new/new.def"), &error));
        QVERIFY2(character, qPrintable(error));
        RunCopy inPlace;
        inPlace.name = QStringLiteral("new");
        inPlace.inPlace = true;
        QStringList found = problemsOf(*character, inPlace, old);
        QCOMPARE(found.size(), 1);
        QVERIFY2(found.first().contains(QStringLiteral("this engine is 1.0")), qPrintable(found.first()));
        QVERIFY(problemsOf(*character, inPlace, newer).isEmpty());
    }

    void screenpackAndOpponents()
    {
        QTemporaryDir engine;
        const QString exe = engine.filePath(QStringLiteral("mugen.exe"));
        writeFile(exe, "");
        writeFile(engine.filePath("data/pack/system.def"), "[Files]\nspr = system.sff\nsnd = system.snd\n"
                                                           "fight = fight.def\nfont1 = f-4x6.fnt\nfont2 = gone.fnt\n"
                                                           "[Title Info]\n");
        writeFile(engine.filePath("data/pack/system.sff"), "");
        writeFile(engine.filePath("data/system.snd"), "");
        writeFile(engine.filePath("data/pack/fight.def"), "[Files]\nsff = fight.sff\n");
        writeFile(engine.filePath("font/f-4x6.fnt"), "");
        MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> pack(mugen.openProject(engine.filePath("data/pack/system.def"), &error));
        QVERIFY2(pack, qPrintable(error));
        RunCopy inPlace;
        inPlace.name = QStringLiteral("pack");
        inPlace.inPlace = true;
        QStringList found = problemsOf(*pack, inPlace, exe);
        QVERIFY2(found.size() == 2 && found.at(0).startsWith(QStringLiteral("font2 = gone.fnt")) &&
                     found.at(1).startsWith(QStringLiteral("sff = fight.sff in [Files] of fight.def")),
                 qPrintable(found.join('\n')));
        writeFile(engine.filePath("data/pack/fight.sff"), "");
        writeFile(engine.filePath("data/pack/system.def"), "[Files]\nspr = system.sff\nsnd = system.snd\n"
                                                           "fight = fight.def\nfont0 = f-4x6.fnt\n[Title Info]\n");
        pack.reset(mugen.openProject(engine.filePath("data/pack/system.def"), &error));
        QVERIFY2(pack, qPrintable(error));
        found = problemsOf(*pack, inPlace, exe);
        QVERIFY2(found.isEmpty(), qPrintable(found.join('\n')));

        writeFile(engine.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\nsprite = kfm.sff\n");
        writeFile(engine.filePath("chars/kfm/kfm.cns"), "");
        const RunPlan plan =
            planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_0"), exe, QStringLiteral("ofs_0 kfm"));
        found = opponentProblems(plan, QStringLiteral("ofs_0"), exe, engineKindOf(exe));
        QCOMPARE(found, QStringList{QStringLiteral("kfm, player 2: sprite = kfm.sff in [Files] isn't there.")});

        // A file name written in UTF-8 is read as UTF-8.
        const QByteArray name("\xe5\x8a\x9f\xe5\xa4\xab.sff");
        writeFile(engine.filePath("chars/kung/kung.def"), "[Files]\ncns = kung.cns\nsprite = " + name + "\n");
        writeFile(engine.filePath("chars/kung/kung.cns"), "");
        writeFile(engine.filePath("chars/kung/") + QString::fromUtf8(name), "");
        const RunPlan kung =
            planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_0"), exe, QStringLiteral("ofs_0 kung"));
        found = opponentProblems(kung, QStringLiteral("ofs_0"), exe, engineKindOf(exe));
        QVERIFY2(found.isEmpty(), qPrintable(found.join('\n')));
    }

    // The next start removes a stopped program's copies, but only unchanged files inside the copy's engine folder.
    void leftoverCopies()
    {
        QTemporaryDir user;
        QTemporaryDir engine;
        const QString kept = engine.filePath(QStringLiteral("chars/ofs_0/ofs_0.def"));
        writeFile(kept, "");
        RunCopy copy;
        copy.name = QStringLiteral("ofs_0");
        copy.root = engine.path();
        copy.files << kept;
        copy.folders << engine.filePath(QStringLiteral("chars/ofs_0"));
        copy.remember(user.path());
        const QString record = user.filePath(QStringLiteral("run-copies.txt"));
        QVERIFY(QFileInfo::exists(record));

        auto entry = [&engine](qint64 pid, const QString& path, qint64 time) {
            const QJsonObject file{{"path", path}, {"size", QFileInfo(path).size()}, {"time", time}};
            return QJsonDocument(QJsonObject{{"pid", pid},
                                             {"root", engine.path()},
                                             {"files", QJsonArray{file}},
                                             {"folders", QJsonArray()}})
                .toJson(QJsonDocument::Compact);
        };
        auto timeOf = [](const QString& path) {
            return QFileInfo(path).lastModified().toMSecsSinceEpoch();
        };
        const QString left = engine.filePath(QStringLiteral("stages/ofs_1.def"));
        const QString changed = engine.filePath(QStringLiteral("stages/real.sff"));
        writeFile(left, "x");
        writeFile(changed, "x");
        QTemporaryDir elsewhere;
        const QString outside = elsewhere.filePath(QStringLiteral("thesis.docx"));
        writeFile(outside, "x");
        const QString live = engine.filePath(QStringLiteral("stages/ofs_2.def"));
        writeFile(live, "x");
        QLockFile running(user.filePath(QStringLiteral("run-copies-999998.lock")));
        QVERIFY(running.tryLock(0));
        QFile file(record);
        QVERIFY(file.open(QIODevice::Append | QIODevice::Text));
        file.write(entry(999999, left, timeOf(left)) + '\n');
        file.write(entry(999997, changed, timeOf(changed) - 5000) + '\n');
        file.write(entry(999996, outside, timeOf(outside)) + '\n');
        file.write(QStringLiteral("0\t%1\t\n").arg(outside).toUtf8());
        file.write(entry(999998, live, timeOf(live)) + '\n');
        file.close();

        RunCopy::removeLeftovers(user.path());
        QVERIFY(!QFileInfo::exists(left));
        QVERIFY(QFileInfo::exists(changed));
        QVERIFY(QFileInfo::exists(outside));
        QVERIFY(QFileInfo::exists(live));
        QVERIFY(QFileInfo::exists(kept)); // this program still runs
        const QString lines = QString::fromUtf8(readAll(record));
        QVERIFY2(lines.contains(QStringLiteral("999998")) && !lines.contains(QStringLiteral("999999")),
                 qPrintable(lines));

        running.unlock();
        RunCopy::removeLeftovers(user.path());
        QVERIFY(!QFileInfo::exists(live));
        copy.remove();
        copy.remove(); // a second time changes nothing
        QVERIFY(!QFileInfo::exists(kept));
        QVERIFY(!QFileInfo::exists(engine.filePath(QStringLiteral("chars/ofs_0"))));
        QVERIFY(!QFileInfo::exists(record));
    }

    void spaces()
    {
        const RunPlan plan =
            planRunArguments(QStringLiteral("char"), QStringLiteral("My Fighter"), m_exe, QStringLiteral("%0 kfm"));
        QCOMPARE(plan.arguments, (QStringList{"My Fighter", "kfm"}));
    }

    void stages()
    {
        QTemporaryDir engine;
        writeFile(engine.filePath(QStringLiteral("stages/stage0.def")), Stage);
        writeFile(engine.filePath(QStringLiteral("stages/Temple/temple.def")), Stage);
        writeFile(engine.filePath(QStringLiteral("stages/ofs_2.def")), Stage); // another run's copy
        writeFile(engine.filePath(QStringLiteral("stages/notes.def")), "[Info]\nname = \"not a stage\"\n");
        QCOMPARE(engineStages(engine.path()), (QStringList{"stage0", "Temple/temple"}));
        QVERIFY(hasStage(engine.path(), QStringLiteral("stage0")));
        QVERIFY(hasStage(engine.path(), QStringLiteral("STAGE0"))); // letter case doesn't matter, also on Linux
        QVERIFY(hasStage(engine.path(), QStringLiteral("stage0.def")));
        QVERIFY(hasStage(engine.path(), QStringLiteral("stages/stage0.def"))); // as Ikemen GO takes it
        QVERIFY(hasStage(engine.path(), QStringLiteral("temple/temple")));
        QVERIFY(!hasStage(engine.path(), QStringLiteral("kfm")));
        QVERIFY(!hasStage(engine.path(), QString()));
        // The engines read stages from stages/ only.
        writeFile(engine.filePath(QStringLiteral("kfm.def")), Stage);
        QVERIFY(!hasStage(engine.path(), QStringLiteral("kfm")));

        const QString exe = engine.filePath(QStringLiteral("mugen.exe"));
        writeFile(exe, "");
        RunPlan plan =
            planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_3"), exe, QStringLiteral("%0 kfm -s stage0"));
        QCOMPARE(plan.stage.argument, 3);
        QVERIFY(plan.stage.found);
        QVERIFY(!plan.needsStage());
        QVERIFY(plan.stages.isEmpty());
        plan = planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_3"), exe, QStringLiteral("%0 -s kfm"));
        QCOMPARE(plan.stage.name, QStringLiteral("kfm"));
        QVERIFY(plan.needsStage());
        QCOMPARE(plan.stages, (QStringList{"stage0", "Temple/temple"}));
        plan = planRunArguments(QStringLiteral("motif"), QStringLiteral("ofs_0"), exe, QStringLiteral("-r %0 -s kfm"));
        QVERIFY(plan.needsStage());
        // A stage project is the stage itself, and a line without -s names none.
        plan = planRunArguments(QStringLiteral("stage"), QStringLiteral("ofs_0"), exe, QStringLiteral("kfm kfm -s %0"));
        QVERIFY(!plan.needsStage());
        plan = planRunArguments(QStringLiteral("char"), QStringLiteral("ofs_3"), exe, QStringLiteral("%0 kfm"));
        QCOMPARE(plan.stage.argument, -1);
        QVERIFY(!plan.needsStage());
    }

    void addCharacter()
    {
        QTemporaryDir from;
        QTemporaryDir engine;
        writeFile(from.filePath(QStringLiteral("chars/kfm/kfm.def")), Character);
        writeFile(from.filePath(QStringLiteral("chars/kfm/x.sff")), "sprites");
        writeFile(from.filePath(QStringLiteral("chars/kfm/sub/intro.def")), "[SceneDef]\n");
        writeFile(from.filePath(QStringLiteral("chars/kfm/kfm720.def")), Character);

        RunInstall install = planCharacterInstall(from.filePath(QStringLiteral("chars/kfm/kfm720.def")), engine.path());
        QVERIFY2(install.isValid(), qPrintable(install.error));
        QCOMPARE(install.name, QStringLiteral("kfm/kfm720.def"));
        QCOMPARE(install.files.size(), 4);
        install = planCharacterInstall(from.filePath(QStringLiteral("chars/kfm/kfm.def")), engine.path());
        QCOMPARE(install.name, QStringLiteral("kfm"));
        QCOMPARE(install.bytes, qint64(2 * Character.size() + 7 + 11));
        QString error;
        int last = -1;
        QVERIFY(install.copy(&error, [&last](int done) {
            last = done;
            return true;
        }));
        QCOMPARE(last, 4);
        QCOMPARE(readAll(engine.filePath(QStringLiteral("chars/kfm/x.sff"))), QByteArray("sprites"));
        QVERIFY(QFileInfo::exists(engine.filePath(QStringLiteral("chars/kfm/sub/intro.def"))));
        QVERIFY(hasCharacter(engine.path(), QStringLiteral("kfm")));

        // A folder of that name is never written into, and neither is a folder that holds more than the character.
        install = planCharacterInstall(from.filePath(QStringLiteral("chars/kfm/kfm.def")), engine.path());
        QVERIFY(!install.isValid());
        QVERIFY2(install.error.contains(QStringLiteral("already has a folder named kfm")), qPrintable(install.error));
        writeFile(from.filePath(QStringLiteral("loose.def")), Character);
        QVERIFY(!planCharacterInstall(from.filePath(QStringLiteral("loose.def")), engine.path()).isValid());
        writeFile(from.filePath(QStringLiteral("chars/hero.def")), Character);
        QVERIFY(!planCharacterInstall(from.filePath(QStringLiteral("chars/hero.def")), engine.path()).isValid());
        writeFile(from.filePath(QStringLiteral("chars/kfm/readme.def")), "[Info]\nname = \"no files\"\n");
        install = planCharacterInstall(from.filePath(QStringLiteral("chars/kfm/readme.def")), QDir::tempPath());
        QVERIFY2(install.error.contains(QStringLiteral("isn't a character")), qPrintable(install.error));

        // A folder that holds the engine, or other characters' folders, is far more than one character.
        QTemporaryDir games;
        writeFile(games.filePath(QStringLiteral("kfm.def")), Character);
        writeFile(games.filePath(QStringLiteral("MUGEN/mugen.cfg")), "");
        install =
            planCharacterInstall(games.filePath(QStringLiteral("kfm.def")), games.filePath(QStringLiteral("MUGEN")));
        QVERIFY2(install.error.contains(QStringLiteral("folder of its own")), qPrintable(install.error));
        QTemporaryDir downloads;
        writeFile(downloads.filePath(QStringLiteral("kfm.def")), Character);
        writeFile(downloads.filePath(QStringLiteral("Ryu/ryu.def")), Character);
        QVERIFY(!planCharacterInstall(downloads.filePath(QStringLiteral("kfm.def")), engine.path()).isValid());
        QTemporaryDir oldEngine;
        writeFile(oldEngine.filePath(QStringLiteral("hero.def")), Character);
        writeFile(oldEngine.filePath(QStringLiteral("Chars/readme.txt")), "");
        QVERIFY(!planCharacterInstall(oldEngine.filePath(QStringLiteral("hero.def")), engine.path()).isValid());

        // Only Ikemen GO reads a character from an archive, which goes in as it is.
        writeFile(from.filePath(QStringLiteral("Goku.zip")), "zip");
        install = planCharacterInstall(from.filePath(QStringLiteral("Goku.zip")), engine.path());
        QVERIFY2(install.error.contains(QStringLiteral("Only Ikemen GO")), qPrintable(install.error));
        writeFile(engine.filePath(QStringLiteral("chars/Ryu.zip")), "zip");
        QVERIFY(!hasCharacter(engine.path(), QStringLiteral("Ryu")));
        QVERIFY(!engineCharacters(engine.path()).contains(QStringLiteral("Ryu")));
        writeFile(engine.filePath(QStringLiteral("external/script/main.lua")), "");
        QVERIFY(hasCharacter(engine.path(), QStringLiteral("Ryu")));
        QVERIFY(engineCharacters(engine.path()).contains(QStringLiteral("Ryu")));
        install = planCharacterInstall(from.filePath(QStringLiteral("Goku.zip")), engine.path());
        QCOMPARE(install.name, QStringLiteral("Goku"));
        QCOMPARE(install.bytes, qint64(3));
        QCOMPARE(install.files.value(0).second, engine.filePath(QStringLiteral("chars/Goku.zip")));
    }

    void addStage()
    {
        QTemporaryDir from;
        QTemporaryDir engine;
        // An engine's stage: the sprites next to it, the music from the engine folder, and a file it lacks.
        writeFile(from.filePath(QStringLiteral("stages/temple.def")),
                  "[BGdef]\nspr = temple.sff\n[Music]\nbgmusic = \"sound/temple.mp3\"\nbgmusic.final = sound/gone.ogg\n"
                  "bgmusic.round2 = 3.da\n");
        writeFile(from.filePath(QStringLiteral("stages/temple.sff")), "sprites");
        writeFile(from.filePath(QStringLiteral("sound/temple.mp3")), "music");
        writeFile(engine.filePath(QStringLiteral("sound/shared.mp3")), "kept");

        RunInstall install = planStageInstall(from.filePath(QStringLiteral("stages/temple.def")), engine.path());
        QVERIFY2(install.isValid(), qPrintable(install.error));
        QCOMPARE(install.name, QStringLiteral("temple"));
        QCOMPARE(install.notFound, QStringList{"sound/gone.ogg"});
        QVERIFY(install.kept.isEmpty());
        QVERIFY(install.leftOut.isEmpty());
        QString error;
        QVERIFY2(install.copy(&error), qPrintable(error));
        QCOMPARE(readAll(engine.filePath(QStringLiteral("stages/temple.sff"))), QByteArray("sprites"));
        QCOMPARE(readAll(engine.filePath(QStringLiteral("sound/temple.mp3"))), QByteArray("music"));
        QVERIFY(hasStage(engine.path(), QStringLiteral("temple")));
        install = planStageInstall(from.filePath(QStringLiteral("stages/temple.def")), engine.path());
        QVERIFY2(install.error.contains(QStringLiteral("is already there")), qPrintable(install.error));

        // A stage in a folder of stages keeps that folder. A file the engine has is left alone, and a name that leads
        // out of the engine folder is never followed.
        writeFile(from.filePath(QStringLiteral("eng/stages/Dojo/dojo.def")),
                  "[BGdef]\nspr = dojo.sff\n[Music]\nbgmusic = sound/shared.mp3\nbgmusic.life = ../../../secret.txt\n");
        writeFile(from.filePath(QStringLiteral("eng/stages/Dojo/dojo.sff")), "dojo");
        writeFile(from.filePath(QStringLiteral("eng/sound/shared.mp3")), "other");
        writeFile(from.filePath(QStringLiteral("secret.txt")), "secret");
        install = planStageInstall(from.filePath(QStringLiteral("eng/stages/Dojo/dojo.def")), engine.path());
        QCOMPARE(install.name, QStringLiteral("Dojo/dojo"));
        QCOMPARE(install.files.size(), 2);
        QCOMPARE(install.kept, QStringList{"sound/shared.mp3"});
        QCOMPARE(install.leftOut, QStringList{"../../../secret.txt"});
        QVERIFY(install.copy(&error));
        QCOMPARE(readAll(engine.filePath(QStringLiteral("sound/shared.mp3"))), QByteArray("kept"));
        QVERIFY(hasStage(engine.path(), QStringLiteral("Dojo/dojo")));

        // A stage downloaded on its own, made for the engine folder, keeps its files next to the .def.
        QTemporaryDir loose;
        writeFile(loose.filePath(QStringLiteral("arena.def")), "[BGdef]\nspr = stages/arena.sff\n");
        writeFile(loose.filePath(QStringLiteral("arena.sff")), "arena");
        install = planStageInstall(loose.filePath(QStringLiteral("arena.def")), engine.path());
        QVERIFY(install.copy(&error));
        QCOMPARE(readAll(engine.filePath(QStringLiteral("stages/arena.sff"))), QByteArray("arena"));

        // A stage brings only its sprites and music: no program next to the engine, no Lua mod for Ikemen GO.
        writeFile(loose.filePath(QStringLiteral("evil.def")), "[BGdef]\nspr = evil.sff\n[Music]\n"
                                                              "bgmusic = ../external/mods/evil.lua\n"
                                                              "bgmusic.round2 = dinput8.dll\n");
        writeFile(loose.filePath(QStringLiteral("evil.sff")), "evil");
        writeFile(loose.filePath(QStringLiteral("evil.lua")), "os.exit()");
        writeFile(loose.filePath(QStringLiteral("dinput8.dll")), "MZ");
        install = planStageInstall(loose.filePath(QStringLiteral("evil.def")), engine.path());
        QCOMPARE(install.files.size(), 2);
        QCOMPARE(install.leftOut, (QStringList{"../external/mods/evil.lua", "dinput8.dll"}));

        QVERIFY(!planStageInstall(from.filePath(QStringLiteral("sound/temple.mp3")), engine.path()).isValid());
        writeFile(loose.filePath(QStringLiteral("arena.txt")), Stage);
        install = planStageInstall(loose.filePath(QStringLiteral("arena.txt")), engine.path());
        QVERIFY2(install.error.contains(QStringLiteral(".def file")), qPrintable(install.error));
    }

    void copyTakesItBack()
    {
        QTemporaryDir from;
        QTemporaryDir engine;
        writeFile(from.filePath(QStringLiteral("a.txt")), "a");
        writeFile(from.filePath(QStringLiteral("b.txt")), "b");
        RunInstall install;
        install.name = QStringLiteral("x");
        install.files << std::pair{from.filePath(QStringLiteral("a.txt")), engine.filePath(QStringLiteral("new/a.txt"))}
                      << std::pair{from.filePath(QStringLiteral("b.txt")),
                                   engine.filePath(QStringLiteral("new/b.txt"))};
        QString error = QStringLiteral("old");
        QVERIFY(!install.copy(&error, [](int done) { return done < 1; }));
        QVERIFY(error.isEmpty()); // stopped, not failed
        QVERIFY(!QFileInfo::exists(engine.filePath(QStringLiteral("new"))));
        // Cancel pressed while the last file copied.
        QVERIFY(!install.copy(&error, [](int done) { return done < 2; }));
        QVERIFY(error.isEmpty());
        QVERIFY(!QFileInfo::exists(engine.filePath(QStringLiteral("new"))));

        writeFile(engine.filePath(QStringLiteral("new/b.txt")), "theirs");
        QVERIFY(!install.copy(&error));
        QVERIFY(error.contains(QStringLiteral("is already there")));
        QVERIFY(!QFileInfo::exists(engine.filePath(QStringLiteral("new/a.txt"))));
        QCOMPARE(readAll(engine.filePath(QStringLiteral("new/b.txt"))), QByteArray("theirs"));
    }

private:
    QTemporaryDir m_engine;
    QString m_exe;
};

QTEST_MAIN(MugenRunPlanTest)
#include "MugenRunPlanTest.moc"
