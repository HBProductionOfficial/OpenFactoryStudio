#include "engines/mugen/runtime/Character.h"
#include "engines/mugen/runtime/CharacterData.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace OFS::Mugen::Runtime;

namespace {

const char* kAir = "[Begin Action 0]\nClsn2Default: 1\n Clsn2[0] = -10,-60, 10,0\n0,0, 0,0, -1\n\n"
                   "[Begin Action 1]\n1,0, 0,0, -1\n\n"
                   "[Begin Action 200]\nClsn2Default: 1\n Clsn2[0] = -10,-60, 10,0\n200,0, 0,0, 2\n"
                   "Clsn1: 1\n Clsn1[0] = 0,-50, 40,-40\n200,1, 0,0, 3\n200,2, 0,0, 20\n\n"
                   "[Begin Action 5000]\nClsn2Default: 1\n Clsn2[0] = -10,-60, 10,0\n5000,0, 0,0, -1\n";

QString issues(const CharacterData& data)
{
    QStringList out;
    for (const LoadIssue& issue : data.issues())
        out << QStringLiteral("%1: %2").arg(issue.line + 1).arg(issue.message);
    return out.join(QLatin1Char('\n'));
}

} // namespace

class RuntimeZssTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void stateMachine()
    {
        CharacterData data;
        data.setAnimations(kAir);
        data.addStates("[StateDef 0; type: S; physics: S; anim: 0; ctrl: 1; velSet: 0, 0;]\n"
                       "varAdd{v: 1; value: 1}\n"
                       "persistent(0) {\n    varAdd{v: 2; value: 1}\n}\n"
                       "persistent(3) {\n    varAdd{v: 3; value: 1}\n}\n"
                       "if time = 4 {\n    changeState{value: 200}\n}\n"
                       "\n"
                       "[StateDef 200; type: S; moveType: A; physics: S; anim: 1; ctrl: 0;]\n"
                       "if time = 0 {\n"
                       "    var(10) := stateno + prevstateno;\n"
                       "    velSet{x: 5}\n"
                       "} else if time = 3 {\n"
                       "    changeState{value: 0; ctrl: 1}\n"
                       "}\n",
                       "test.zss");
        QVERIFY2(data.issues().isEmpty(), qPrintable(issues(data)));
        QVERIFY(data.state(0) && data.state(0)->zss);
        QCOMPARE(data.state(0)->zssPersistents, 2);

        Character c(data);
        c.start(0);
        c.tick();
        QCOMPARE(c.stateNo(), 0);
        QCOMPARE(c.animNo(), 0);
        QVERIFY(c.ctrl());
        QCOMPARE(c.var(1), 1);
        QCOMPARE(c.var(2), 1);
        QCOMPARE(c.var(3), 1);
        for (int t = 1; t <= 3; ++t)
            c.tick();
        QCOMPARE(c.var(1), 4);
        QCOMPARE(c.var(2), 1);
        QCOMPARE(c.var(3), 2);

        c.tick();
        QCOMPARE(c.stateNo(), 200);
        QCOMPARE(c.var(10), 200);
        QCOMPARE(c.moveType(), QLatin1Char('A'));
        QVERIFY(!c.ctrl());
        QCOMPARE(c.pos().x(), 5.0);
        for (int t = 0; t < 3; ++t)
            c.tick();
        QCOMPARE(c.stateNo(), 0);
        QVERIFY(c.ctrl());
        QCOMPARE(c.var(2), 2);
        QVERIFY2(c.messages().isEmpty(), qPrintable(c.messages().join('\n')));
    }

    void flow()
    {
        CharacterData data;
        data.setAnimations(kAir);
        data.addStates("[StateDef 0; type: S; physics: S; anim: 0;]\n"
                       "# Locals start at 0 each frame.\n"
                       "let n = 0;\n"
                       "let a, b = 2, 3;\n"
                       "var(1) := $a * 10 + $b;\n"
                       "for i = 1; 10 {\n"
                       "    if $i = 3 { continue; }\n"
                       "    if $i = 6 { break; }\n"
                       "    $n := $n + $i;\n"
                       "}\n"
                       "varSet{v: 2; value: $n}\n"
                       "let k = 0;\n"
                       "while $k < 5 { $k := $k + 2; }\n"
                       "varSet{v: 3; value: $k}\n"
                       "for 10; 0; -5 { varAdd{v: 4; value: 1} }\n"
                       "switch time {\n"
                       "case 0:\n    varSet{v: 5; value: 100}\n"
                       "case 1; 2:\n    varSet{v: 5; value: 200}\n"
                       "default:\n    varSet{v: 5; value: 300}\n"
                       "}\n"
                       "if time = 0 {\n    varSet{v: 6; value: 1}\n} else if time = 1 {\n    varSet{v: 6; value: 2}\n"
                       "} else {\n    varSet{v: 6; value: 3}\n}\n"
                       "let _ = var(7) := var(7) + 1;\n",
                       "flow.zss");
        QVERIFY2(data.issues().isEmpty(), qPrintable(issues(data)));
        Character c(data);
        c.start(0);
        c.tick();
        QCOMPARE(c.var(1), 23);
        QCOMPARE(c.var(2), 1 + 2 + 4 + 5);
        QCOMPARE(c.var(3), 6);
        QCOMPARE(c.var(4), 3);
        QCOMPARE(c.var(5), 100);
        QCOMPARE(c.var(6), 1);
        QCOMPARE(c.var(7), 1);
        c.tick();
        QCOMPARE(c.var(2), 12); // the same sum: $n started at 0 again
        QCOMPARE(c.var(4), 6);
        QCOMPARE(c.var(5), 200);
        QCOMPARE(c.var(6), 2);
        c.tick();
        c.tick();
        QCOMPARE(c.var(5), 300);
        QCOMPARE(c.var(6), 3);
        QCOMPARE(c.var(7), 4);
        QVERIFY2(c.messages().isEmpty(), qPrintable(c.messages().join('\n')));
    }

    void functions()
    {
        CharacterData data;
        data.setAnimations(kAir);
        data.addStates("[Function Add(a, b) sum]\n"
                       "let sum = $a + $b;\n"
                       "[Function Mark(v)]\n"
                       "varSet{v: $v; value: 1}\n"
                       "[Function Forever(n)]\n"
                       "call Forever($n + 1);\n"
                       "[Function Leave()]\n"
                       "changeState{value: 1}\n"
                       "[StateDef 0; type: S; physics: S; anim: 0;]\n"
                       "let total = call Add(20, 3);\n"
                       "varSet{v: 1; value: $total}\n"
                       "call Mark(2);\n"
                       "call Missing();\n"
                       "call Add(1);\n"
                       "call Forever(0);\n"
                       "if time = 2 { call Leave(); }\n"
                       "varSet{v: 3; value: time}\n"
                       "[StateDef 1; type: S; physics: S; anim: 1;]\n"
                       "varAdd{v: 9; value: 1}\n",
                       "functions.zss");
        QVERIFY2(data.issues().isEmpty(), qPrintable(issues(data)));
        QVERIFY(data.function("add"));
        QCOMPARE(data.function("ADD")->variables, 3);
        Character c(data);
        c.start(0);
        c.tick();
        QCOMPARE(c.var(1), 23);
        QCOMPARE(c.var(2), 1);
        QCOMPARE(c.var(3), 0);
        QVERIFY(c.messages().contains("called undefined function: missing"));
        QVERIFY(c.messages().contains("function add expected 2 arguments but got 1"));
        QVERIFY(c.messages().contains("function forever called itself too many times"));
        c.tick();
        c.tick();
        // A function's ChangeState ends the state at once.
        QCOMPARE(c.stateNo(), 1);
        QCOMPARE(c.var(3), 1);
        QCOMPARE(c.var(9), 1);
    }

    void hitPause()
    {
        // Only ignorehitpause blocks run while the attacker's hit pauses.
        CharacterData data;
        data.setAnimations(kAir);
        data.addStates("[Statedef 0]\ntype = S\nphysics = S\nanim = 0\nctrl = 1\n"
                       "[State 0]\ntype = Null\ntrigger1 = 1\n"
                       "[Statedef 5000]\ntype = S\nmovetype = H\nphysics = N\nanim = 5000\nvelset = 0,0\n"
                       "[State 5000]\ntype = ChangeState\ntrigger1 = HitShakeOver\nvalue = 0\nctrl = 1\n");
        data.addStates("[StateDef 200; type: S; moveType: A; physics: S; anim: 200; ctrl: 0;]\n"
                       "if time = 0 {\n"
                       "    hitDef{attr: S, NA; damage: 50; pausetime: 6, 6; ground.velocity: -4;\n"
                       "        animtype: Medium; ground.hittime: 10}\n"
                       "}\n"
                       "varAdd{v: 1; value: 1}\n"
                       "ignorehitpause {\n    varAdd{v: 2; value: 1}\n}\n"
                       "ignorehitpause if 1 {\n    if 1 {\n        varAdd{v: 3; value: 1}\n    }\n}\n",
                       "attack.zss");
        QVERIFY2(data.issues().isEmpty(), qPrintable(issues(data)));
        Match match(3);
        Character a(data, &match);
        Character b(data, &match);
        a.setPos({-20, 0});
        b.setPos({20, 0});
        b.setFacing(-1);
        a.start(200);
        b.start(0);
        int paused = 0;
        for (int t = 0; t < 12; ++t) {
            match.tick();
            if (a.hitPauseTime() > 0)
                ++paused;
        }
        QVERIFY(paused > 0);
        QCOMPARE(a.var(2), 12);
        QCOMPARE(a.var(3), 12);
        QVERIFY(a.var(1) < 12);
        QCOMPARE(b.life(), 950);
    }

    void ikemenTriggers()
    {
        CharacterData data;
        data.setAnimations(kAir);
        QTemporaryDir dir;
        QFile def(dir.filePath("ik.def"));
        QVERIFY(def.open(QIODevice::WriteOnly));
        def.write("[Info]\nname = \"Ik\"\nikemenversion = 1.0\n[Files]\nst = ik.zss\nanim = ik.air\n");
        def.close();
        QFile states(dir.filePath("ik.zss"));
        QVERIFY(states.open(QIODevice::WriteOnly));
        states.write("[StateDef 0; type: S; physics: S; anim: 0;]\n"
                     "mapSet{map: \"Hits\"; value: 2}\n"
                     "mapAdd{map: \"hits\"; value: 0.5}\n"
                     "var(1) := map(HITS) * 10;\n"
                     "var(2) := mugenVersion(major) * 10 + mugenVersion(minor);\n"
                     "var(3) := float(7) / 2 * 10;\n"
                     "if !aiLevelF { var(4) := 1; }\n");
        states.close();
        QFile air(dir.filePath("ik.air"));
        QVERIFY(air.open(QIODevice::WriteOnly));
        air.write(kAir);
        air.close();
        QString error;
        QVERIFY2(data.load(def.fileName(), QString(), &error), qPrintable(error));
        QVERIFY2(data.issues().isEmpty(), qPrintable(issues(data)));
        // Ikemen GO characters count as M.U.G.E.N 1.1 ones.
        QCOMPARE(data.mugenVersion(), QStringLiteral("1.1"));
        Character c(data);
        c.start(0);
        c.tick();
        QCOMPARE(c.var(1), 25);
        QCOMPARE(c.var(2), 11);
        QCOMPARE(c.var(3), 35);
        QCOMPARE(c.var(4), 1);
    }

    void reviewCases()
    {
        CharacterData data;
        data.setAnimations(kAir);
        data.addStates("[Function Twice()]\n"
                       "call Twice();\ncall Twice();\n"
                       "[StateDef +1]\nvarSet{v: 9; value: 1}\n"
                       "[StateDef 0; type: S; physics: S; anim: 0;]\n"
                       "# A persistent block that ends in continue still counts its rounds.\n"
                       "for i = 0; 9 {\n    persistent(3) if 1 {\n        varAdd{v: 1; value: 1}\n"
                       "        continue;\n    }\n}\n"
                       "map(Combo) := 4;\n"
                       "var(2) := map(combo);\n"
                       "if time = 1 { call Twice(); }\n"
                       "varAdd{v: 3; value: 1}\n",
                       "review.zss");
        // [StateDef +1] is skipped, and the states after it still load.
        QVERIFY(data.state(0));
        QCOMPARE(data.issues().size(), qsizetype(1));
        QVERIFY(data.issues().front().message.contains("[StateDef +1]"));
        Character c(data);
        c.start(0);
        c.tick();
        QCOMPARE(c.var(1), 4); // rounds 0, 3, 6 and 9
        QCOMPARE(c.var(2), 4);
        QCOMPARE(c.var(3), 1);
        // A function that calls itself twice would never end. The state stops, and the next frame runs again.
        QElapsedTimer clock;
        clock.start();
        c.tick();
        QVERIFY(clock.elapsed() < 5000);
        QVERIFY2(c.messages().join('\n').contains("stopped after"), qPrintable(c.messages().join('\n')));
        QCOMPARE(c.var(3), 1);
        c.tick();
        QCOMPARE(c.var(3), 2);

        // Like Ikemen GO, a file goes by its extension: a semicolon in a CNS header is a comment.
        CharacterData cns;
        cns.addStates("[Statedef 200 ; Light Punch]\ntype = S\n[State 200, a]\ntype = Null\ntrigger1 = 1\n",
                      "punch.cns");
        QVERIFY(cns.state(200) && !cns.state(200)->zss);
    }

    void mistakes()
    {
        CharacterData data;
        data.addStates("[StateDef 0; type: S;]\n"
                       "if unknownthing = 1 {\n    varSet{v: 1; value: 1}\n}\n"
                       "let x = $nothing;\n"
                       "[StateDef 1]\n"
                       "persistent(1) {\n    break;\n}\n",
                       "bad.zss");
        const QString found = issues(data);
        QVERIFY2(found.contains("2: "), qPrintable(found));
        QVERIFY2(found.contains("unknown variable $nothing"), qPrintable(found));
        QVERIFY2(found.contains("break can only be used inside a loop"), qPrintable(found));
        QVERIFY(data.state(0));
        QVERIFY(!data.state(1));

        CharacterData plus;
        plus.addStates("[StateDef +1]\nvarSet{v: 1; value: 1}\n", "plus.zss");
        QVERIFY(issues(plus).contains("[StateDef +1]"));
        CharacterData cns;
        cns.addStates("[Statedef 0]\ntype = S\n[State 0]\ntype = Null\ntrigger1 = 1\n", "x.st");
        QVERIFY(cns.state(0) && !cns.state(0)->zss);
    }

    void ikemenCharacters()
    {
        const QString dir = qEnvironmentVariable("OFS_IKEMEN_DIR");
        if (dir.isEmpty())
            QSKIP("OFS_IKEMEN_DIR is not set");
        CharacterData data;
        QString error;
        QVERIFY2(data.load(QDir(dir).filePath("chars/kfm_zss/kfm_zss.def"), dir, &error), qPrintable(error));
        QVERIFY(data.state(0) && data.state(0)->zss);
        QVERIFY(data.state(200));
        QVERIFY(data.function("iksys_firstattack"));
        QVERIFY(data.hasConstant("default.enable.action"));
        qInfo("%d states, %d load issues", int(data.states().size()), int(data.issues().size()));
        Match match(3);
        Character p1(data, &match);
        Character p2(data, &match);
        p1.setPos({-70, 0});
        p2.setPos({70, 0});
        p2.setFacing(-1);
        p1.start(0);
        p2.start(0);
        for (int t = 0; t < 60; ++t)
            match.tick();
        QCOMPARE(p1.stateNo(), 0);
        QCOMPARE(p1.stateType(), QLatin1Char('S'));
        QVERIFY(p1.ctrl());
    }
};

QTEST_GUILESS_MAIN(RuntimeZssTest)
#include "RuntimeZssTest.moc"
