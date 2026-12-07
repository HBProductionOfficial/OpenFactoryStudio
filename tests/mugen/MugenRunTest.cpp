#include "engines/mugen/MugenRun.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "engines/mugen/MugenEngine.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTextDocument>

#include <memory>

using namespace OFS;

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QByteArray readFile(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class MugenRunTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void character()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        const QString project = work.filePath("project");
        writeFile(engine + "/chars/ofs_0/existing.txt", "someone else's folder");
        writeFile(project + "/hero.def",
                  "[Info]\r\nname = \"Hero\"\r\nmugenversion = 1.0\r\n[Files]\r\ncmd = hero.cmd\r\n"
                  "cns = hero.cns\r\nsprite = hero.sff\r\nanim = hero.air\r\nstcommon = common1.cns\r\n"
                  "pal1 = hero.act\r\npal2 = colors/alt.act\r\npal3 = missing.act\r\n");
        // A WinMUGEN character needs its palette files, which belong to no editor.
        writeFile(project + "/hero.act", QByteArray(768, '\1'));
        writeFile(project + "/colors/alt.act", QByteArray(768, '\2'));
        writeFile(project + "/hero.cmd", "[Command]\r\nname = \"x\"\r\ncommand = x\r\n");
        writeFile(project + "/hero.cns", "[Data]\r\nlife = 1000\r\n");
        writeFile(project + "/hero.sff", QByteArray("ElecbyteSpr\0fake", 16));
        writeFile(project + "/hero.air", "[Begin Action 0]\r\n0,0, 0,0, 10\r\n");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> p(mugen.openProject(project + "/hero.def", &error));
        QVERIFY2(p, qPrintable(error));
        CodeFile* cns = p->codeFile(project + "/hero.cns", "states");
        QVERIFY(cns);
        QTextCursor(cns->document()).insertText("; edited\n");

        const RunCopy copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        QCOMPARE(copy.name, QStringLiteral("ofs_1")); // ofs_0 is taken
        const QString dir = engine + "/chars/ofs_1";
        QCOMPARE(readFile(dir + "/ofs_1.def"), readFile(project + "/hero.def"));
        QCOMPARE(readFile(dir + "/hero.def"), readFile(project + "/hero.def"));
        QCOMPARE(readFile(dir + "/hero.sff"), readFile(project + "/hero.sff"));
        QCOMPARE(readFile(dir + "/hero.cns"), QByteArray("; edited\r\n[Data]\r\nlife = 1000\r\n"));
        QCOMPARE(readFile(project + "/hero.cns"), QByteArray("[Data]\r\nlife = 1000\r\n"));
        QVERIFY(cns->isModified());
        QVERIFY(!QFileInfo::exists(dir + "/common1.cns"));
        QCOMPARE(readFile(dir + "/hero.act"), readFile(project + "/hero.act"));
        QCOMPARE(readFile(dir + "/colors/alt.act"), readFile(project + "/colors/alt.act"));
        QVERIFY(!QFileInfo::exists(dir + "/missing.act"));

        copy.remove();
        QVERIFY(!QFileInfo::exists(dir));
        QVERIFY(QFileInfo::exists(engine + "/chars/ofs_0/existing.txt"));
        cns->document()->setModified(false);
    }

    void inPlace()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        writeFile(engine + "/chars/hero/hero.def",
                  "[Info]\r\nname = \"Hero\"\r\n[Files]\r\ncmd = hero.cmd\r\ncns = hero.cns\r\n");
        writeFile(engine + "/chars/hero/hero.cmd", "[Command]\r\nname = \"x\"\r\ncommand = x\r\n");
        writeFile(engine + "/chars/hero/hero.cns", "[Data]\r\nlife = 1000\r\n");
        writeFile(engine + "/chars/hero/alt.def",
                  "[Info]\r\nname = \"Alt\"\r\n[Files]\r\ncmd = hero.cmd\r\ncns = hero.cns\r\n");
        writeFile(engine + "/stages/arena.def", "[Info]\r\nname = \"Arena\"\r\n[StageInfo]\r\nzoffset = 200\r\n");
        writeFile(engine + "/data/neo/system.def",
                  "[Info]\r\nname = \"Neo\"\r\n[Files]\r\nspr = system.sff\r\n[Title Info]\r\n");
        Mugen::MugenEngine mugen;
        QString error;
        const struct
        {
            const char* file;
            const char* name;
        } cases[] = {{"/chars/hero/hero.def", "hero"},
                     {"/chars/hero/alt.def", "hero/alt.def"},
                     {"/stages/arena.def", "arena"},
                     {"/data/neo/system.def", "neo"}};
        for (const auto& c : cases) {
            std::unique_ptr<Project> p(mugen.openProject(engine + QLatin1String(c.file), &error));
            QVERIFY2(p, qPrintable(error));
            const RunCopy copy = mugen.prepareRun(*p, engine);
            QVERIFY2(copy.isValid(), qPrintable(copy.error));
            QVERIFY(copy.inPlace);
            QCOMPARE(copy.name, QLatin1String(c.name));
            QVERIFY(copy.files.isEmpty() && copy.folders.isEmpty());
        }
        QVERIFY(!QFileInfo::exists(engine + "/chars/ofs_0"));
    }

    void stage()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        const QString project = work.filePath("project");
        writeFile(project + "/arena.def", "[Info]\r\nname = \"Arena\"\r\n[Camera]\r\nstartx = 0\r\n[BGdef]\r\n"
                                          "spr = stages/arena.sff\r\n"
                                          "[BG 1]\r\ntype = normal\r\n[Music]\r\nbgmusic = sound/arena.mp3\r\n");
        writeFile(project + "/stages/arena.sff", "sprites");
        writeFile(engine + "/stages/other.def", "keep");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> p(mugen.openProject(project + "/arena.def", &error));
        QVERIFY2(p, qPrintable(error));
        QCOMPARE(p->typeId(), QStringLiteral("stage"));

        RunCopy copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        QCOMPARE(copy.name, QStringLiteral("ofs_0"));
        QCOMPARE(readFile(engine + "/stages/ofs_0.def"), readFile(project + "/arena.def"));
        QCOMPARE(readFile(engine + "/stages/arena.sff"), QByteArray("sprites"));
        copy.remove();
        QVERIFY(!QFileInfo::exists(engine + "/stages/arena.sff"));
        QVERIFY(!QFileInfo::exists(engine + "/stages/ofs_0.def"));
        QVERIFY(QFileInfo::exists(engine + "/stages/other.def"));

        writeFile(engine + "/stages/arena.sff", "sprites");
        copy = mugen.prepareRun(*p, engine);
        QVERIFY(copy.isValid());
        QVERIFY(!copy.files.contains(engine + "/stages/arena.sff"));
        copy.remove();
        QVERIFY(QFileInfo::exists(engine + "/stages/arena.sff"));

        writeFile(engine + "/stages/arena.sff", "another stage's sprites");
        copy = mugen.prepareRun(*p, engine);
        QVERIFY(!copy.isValid());
        QVERIFY(copy.error.contains("arena.sff"));
        QCOMPARE(readFile(engine + "/stages/arena.sff"), QByteArray("another stage's sprites"));
        QVERIFY(!QFileInfo::exists(engine + "/stages/ofs_0.def"));
    }

    void storyboard()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        const QString project = work.filePath("project");
        writeFile(project + "/intro.def", "[SceneDef]\r\nspr = intro.sff\r\nsnd = intro.snd\r\nfont0 = intro.fnt\r\n"
                                          "[Scene 0]\r\nend.time = 60\r\nbgm = music\\intro.mp3\r\n");
        writeFile(project + "/intro.sff", "sprites");
        writeFile(project + "/intro.snd", "sounds");
        writeFile(project + "/intro.fnt", "font");
        writeFile(project + "/music/intro.mp3", "music");
        QDir().mkpath(engine + "/data");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> p(mugen.openProject(project + "/intro.def", &error));
        QVERIFY2(p, qPrintable(error));
        QCOMPARE(p->typeId(), QStringLiteral("storyboard"));
        RunCopy copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        QCOMPARE(copy.name, QStringLiteral("data/ofs_0/intro.def"));
        QCOMPARE(readFile(engine + "/data/ofs_0/intro.def"), readFile(project + "/intro.def"));
        QCOMPARE(readFile(engine + "/data/ofs_0/intro.sff"), QByteArray("sprites"));
        QCOMPARE(readFile(engine + "/data/ofs_0/intro.snd"), QByteArray("sounds"));
        QCOMPARE(readFile(engine + "/data/ofs_0/intro.fnt"), QByteArray("font"));
        QCOMPARE(readFile(engine + "/data/ofs_0/music/intro.mp3"), QByteArray("music"));
        const RunPlan plan = mugen.planRun(*p, copy, engine + "/mugen.exe", "-nosound %0 kfm");
        QCOMPARE(plan.arguments, (QStringList{"-nosound", "-storyboard", "data/ofs_0/intro.def"}));
        QVERIFY(plan.players.isEmpty());
        QVERIFY2(plan.problems.isEmpty(), qPrintable(plan.problems.join('\n')));
        copy.remove();
        QVERIFY(!QFileInfo::exists(engine + "/data/ofs_0"));

        writeFile(engine + "/chars/hero/ending.def",
                  "[SceneDef]\r\nspr = missing.sff\r\nfont0 = gone.fnt\r\nfont1 = f-4x6.fnt\r\n"
                  "[Scene 0]\r\nend.time = 60\r\n");
        writeFile(engine + "/font/f-4x6.fnt", "font");
        std::unique_ptr<Project> inside(mugen.openProject(engine + "/chars/hero/ending.def", &error));
        QVERIFY2(inside, qPrintable(error));
        copy = mugen.prepareRun(*inside, engine);
        QVERIFY(copy.inPlace);
        QCOMPARE(copy.name, QStringLiteral("chars/hero/ending.def"));
        // Fonts also come from the engine's font folder. font0 counts.
        const QStringList problems = mugen.planRun(*inside, copy, engine + "/mugen.exe", "%0").problems;
        QCOMPARE(problems.size(), 2);
        QVERIFY2(problems.at(0).startsWith("spr = missing.sff"), qPrintable(problems.at(0)));
        QVERIFY2(problems.at(1).startsWith("font0 = gone.fnt"), qPrintable(problems.at(1)));
    }

    void motif()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        const QString project = work.filePath("project");
        writeFile(project + "/system.def",
                  "[Files]\nspr = system.sff\nsnd = system.snd\nfight = fight.def\nlogo.storyboard = logo.def\n"
                  "font1 = own.fnt\nfont2 = f-4x6.fnt\n[Music]\ntitle.bgm = sound/title.mp3\n[Title Info]\n");
        writeFile(project + "/system.sff", "sprites");
        writeFile(project + "/system.snd", "sounds");
        writeFile(project + "/own.fnt", "font");
        writeFile(project + "/sound/title.mp3", "music");
        writeFile(project + "/fight.def", "[Files]\nsff = fight.sff\nfightfx.air = fightfx.air\n");
        writeFile(project + "/fight.sff", "fight");
        writeFile(project + "/logo.def", "[SceneDef]\nspr = logo.sff\n[Scene 0]\nend.time = 60\n");
        writeFile(project + "/logo.sff", "logo");
        writeFile(engine + "/data/fightfx.air", "");
        writeFile(engine + "/font/f-4x6.fnt", "");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> p(mugen.openProject(project + "/system.def", &error));
        QVERIFY2(p, qPrintable(error));
        QCOMPARE(p->typeId(), QStringLiteral("motif"));
        RunCopy copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        QCOMPARE(copy.name, QStringLiteral("ofs_0"));
        const QString dir = engine + "/data/ofs_0/";
        for (const char* file : {"system.def", "system.sff", "system.snd", "own.fnt", "sound/title.mp3", "fight.def",
                                 "fight.sff", "logo.def", "logo.sff"})
            QVERIFY2(QFileInfo::exists(dir + file), file);
        QVERIFY(!QFileInfo::exists(dir + "f-4x6.fnt"));
        QStringList problems = mugen.planRun(*p, copy, engine + "/mugen.exe", "-r %0").problems;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
        copy.remove();
        QVERIFY(!QFileInfo::exists(engine + "/data/ofs_0"));

        writeFile(project + "/fight.def", "[Files]\nsff = fight.sff\nsnd = gone.snd\n");
        copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        problems = mugen.planRun(*p, copy, engine + "/mugen.exe", "-r %0").problems;
        QCOMPARE(problems.size(), 1);
        QVERIFY2(problems.first().startsWith("snd = gone.snd in [Files] of fight.def"), qPrintable(problems.first()));
        copy.remove();
    }

    // A downloaded stage can't use Run in engine to put a library next to the engine, or files outside it.
    void stageCopiesOnlySpritesAndMusic()
    {
        QTemporaryDir work;
        const QString engine = work.filePath("mugen");
        const QString project = work.filePath("project");
        writeFile(project + "/bad.def", "[Info]\nname = \"Bad\"\n[Camera]\nstartx = 0\n[BGdef]\nspr = stages/bad.sff\n"
                                        "[BG 1]\ntype = normal\n[Music]\nbgmusic = WINMM.dll\n");
        writeFile(project + "/WINMM.dll", "not music");
        writeFile(project + "/stages/bad.sff", "sprites");
        QDir().mkpath(engine);

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> p(mugen.openProject(project + "/bad.def", &error));
        QVERIFY2(p, qPrintable(error));
        QCOMPARE(p->typeId(), QStringLiteral("stage"));
        RunCopy copy = mugen.prepareRun(*p, engine);
        QVERIFY2(copy.isValid(), qPrintable(copy.error));
        QVERIFY(!QFileInfo::exists(engine + "/WINMM.dll"));
        QCOMPARE(readFile(engine + "/stages/bad.sff"), QByteArray("sprites")); // sprites still go
        copy.remove();

        // On Windows a colon names a stream of the file before it, which would make an empty
        // winmm.dll next to the engine.
        writeFile(project + "/bad.def", "[Info]\nname = \"Bad\"\n[Camera]\nstartx = 0\n[BGdef]\nspr = stages/bad.sff\n"
                                        "[BG 1]\ntype = normal\n[Music]\nbgmusic = winmm.dll:a.mp3\n");
        writeFile(project + "/winmm.dll:a.mp3", "music");
        std::unique_ptr<Project> colon(mugen.openProject(project + "/bad.def", &error));
        QVERIFY2(colon, qPrintable(error));
        RunCopy again = mugen.prepareRun(*colon, engine);
        QVERIFY2(again.isValid(), qPrintable(again.error));
        QVERIFY(!QFileInfo::exists(engine + "/winmm.dll"));
        QVERIFY(!QFileInfo::exists(engine + "/winmm.dll:a.mp3"));
        again.remove();
    }
};

QTEST_MAIN(MugenRunTest)
#include "MugenRunTest.moc"
