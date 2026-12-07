#include "engines/mugen/MugenSyntax.h"
#include "core/syntax/SyntaxDatabase.h"
#include "engines/mugen/MugenOutline.h"
#include "engines/mugen/MugenRedirects.h"
#include "engines/mugen/MugenVariables.h"
#include "engines/mugen/expr/Expression.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

const char* kSyntax = R"(<?xml version="1.0" encoding="UTF-8"?>
<syntax>
  <file type="state">
    <block type="Data">
      <param name="life" type="int" required="true"/>
      <param name="attack" type="int"/>
      <param name="IntPersistIndex" type="int" minver="1.1"/>
    </block>
    <block type="Size"><param name="xscale" type="float"/><param name="ground.back" type="int"/></block>
    <block type="Velocity"><param name="walk.fwd" type="float2"/><param name="jump.neu" type="float2"/></block>
    <block type="StateDef">
      <param name="type" type="keyword" list="S,C,A,L,U"/>
      <param name="movetype" type="keyword" list="A,I,H,U"/>
      <param name="physics" type="keyword" list="S,C,A,N,U"/>
      <param name="anim" type="expi"/>
      <param name="velset" type="exp2f"/>
      <param name="ctrl" type="expi"/>
      <param name="sprpriority" type="expi"/>
    </block>
    <block type="State>ChangeState"><param name="value" type="expi" required="true"/><param name="ctrl" type="expi"/></block>
    <block type="State>VarSet">
      <param name="v" type="expi"/><param name="value" type="expi"/>
      <param name="var" type="expi" format="indexed"/><param name="fvar" type="expf" format="indexed"/>
    </block>
    <block type="State>HitDef">
      <param name="attr" type="hitattr" required="true"/>
      <param name="hitflag" type="hitflags"/>
      <param name="guardflag" type="guardflags"/>
      <param name="damage" type="exp2i"/>
      <param name="sparkno" type="int" char="S"/>
      <param name="priority" type="expkeyword" list="Hit,Miss,Dodge"/>
      <param name="animtype" type="keyword" list="Light,Medium,Hard,Back,Up,DiagUp"/>
    </block>
    <block type="State>AssertSpecial"><param name="flag" type="keyword" list="Intro,Invisible,NoWalk"/></block>
    <block type="State>Width" deprecated="1.0"><param name="value" type="exp2i"/></block>
  </file>
  <file type="command">
    <block type="Command">
      <param name="name" type="string" required="true"/>
      <param name="command" type="keyseq" required="true"/>
      <param name="time" type="int"/>
    </block>
    <block type="StateDef:state.StateDef"/>
    <block type="State>ChangeState:state.ChangeState"/>
  </file>
  <consts name="const"><const name="data.life"/><const name="size.xscale"/></consts>
  <trigger name="AnimElem" type="op2int2"/>
  <trigger name="AnimTime"/>
  <trigger name="Time"/>
  <trigger name="Ctrl"/>
  <trigger name="StateNo"/>
  <trigger name="StateType" type="valueeq" list="S,C,A,L"/>
  <trigger name="MoveType" type="valueeq" list="A,I,H"/>
  <trigger name="Command" type="opstr"/>
  <trigger name="Var" type="exp"/>
  <trigger name="FVar" type="exp"/>
  <trigger name="Abs" type="exp"/>
  <trigger name="IfElse" type="exp3"/>
  <trigger name="Log" type="exp2"/>
  <trigger name="Pos" type="keyword" list="X,Y"/>
  <trigger name="Vel" type="keyword" list="X,Y"/>
  <trigger name="Const" type="const"/>
  <trigger name="HitDefAttr" type="hitattr"/>
  <trigger name="TimeMod" type="opint2"/>
  <trigger name="NumHelper" type="nilexp"/>
  <trigger name="IsHelper" type="expopt"/>
  <trigger name="ProjContact*" type="opint"/>
  <trigger name="Random"/>
  <trigger name="CameraPos" type="keyword" list="X,Y" minver="1.1"/>
</syntax>
)";

} // namespace

class MugenSyntaxTest : public QObject
{
    Q_OBJECT

private:
    SyntaxDatabase m_db;

    IssueList parse(const QString& expr, const QString& version = QStringLiteral("1.1"))
    {
        IssueList issues;
        ExpressionParser parser(&m_db, version);
        parser.parse(expr, 0, 0, issues);
        return issues;
    }

private Q_SLOTS:
    void initTestCase() { QVERIFY(m_db.loadFromData(kSyntax)); }

    void validExpressions_data()
    {
        QTest::addColumn<QString>("expr");
        const char* cases[] = {
            "1",
            "Time",
            "Time = 0",
            "AnimTime = 0",
            "Time >= 10 && Ctrl",
            "!Ctrl || StateNo = 200",
            "Var(1) + 2 * 3 ** 2 - (4 % 3)",
            "-Var(2) / ~1",
            "AnimElem = 3",
            "AnimElem = 3, >= 2",
            "AnimElem = 3, = 0 && Time > 2",
            "StateType = S",
            "StateType != A",
            "MoveType = H || MoveType = A",
            "Command = \"holdfwd\"",
            "Command != \"x\" && Command = \"y\"",
            "Pos X > 0",
            "Vel Y < 0 && Pos Y >= -10",
            "Const(data.life)",
            "Const(size.xscale) * 2",
            "HitDefAttr = SC, NA, SA",
            "HitDefAttr = A, AT",
            "TimeMod = 10, 0",
            "NumHelper",
            "NumHelper(1234) > 0",
            "IsHelper",
            "IsHelper(5)",
            "ProjContact = 1",
            "ProjContact1234 = 1",
            "Time = [0, 10]",
            "Time != (0, 10]",
            "StateNo = [200, 299)",
            "parent, Var(1) = 5",
            "root, StateNo = 0",
            "helper(1000), Time > 3",
            "enemynear(1), Pos X < 100",
            "enemynear, StateNo = 5000",
            "Var(3) := Var(3) + 1",
            "IfElse(Time > 5, 1, 0)",
            "Log(2, 8) = 3",
            "Abs(Vel X) > 2.5",
            "Random < 500",
            ".5 + 1.",
            "(((Time)))",
        };
        for (const char* c : cases)
            QTest::newRow(c) << QString::fromLatin1(c);
    }

    void validExpressions()
    {
        QFETCH(QString, expr);
        const IssueList issues = parse(expr);
        QVERIFY2(issues.isEmpty(), qPrintable(issues.isEmpty() ? QString() : issues.first().message));
    }

    void invalidExpressions_data()
    {
        QTest::addColumn<QString>("expr");
        QTest::addColumn<QString>("message");
        QTest::newRow("unknown trigger") << "Tiem > 3" << "Unknown trigger 'Tiem'";
        QTest::newRow("unknown function") << "Foo(1)" << "Unknown trigger 'Foo'";
        QTest::newRow("open paren") << "(Time > 3" << "Unbalanced parentheses";
        QTest::newRow("close paren") << "Time > 3)" << "Syntax error - unexpected ')'";
        QTest::newRow("dangling op") << "Time >" << "Syntax error - code ends before line";
        QTest::newRow("double op") << "Time > * 3" << "Syntax error - unexpected '*'";
        QTest::newRow("missing arg") << "Var" << "Trigger 'Var' needs an argument";
        QTest::newRow("wrong arg count") << "IfElse(1, 2)" << "Wrong number of arguments for trigger 'IfElse'";
        QTest::newRow("bad keyword") << "StateType = Q" << "Unknown keyword 'Q'";
        QTest::newRow("command needs string") << "Command = holdfwd" << "Syntax error - string expected";
        QTest::newRow("command compare") << "Command > \"x\"" << "Trigger 'Command' must be compared with '=' or '!='";
        QTest::newRow("pos component") << "Pos > 3" << "Trigger 'Pos' needs one of: X, Y";
        QTest::newRow("bad const") << "Const(data.nope)" << "Unknown constant 'data.nope'";
        QTest::newRow("bad hitattr") << "HitDefAttr = SC, XX" << "Unknown hit attribute/flag";
        QTest::newRow("redirect comma") << "parent Var(1)" << "Syntax error - ',' expected after redirection 'parent'";
        QTest::newRow("args on plain") << "Time(3)" << "Trigger 'Time' does not take arguments";
        QTest::newRow("unterminated string") << "Command = \"abc" << "Unterminated string";
        QTest::newRow("timemod comma") << "TimeMod = 10" << "Syntax error - ',' expected";
        QTest::newRow("version") << "CameraPos X > 0" << "";
    }

    void invalidExpressions()
    {
        QFETCH(QString, expr);
        QFETCH(QString, message);
        const IssueList issues = parse(expr, message.isEmpty() ? QStringLiteral("1.0") : QStringLiteral("1.1"));
        QVERIFY(!issues.isEmpty());
        if (!message.isEmpty())
            QCOMPARE(issues.first().message, message);
        else
            QVERIFY(issues.first().message.contains(QStringLiteral("current project version")));
    }

    void shippedRedirects()
    {
        SyntaxDatabase shipped;
        QVERIFY(shipped.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QStringList listed;
        for (const QString& name : shipped.redirectNames())
            listed << name.toLower();
        QStringList shared;
        for (const RedirectKeyword& r : RedirectKeywords)
            shared << QString(r.name);
        QCOMPARE(listed, shared);
        QCOMPARE(redirectIndex(QStringLiteral("enemynear")), 6);
        QCOMPARE(redirectIndex(QStringLiteral("life")), -1);
    }

    void issuePositions()
    {
        const IssueList issues = parse(QStringLiteral("Time > 3 && Tiem"));
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.first().column, 12);
        QCOMPARE(issues.first().length, 4);
    }

    void keySequences()
    {
        for (const char* ok : {"~D, DF, F, x", "/$B, a+b", "~30$D, >F, x+y", "s", "~F, F", "UB, U, UF"})
            QVERIFY2(MugenExpressionChecker::isValidKeySequence(QString::fromLatin1(ok)), ok);
        for (const char* bad : {"", "D, Q", "x++y", "~D, DF, F, w"})
            QVERIFY2(!MugenExpressionChecker::isValidKeySequence(QString::fromLatin1(bad)), bad);

        for (const char* ok : {"", "  ", "~D, DF, F, x", "w", "d+m", "a|b|c", "/30F, *$D, >~15UL, N", "s"})
            QVERIFY2(MugenExpressionChecker::isValidIkemenKeySequence(QString::fromLatin1(ok)), ok);
        for (const char* bad : {"A", "df", "a+b|c", "x, , y", "D, Q", "x++y", "DFx"})
            QVERIFY2(!MugenExpressionChecker::isValidIkemenKeySequence(QString::fromLatin1(bad)), bad);
    }

    // Ikemen GO allows blank commands and has more buttons. Without a version either engine's form is fine.
    void commandsByVersion()
    {
        SyntaxDatabase db;
        QVERIFY(db.loadFromData("<syntax><file type=\"command\"><block type=\"Command\">"
                                "<param name=\"name\" type=\"string\" required=\"true\"/>"
                                "<param name=\"command\" type=\"keyseq\" required=\"true\"/></block></file></syntax>"));
        auto messages = [&db](const char* command, const char* version) {
            QStringList out;
            const QString text = QStringLiteral("[Command]\nname = \"x\"\ncommand = %1\n").arg(QLatin1String(command));
            for (const Issue& i : validateMugenCode(db, QStringLiteral("command"), QLatin1String(version), text))
                out << i.message;
            return out;
        };
        QCOMPARE(messages("", "1.1"), QStringList{"Empty command"});
        QCOMPARE(messages("", "ikemen"), QStringList());
        QCOMPARE(messages("", ""), QStringList());
        QCOMPARE(messages("w", "1.1"), QStringList{"Invalid command element 'w'"});
        QCOMPARE(messages("w", "ikemen"), QStringList());
        QCOMPARE(messages("w", ""), QStringList());
        QCOMPARE(messages("x+Y", "1.1"), QStringList());
        QCOMPARE(messages("x+Y", "ikemen"), QStringList{"Invalid command element 'x+Y'"});
        QCOMPARE(messages("x+Y", ""), QStringList());
    }

    void validateCnsFile()
    {
        const QString cns = QStringLiteral("[Data]\n"
                                           "life = 1000\n"
                                           "attack = 100\n"
                                           "power = 3000 ; unknown in this database\n"
                                           "IntPersistIndex = 60\n"
                                           "[Velocity]\n"
                                           "walk.fwd = 2.4, 0\n"
                                           "jump.neu = 0,-8.4, 9\n"
                                           "[Statedef 200]\n"
                                           "type = S\n"
                                           "movetype = Q\n"
                                           "velset = 0, 0\n"
                                           "[State 200, 1]\n"
                                           "type = ChangeState\n"
                                           "trigger1 = AnimTime = 0\n"
                                           "value = 0\n"
                                           "ctrl = 1\n"
                                           "[State 200, 2]\n"
                                           "type = ChangeStat\n"
                                           "trigger1 = 1\n"
                                           "[State 200, 3]\n"
                                           "type = HitDef\n"
                                           "trigger1 = Time = 0\n"
                                           "attr = S, NA\n"
                                           "hitflag = MAF\n"
                                           "guardflag = MA\n"
                                           "damage = 30, 5\n"
                                           "sparkno = S2\n"
                                           "priority = 4, Hit\n"
                                           "animtype = Med\n"
                                           "[State 200, 4]\n"
                                           "type = VarSet\n"
                                           "triggerall = Var(1) > 0\n"
                                           "trigger1 = Time > 1\n"
                                           "trigger2 = 1\n"
                                           "var(5) = Var(5) + 1\n"
                                           "[State 200, 5]\n"
                                           "type = ChangeState\n"
                                           "value = 0\n"
                                           "[State 200, 6]\n"
                                           "type = Width\n"
                                           "trigger1 = 1\n"
                                           "value = 10, 10\n"
                                           "[Unknown Section]\n"
                                           "x = 1\n");
        const IssueList issues = validateMugenCode(m_db, QStringLiteral("state"), QStringLiteral("1.0"), cns);
        QStringList messages;
        for (const Issue& i : issues)
            messages << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
        const QStringList expected = {
            "4: Unknown parameter 'power' for 'Data' block",
            "5: Invalid parameter for current project version",
            "8: Too many values for parameter 'jump.neu' (2 at most)",
            "11: Unknown keyword 'Q'",
            "19: Unknown type 'ChangeStat'",
            "37: Missing parameter 'trigger1'",
            "40: Block deprecated in M.U.G.E.N 1.0",
            "44: Unknown block header",
        };
        QStringList sortedMessages = messages;
        QStringList sortedExpected = expected;
        sortedMessages.sort();
        sortedExpected.sort();
        QVERIFY2(sortedMessages == sortedExpected, qPrintable(sortedMessages.join(QStringLiteral(" | "))));
    }

    void validateCmdFile()
    {
        const QString cmd = QStringLiteral("[Command]\nname = \"QCF_x\"\ncommand = ~D, DF, F, x\ntime = 15\n"
                                           "[Command]\nname = \"bad\"\ncommand = D, Q\n"
                                           "[Statedef -1]\n"
                                           "[State -1, Combo]\ntype = ChangeState\nvalue = 1000\n"
                                           "triggerall = Command = \"QCF_x\"\ntrigger1 = StateType = S && Ctrl\n");
        const IssueList issues = validateMugenCode(m_db, QStringLiteral("command"), QStringLiteral("1.1"), cmd);
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.first().line, 6);
        QVERIFY(issues.first().message.startsWith(QStringLiteral("Invalid command element")));
    }

    void outline()
    {
        const QString cns = QStringLiteral("[Data]\nlife = 1000\n[ja.Quotes]\nvictory1 = \"x\"\n"
                                           "; Lose by Time Over\n[Statedef 170]\ntype = S\n"
                                           "[State 170, 1]\ntype = ChangeAnim\ntrigger1 = 1\n\n"
                                           ";-------\n[Statedef 180]\n\n[Statedef -3]\n");
        const Outline tree = mugenOutline(cns, &m_db, QStringLiteral("state"));
        QStringList texts;
        for (const OutlineNode& node : tree)
            texts << node.text;
        QCOMPARE(texts, (QStringList{"Data", "Quotes [ja]", "170 - Lose by Time Over", "180", "-3"}));
        QCOMPARE(tree[1].icon, QStringLiteral("st_quote"));
        QCOMPARE(tree[2].icon, QStringLiteral("st_s"));
        QCOMPARE(tree[2].line, 5);
        QCOMPARE(tree[2].children.size(), 1);
        QCOMPARE(tree[2].children[0].text, QStringLiteral("170 - 1"));
        QCOMPARE(tree[2].children[0].children.size(), 2);
        QCOMPARE(tree[2].children[0].children[1].text, QStringLiteral("trigger1"));
        QCOMPARE(tree[2].children[0].children[1].icon, QStringLiteral("code_bool"));
        QVERIFY(tree[3].icon.isEmpty());
        QCOMPARE(tree[0].children.first().text, QStringLiteral("life"));
        QCOMPARE(tree[0].children.first().icon, QStringLiteral("code_int"));

        const QString cmd = QStringLiteral("[Remap]\nx = x\n[Defaults]\ncommand.time = 15\n"
                                           "[Command]\nname = \"QCF_x\"\ncommand = ~D, DF, F, x\n"
                                           "[Command]\nname = \"holdfwd\"\ncommand = /$F\n[Statedef -1]\n");
        const Outline commands = mugenOutline(cmd);
        texts.clear();
        for (const OutlineNode& node : commands)
            texts << node.text;
        QCOMPARE(texts, (QStringList{"Remap", "Defaults", "Commands", "-1"}));
        QCOMPARE(commands[2].children.size(), 2);
        QCOMPARE(commands[2].children[0].text, QStringLiteral("QCF_x"));
        QCOMPARE(commands[2].children[0].children.size(), 2);
        QCOMPARE(commands[2].children[0].icon, QStringLiteral("st_command"));
        QCOMPARE(commands[2].children[1].line, 7);
    }

    void ikemenOverlay()
    {
        SyntaxDatabase db;
        QVERIFY(db.loadFromData(kSyntax));
        QVERIFY(db.mergeFromData(
            "<syntax engine=\"ikemen\"><file type=\"state\">"
            "<block type=\"State>MapSet\" minver=\"ikemen\" "
            "doc=\"https://github.com/ikemen-engine/Ikemen-GO/wiki/P#m\">"
            "<param name=\"map\" type=\"any\" minver=\"ikemen\"/><param name=\"value\" type=\"any\" minver=\"ikemen\"/>"
            "</block>"
            "<block type=\"State>ChangeState\"><param name=\"redirectid\" type=\"any\" minver=\"ikemen\"/></block>"
            "</file><trigger name=\"AILevelF\" type=\"any\" minver=\"ikemen\"/></syntax>"));
        QCOMPARE(db.trigger(QStringLiteral("ailevelf"))->minver, QStringLiteral("ikemen"));
        const QString cns = QStringLiteral("[State 200, 1]\ntype = MapSet\ntrigger1 = AILevelF > 0\n"
                                           "map = \"x\"\nvalue = anything (1, 2\n"
                                           "[State 200, 2]\ntype = ChangeState\ntrigger1 = AILevelF(1, \"a\") = 1\n"
                                           "redirectid = 3\nvalue = 0\n");
        auto messages = [&](const QString& version) {
            QStringList out;
            for (const Issue& i : validateMugenCode(db, QStringLiteral("state"), version, cns))
                out << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            out.sort();
            return out;
        };
        QCOMPARE(messages(QStringLiteral("1.1")),
                 (QStringList{"1: Only Ikemen GO has 'MapSet'", "3: Only Ikemen GO has the trigger 'AILevelF'",
                              "8: Only Ikemen GO has the trigger 'AILevelF'",
                              "9: Only Ikemen GO has the parameter 'redirectid'"}));
        QCOMPARE(messages(QStringLiteral("ikemen")), QStringList());
    }

    void shippedIkemenOverlay()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax-ikemen.xml")));
        QVERIFY(db.trigger(QStringLiteral("Time")));
        QVERIFY(db.isConst(QStringLiteral("const"), QStringLiteral("data.dizzypoints")));
        auto messages = [&db](const char* type, const char* version, const char* text) {
            QStringList out;
            for (const Issue& i :
                 validateMugenCode(db, QLatin1String(type), QLatin1String(version), QLatin1String(text)))
                out << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            return out;
        };
        const char* def = "[Info]\nname = \"x\"\nikemenversion = 1.0\n"
                          "[Files]\ncmd = x.cmd\ncns = x.cns\nst = x.cns\nsprite = x.sff\nanim = x.air\n";
        const char* cns = "[Data]\nlife = 1000\ndizzypoints = 1000\n"
                          "[Statedef 200]\ntype = S\n"
                          "[State 200, 1]\ntype = MapSet\ntrigger1 = AILevelF > 0\nmap = \"m\"\nvalue = 1\n"
                          "[State 200, 2]\ntype = ChangeState\ntrigger1 = Const(data.dizzypoints) > 0\nvalue = 0\n";
        const char* stage =
            "[Info]\nname = \"s\"\nikemenversion = 1.0\n[Reflection]\nintensity = 64\ncolor = 0, 0, 0\n";
        QCOMPARE(messages("char", "ikemen", def), QStringList());
        QCOMPARE(messages("state", "ikemen", cns), QStringList());
        QCOMPARE(messages("stage", "ikemen", stage), QStringList());
        QVERIFY(messages("char", "1.1", def)
                    .contains(QStringLiteral("3: Only Ikemen GO has the parameter 'ikemenversion'")));
        const QStringList state11 = messages("state", "1.1", cns);
        QVERIFY(state11.contains(QStringLiteral("3: Only Ikemen GO has the parameter 'dizzypoints'")));
        QVERIFY(state11.contains(QStringLiteral("6: Only Ikemen GO has 'MapSet'")));
        QVERIFY(state11.contains(QStringLiteral("8: Only Ikemen GO has the trigger 'AILevelF'")));
        QVERIFY(
            messages("stage", "1.1", stage).contains(QStringLiteral("6: Only Ikemen GO has the parameter 'color'")));
    }

    void typoFixes()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        const QString cns = QStringLiteral("[Statedef 200]\ntype = S\n"
                                           "[State 200, a]\ntype = HitDef\ntrigger1 = Tiem > 3\npausetim = 1, 1\n"
                                           "[State 200, b]\ntype = ChangeStat\ntrigger1 = 1\nvalue = 0\n");
        QStringList found;
        for (const Issue& issue : validateMugenCode(db, QStringLiteral("state"), QStringLiteral("1.1"), cns)) {
            if (!issue.fix.isEmpty())
                found << QStringLiteral("%1:%2 %3").arg(issue.line + 1).arg(issue.column).arg(issue.fix);
        }
        found.sort();
        QCOMPARE(found, (QStringList{"5:11 Time", "6:0 pausetime", "8:7 ChangeState"}));
    }

    void ikemenRedirects()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax-ikemen.xml")));
        const QString cns = QStringLiteral("[Statedef 200]\ntype = S\n[State 200, a]\ntype = ChangeState\n"
                                           "trigger1 = Player(2), Life > 0\ntrigger2 = StateOwner, StateNo = 200\n"
                                           "trigger3 = PlayerIndex(1), Life > 0\n"
                                           "trigger4 = Target(-1, 1), Life > 0 && Helper(5, 0), Var(1)\n"
                                           "trigger5 = TeamMode = Tag\nvalue = 0\n");
        auto messages = [&](const char* version) {
            QStringList out;
            for (const Issue& i : validateMugenCode(db, QStringLiteral("state"), QLatin1String(version), cns))
                out << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            return out;
        };
        QCOMPARE(messages("ikemen"), QStringList());
        QCOMPARE(messages("1.1"), (QStringList{"5: Only Ikemen GO has the redirection 'Player'",
                                               "6: Only Ikemen GO has the redirection 'StateOwner'",
                                               "7: Only Ikemen GO has the redirection 'PlayerIndex'",
                                               "8: Unbalanced parentheses", "9: Unknown keyword 'Tag'"}));
    }

    void ikemenOverrides()
    {
        QTemporaryDir dir;
        QFile overlay(dir.filePath(QStringLiteral("overlay.xml")));
        QVERIFY(overlay.open(QIODevice::WriteOnly));
        overlay.write("<syntax><file type=\"state\">"
                      "<block type=\"State>Explod\"><param name=\"pos\" type=\"exp3f\"/></block>"
                      "<block type=\"State>DevThing\" minver=\"ikemendev\"><param name=\"value\" type=\"int\"/></block>"
                      "</file><trigger name=\"Pos\" type=\"keyword\" list=\"X,Y,Z\"/></syntax>");
        overlay.close();
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(overlay.fileName()));
        const QString cns =
            QStringLiteral("[Statedef 0]\n"
                           "[State 0, a]\ntype = Explod\ntrigger1 = Pos Z > 0\nanim = 0\npos = 1.5, 2, 3\n"
                           "[State 0, b]\ntype = DevThing\ntrigger1 = 1\nvalue = 1\n");
        auto messages = [&](const char* version) {
            QStringList out;
            for (const Issue& i : validateMugenCode(db, QStringLiteral("state"), QLatin1String(version), cns))
                out << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            return out;
        };
        const QStringList mugen = messages("1.1");
        QVERIFY2(mugen.filter(QStringLiteral("4: ")).size() == 1, qPrintable(mugen.join(" | "))); // Pos Z
        QVERIFY2(!mugen.filter(QStringLiteral("6: ")).isEmpty(), qPrintable(mugen.join(" | ")));  // pos values
        const QStringList ikemen = messages("ikemen");
        QVERIFY2(ikemen == QStringList{"7: Only Ikemen GO builds newer than 1.0 have 'DevThing'"},
                 qPrintable(ikemen.join(" | ")));
        QCOMPARE(messages("ikemendev"), QStringList());
        QVERIFY(SyntaxDatabase::isIkemen(QStringLiteral("ikemendev")));
        QVERIFY(!SyntaxDatabase::isIkemen(QStringLiteral("1.1")));
    }

    // Ikemen GO characters name constants of their own in [Constants] and the engine's data/common.const.
    void ikemenConstants()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax-ikemen.xml")));
        const QString cns = QStringLiteral("[Constants]\nMyState = 1000\n[Statedef const(MyState)]\ntype = S\n"
                                           "[State 0, a]\ntype = ChangeState\ntrigger1 = Const(StateDizzy) > 0\n"
                                           "value = const(MyState)\n");
        auto messages = [&](const char* version) {
            QStringList out;
            for (const Issue& i : validateMugenCode(db, QStringLiteral("state"), QLatin1String(version), cns))
                out << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            return out;
        };
        const QStringList ikemen = messages("ikemen");
        QVERIFY2(ikemen.isEmpty(), qPrintable(ikemen.join(QStringLiteral(" | "))));
        QVERIFY(messages("1.1").contains(QStringLiteral("7: Unknown constant 'StateDizzy'")));
    }

    void matchingRules()
    {
        SyntaxDatabase db;
        QVERIFY(db.loadFromData(R"(<syntax>
  <file type="stage">
    <block type="Info"><param name="name" type="string"/><param name="displayname" type="string" minver="1.0"/></block>
    <block type="BGDef"><param name="spr" type="file"/></block>
    <block type="BG>Normal"><param name="spriteno" type="int2"/><param name="start" type="float2"/></block>
    <block type="BG>Parallax:Normal"><param name="xscale" type="float2"/></block>
    <block type="BGCtrlDef"><param name="looptime" type="int"/></block>
    <block type="BGCtrl>Visible"><param name="value" type="int"/></block>
  </file>
  <file type="storyboard">
    <block type="SceneDef"><param name="spr" type="file"/></block>
    <block type="Scene"><param name="end.time" type="int"/><param name="bg.name" type="string"/></block>
    <block type="BG*Def:stage.BGDef"/>
    <block type="BG*>Normal:stage.BG.Normal"/>
    <block type="BG*CtrlDef:stage.BGCtrlDef"/>
    <block type="BG*Ctrl>Visible:stage.BGCtrlDef.Visible"/>
  </file>
  <file type="font">
    <block type="Def"><param name="type" type="keyword" list="bitmap"/><param name="size" type="int2"/></block>
    <block type="Def>TrueType"><param name="file" type="file"/></block>
    <block type="Credits" raw="true"/>
  </file>
  <file type="state">
    <block type="Quotes"><param name="victory*" type="string"/></block>
    <block type="State>HitDef"><param name="priority" type="expkeyword" list="Hit,Miss,Dodge"/>
      <param name="p2getp1state" type="keyword" list="Yes,No"/><param name="ground.type" type="keyword" list="High,Low,Trip"/>
      <param name="posttype" type="keyword" list="P1,P2,Front"/></block>
    <block type="State>HitOverride"><param name="attr" type="hitattr"/></block>
  </file>
</syntax>)"));
        auto messages = [&db](const QString& fileType, const QString& version, const QString& text) {
            QStringList list;
            for (const Issue& i : validateMugenCode(db, fileType, version, text))
                list << QStringLiteral("%1: %2").arg(i.line + 1).arg(i.message);
            return list;
        };

        // The most literal characters win, so [BG0Def] is a BG*Def.
        QCOMPARE(db.sectionFor("storyboard", "BG0Def"), QStringLiteral("BG*Def"));
        QCOMPARE(db.sectionFor("storyboard", "BG0CtrlDef"), QStringLiteral("BG*CtrlDef"));
        QCOMPARE(db.sectionFor("storyboard", "BG0 sky"), QStringLiteral("BG*"));
        QVERIFY(!db.isTypedSection("storyboard", "BG0Def"));
        const SyntaxBlock* visible = db.findBlock("storyboard", "BG0Ctrl blink", "visible");
        QVERIFY(visible);
        QVERIFY(db.param("storyboard", *visible, "value"));
        QVERIFY(db.param("storyboard", *db.findBlock("storyboard", "BG0 sky", "normal"), "spriteno"));
        QVERIFY(db.param("stage", *db.findBlock("stage", "BG far", "parallax"), "spriteno"));

        QCOMPARE(messages("stage", "1.0", "[BGDef]\nspr = a.sff\n[BG a]\ntype = norm\nspriteno = 0,0\n"),
                 QStringList());
        QCOMPARE(messages("font", "1.0", "[Def]\ntype = truetype font\nfile = arial.ttf\n"), QStringList());
        QCOMPARE(messages("font", "1.0", "[Def]\ntype = bitmap\nsize = 8,8\n"), QStringList());
        QCOMPARE(messages("font", "1.0", "[Def]\nsize = 8,8\n"), QStringList());
        QCOMPARE(messages("stage", "1.0", "[BG a]\ntype = n\n"), QStringList());
        QCOMPARE(messages("stage", "1.0", "[BG a]\ntype = x\n"), QStringList{"2: Unknown type 'x'"});
        QCOMPARE(messages("stage", "1.0", "[BG a]\ntype = normal\ntype = normal\n"),
                 QStringList{"3: Duplicate parameter 'type' on group 'BG a'"});
        QCOMPARE(messages("state", "1.0", "[State 0]\ntype = Hit\ntrigger1 = 1\n"),
                 QStringList{"2: Unknown type 'Hit'"});

        QCOMPARE(messages("font", "1.0", "[Credits]\nAnything goes here\nkey = value\n"), QStringList());
        QCOMPARE(messages("state", "1.0", "[ja.Quotes]\nvictory1 = \"x\"\n"), QStringList());

        QCOMPARE(messages("state", "1.0",
                          "[State 0]\ntype = HitDef\ntrigger1 = 1\npriority = 3\n[State 0]\ntype = HitDef\n"
                          "trigger1 = 1\npriority = 3, Miss\np2getp1state = Y\nground.type = Hi\n"),
                 QStringList());
        QCOMPARE(messages("state", "1.0", "[State 0]\ntype = HitDef\ntrigger1 = 1\nposttype = P\npriority = 1, Q\n"),
                 (QStringList{"4: Unknown keyword 'P'", "5: Unknown keyword 'Q'"}));

        const QString story = QStringLiteral("[SceneDef]\nspr = s.sff\n[Scene 0]\nbg.name = Intro\nend.time = 10\n"
                                             "[IntroDef]\nspr = s.sff\n[Intro sky]\ntype = normal\nspriteno = 1,0\n"
                                             "[IntroCtrlDef]\nlooptime = 10\n[IntroCtrl 1]\ntype = visible\n"
                                             "value = 0\n");
        QCOMPARE(messages("storyboard", "1.0", story), QStringList());

        const QString info = QStringLiteral("[Info]\nname = \"x\"\ndisplayname = \"y\"\n");
        QCOMPARE(messages("stage", "winbeta", info), QStringList{"3: Invalid parameter for current project version"});
        QCOMPARE(validateMugenCode(db, "stage", "winbeta", info).first().severity, Issue::Severity::Warning);
        QCOMPARE(messages("stage", QString(), info), QStringList());
    }
    void variables()
    {
        QString text = QStringLiteral("[Data]\nlife = 1000\n\n"
                                      ";Kung Fu Throw - Throwing the opponent\n[Statedef 810]\ntype = S\n"
                                      "[State 810, 1]\ntype = VarSet\ntrigger1 = !var(2)\nv = 2\n"
                                      "[State 810, 2]\ntype = Null\ntrigger1 = var(2) = 1\ntrigger2 = (var(2) := 3)\n");
        const char* forms[][3] = {
            {"9201 fv param", "VarSet", "fv = 3"},
            {"9202 fvar index", "VarSet", "fvar(4) = 1.5"},
            {"9203 sysvar index", "VarSet", "sysvar(1) = 1"},
            {"9204 sysfvar index", "VarSet", "sysfvar(2) = 1"},
            {"9205 v param", "VarSet", "v = 11"},
            {"9206 var index", "VarSet", "var(12) = 1"},
            {"9207 assign op", "Null", "trigger1 = (var(13) := 4)"},
            {"9208 read", "Null", "trigger1 = var(14) = 1"},
            {"9209 VarAdd v", "VarAdd", "v = 15"},
            {"9210 VarRandom v", "VarRandom", "v = 16"},
            {"9211 fvar assign op", "Null", "trigger1 = (fvar(17) := 1.0)"},
            {"9212 ParentVarSet v", "ParentVarSet", "v = 18"},
            {"9213 out of range", "VarSet", "var(70) = 1"},
            {"9214 ParentVarAdd fv", "ParentVarAdd", "fv = 19"},
            {"9215 sysvar assign", "Null", "trigger1 = (sysvar(0) := 1) ; var(20) := 1 is a comment"},
        };
        for (const auto& form : forms) {
            const QString name = QString::fromLatin1(form[0]);
            text += QStringLiteral(";M4 %1\n[Statedef %2]\ntype = A\n[State %2, 1]\ntype = %3\ntrigger1 = 1\n%4\n")
                        .arg(name, name.left(4), QString::fromLatin1(form[1]), QString::fromLatin1(form[2]));
        }
        text += QStringLiteral("[Statedef 9300]\n[State 9300, 1]\ntype = VarSet\nv = 21\n"
                               "[Quotes]\nvictory1 = \"var(22) := 1\"\n");

        const VariableUsage usage = Mugen::scanVariables(text);
        QCOMPARE(usage.integers.size(), 60);
        QCOMPARE(usage.floats.size(), 40);
        auto numbers = [](const QList<VariableUser>& users) {
            QStringList list;
            for (const VariableUser& user : users)
                list << user.number;
            return list.join(QLatin1Char(','));
        };
        QStringList integers, floats;
        for (int slot = 0; slot < 60; ++slot) {
            if (!usage.integers[slot].isEmpty())
                integers << QStringLiteral("%1=%2").arg(slot).arg(numbers(usage.integers[slot]));
        }
        for (int slot = 0; slot < 40; ++slot) {
            if (!usage.floats[slot].isEmpty())
                floats << QStringLiteral("%1=%2").arg(slot).arg(numbers(usage.floats[slot]));
        }
        QCOMPARE(integers,
                 (QStringList{"2=810", "11=9205", "12=9206", "13=9207", "15=9209", "16=9210", "18=9212", "21=9300"}));
        QCOMPARE(floats, (QStringList{"3=9201", "4=9202", "17=9211", "19=9214"}));

        const VariableUser& throwState = usage.integers[2].first();
        QCOMPARE(throwState.name, QStringLiteral("Kung Fu Throw - Throwing the opponent"));
        QCOMPARE(throwState.icon, QStringLiteral("st_s"));
        QCOMPARE(throwState.line, 4);
        QCOMPARE(usage.floats[3].first().name, QStringLiteral("M4 9201 fv param"));
        QCOMPARE(usage.floats[3].first().icon, QStringLiteral("st_a"));
        QVERIFY(usage.integers[21].first().name.isEmpty());

        QString crlf = text;
        crlf.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
        QCOMPARE(Mugen::scanVariables(crlf).integers[2].first().name, throwState.name);
    }

    void variablesKfm()
    {
        QFile file(qEnvironmentVariable("OFS_CORPUS_KFM") + QStringLiteral("/kfm.cns"));
        if (qEnvironmentVariableIsEmpty("OFS_CORPUS_KFM") || !file.open(QIODevice::ReadOnly))
            QSKIP("OFS_CORPUS_KFM is not set");
        const VariableUsage usage = Mugen::scanVariables(QString::fromLatin1(file.readAll()));
        for (int slot = 0; slot < 60; ++slot)
            QCOMPARE(usage.integers[slot].size(), slot == 2 ? 1 : 0);
        for (int slot = 0; slot < 40; ++slot)
            QVERIFY(usage.floats[slot].isEmpty());
        QCOMPARE(usage.integers[2].first().caption(), QStringLiteral("810 - Kung Fu Throw - Throwing the opponent"));
    }
};

QTEST_GUILESS_MAIN(MugenSyntaxTest)
#include "MugenSyntaxTest.moc"
