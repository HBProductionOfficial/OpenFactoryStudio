#include "engines/mugen/MugenReferences.h"
#include "engines/mugen/MugenEngine.h"

#include "core/project/Project.h"
#include "core/syntax/Issue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>

#include <algorithm>
#include <climits>
#include <memory>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

using Kind = CodeReference::Kind;

void writeFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

CodeReference at(const QTextDocument& doc, const QString& word)
{
    const int position = int(doc.toPlainText().indexOf(word));
    return position < 0 ? CodeReference() : referenceAt(doc, position + int(word.size()) / 2);
}

} // namespace

class MugenReferencesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void airFrames()
    {
        QTextDocument doc(QStringLiteral("[Begin Action 200]\n"
                                         "Clsn2: 1\n"
                                         " Clsn2[0] = -10, 0, 10, -70\n"
                                         "200,1, 0,0, 5\n"
                                         "-1,0, 0,0, 5\n"));
        CodeReference ref = at(doc, QStringLiteral("200,1"));
        QCOMPARE(int(ref.kind), int(Kind::Sprite));
        QCOMPARE(ref.number, 200);
        QCOMPARE(ref.index, 1);
        QCOMPARE(doc.toPlainText().mid(ref.start, ref.end - ref.start), QStringLiteral("200,1"));
        QVERIFY(!at(doc, QStringLiteral("-1,0")).isValid());
        QVERIFY(!at(doc, QStringLiteral("5\n-1")).isValid());
        QVERIFY(!at(doc, QStringLiteral("-10")).isValid());

        // Find references looks at every frame of a file, only inside actions.
        const QList<TextReference> frames =
            frameSprites(doc.toPlainText() + QStringLiteral("\n[Info]\n300,0\n[Begin Action 5]\n 9, 2, 0,0, 1\n"));
        QCOMPARE(frames.size(), 2);
        QCOMPARE(frames.at(0).line, 3);
        QCOMPARE(frames.at(0).reference.number, 200);
        QCOMPARE(frames.at(0).reference.start, 0);
        QCOMPARE(frames.at(1).line, 9);
        QCOMPARE(frames.at(1).reference.number, 9);
        QCOMPARE(frames.at(1).reference.index, 2);
        QCOMPARE(frames.at(1).reference.start, 1);
    }

    void states()
    {
        QTextDocument doc(QStringLiteral("; Light punch\n"
                                         "[Statedef 200]\n"
                                         "anim = 210\n"
                                         "[State 200, go]\n"
                                         "type = ChangeState\n"
                                         "trigger1 = StateNo = 205 && enemy, StateNo = 5000 && root,stateno = 206\n"
                                         "value = 220 ; next\n"
                                         "[State 200, hit]\n"
                                         "type = HitDef\n"
                                         "p2stateno = 5030\n"
                                         "[State 200, sum]\n"
                                         "type = ChangeState\n"
                                         "value = 220 + var(1)\n"));
        CodeReference ref = at(doc, QStringLiteral("220 ;"));
        QCOMPARE(int(ref.kind), int(Kind::State));
        QCOMPARE(ref.number, 220);
        QCOMPARE(doc.toPlainText().mid(ref.start, ref.end - ref.start), QStringLiteral("220"));
        QCOMPARE(at(doc, QStringLiteral("205")).number, 205);
        QVERIFY(!at(doc, QStringLiteral("5000")).isValid()); // the enemy's state
        QCOMPARE(at(doc, QStringLiteral("206")).number, 206);
        QCOMPARE(at(doc, QStringLiteral("5030")).number, 5030);
        QVERIFY(!at(doc, QStringLiteral("220 +")).isValid()); // not a plain number

        ref = at(doc, QStringLiteral("200]"));
        QCOMPARE(int(ref.kind), int(Kind::State));
        QVERIFY(ref.definition);
        ref = at(doc, QStringLiteral("210"));
        QCOMPARE(int(ref.kind), int(Kind::Animation));
        QCOMPARE(ref.number, 210);
        QVERIFY(!at(doc, QStringLiteral("Light")).isValid());
    }

    void animationsSoundsAndCommands()
    {
        QTextDocument doc(QStringLiteral("[State 0, a]\ntype = ChangeAnim\nvalue = 5\n"
                                         "trigger1 = Anim = 7 || SelfAnimExist(8) || p2, Anim = 9\n"
                                         "trigger2 = command = \"QCF_x\"\n"
                                         "[State 0, b]\ntype = PlaySnd\nvalue = F5, 2\n"
                                         "[State 0, c]\ntype = PlaySnd\nvalue = 6,3\n"
                                         "[State 0, d]\ntype = HitDef\nhitsound = S10, 4\nguardsound = 11, 0\n"
                                         "sparkno = S7000\nguard.sparkno = 40\n"
                                         "[Command]\nname = \"QCF_x\"\ncommand = ~D, DF, F, x\n"));
        QCOMPARE(at(doc, QStringLiteral("5\n")).number, 5);
        QCOMPARE(int(at(doc, QStringLiteral("7 ")).kind), int(Kind::Animation));
        QCOMPARE(at(doc, QStringLiteral("8)")).number, 8);
        QVERIFY(!at(doc, QStringLiteral("9\n")).isValid());

        CodeReference ref = at(doc, QStringLiteral("\"QCF_x\"\n["));
        QCOMPARE(int(ref.kind), int(Kind::Command));
        QCOMPARE(ref.name, QStringLiteral("QCF_x"));
        QVERIFY(!ref.definition);
        ref = at(doc, QStringLiteral("\"QCF_x\"\ncommand"));
        QVERIFY(ref.definition);
        QVERIFY(ref.sameTarget(at(doc, QStringLiteral("\"QCF_x\"\n["))));

        ref = at(doc, QStringLiteral("F5, 2"));
        QCOMPARE(int(ref.kind), int(Kind::Sound));
        QVERIFY(ref.common);
        QCOMPARE(doc.toPlainText().mid(ref.start, ref.end - ref.start), QStringLiteral("F5, 2"));
        ref = at(doc, QStringLiteral("6,3"));
        QVERIFY(!ref.common);
        QCOMPARE(ref.number, 6);
        QCOMPARE(ref.index, 3);
        // HitDef sounds and sparks are the fight data's unless S comes first.
        QVERIFY(!at(doc, QStringLiteral("S10, 4")).common);
        QVERIFY(at(doc, QStringLiteral("11, 0")).common);
        QVERIFY(!at(doc, QStringLiteral("S7000")).common);
        QVERIFY(at(doc, QStringLiteral("40")).common);
    }

    void stageSprites()
    {
        QTextDocument doc(QStringLiteral("[BG floor]\ntype = normal\nspriteno = 0, 1\n"
                                         "[BG fire]\ntype = anim\nactionno = 12\n"));
        CodeReference ref = at(doc, QStringLiteral("0, 1"));
        QCOMPARE(int(ref.kind), int(Kind::Sprite));
        QCOMPARE(ref.index, 1);
        QCOMPARE(int(at(doc, QStringLiteral("12")).kind), int(Kind::Animation));
    }

    void stageModel()
    {
        const QTextDocument doc(QStringLiteral("[BGdef]\nspr = stage.sff\nmodel = \"stage3d.glb\" ; the model\n"
                                               "[BG floor]\nmodel = other.glb\n"));
        const CodeReference ref = at(doc, QStringLiteral("stage3d"));
        QCOMPARE(int(ref.kind), int(Kind::Model));
        QCOMPARE(ref.name, QStringLiteral("stage3d.glb"));
        QCOMPARE(doc.toPlainText().mid(ref.start, ref.end - ref.start), ref.name);
        QCOMPARE(ref.caption(), QStringLiteral("3D model stage3d.glb"));
        QVERIFY(!at(doc, QStringLiteral("other")).isValid());
    }

    void wholeFiles()
    {
        const QString text = QStringLiteral("[Statedef 200]\n"
                                            "[State 200, a]\ntype = ChangeState\nvalue = 0\n"
                                            "; Walk\n[Statedef 20]\n"
                                            "[State 20, b]\ntype = ChangeState\ntrigger1 = StateNo = 0\nvalue = 200\n");
        const QList<TextReference> refs = textReferences(text);
        QStringList found;
        for (const TextReference& r : refs)
            found
                << QStringLiteral("%1:%2%3").arg(r.line).arg(r.reference.number).arg(r.reference.definition ? "d" : "");
        QCOMPARE(found, (QStringList{"0:200d", "3:0", "5:20d", "8:0", "9:200"}));

        QString name;
        QCOMPARE(findStatedef(text, 20, &name), 5);
        QCOMPARE(name, QStringLiteral("Walk"));
        QCOMPARE(findStatedef(text, 21), -1);

        const QString cmd =
            QStringLiteral("; Fireball\n[Command]\nname = \"QCF_x\"\ncommand = ~D, DF, F, x\ntime = 15\n"
                           "[Command]\nname = \"x\"\ncommand = x\n");
        QString keys;
        QCOMPARE(findCommand(cmd, QStringLiteral("QCF_x"), &keys, &name), 2);
        QCOMPARE(keys, QStringLiteral("~D, DF, F, x"));
        QCOMPARE(name, QStringLiteral("Fireball"));
        QCOMPARE(findCommand(cmd, QStringLiteral("x"), &keys), 6);
        QCOMPARE(findCommand(cmd, QStringLiteral("X")), -1); // names are case-sensitive
    }

    void triggersInValues()
    {
        const QString text = QStringLiteral("[Statedef 200]\n"
                                            "ctrl = anim = 240\n"
                                            "[State 200, a]\ntype = ChangeState\nvalue = ifelse(anim = 210, 0, 11)\n"
                                            "[State 200, b]\ntype = Null\ntrigger1 = PrevAnim = 220\n");
        QStringList found;
        for (const TextReference& r : textReferences(text)) {
            if (r.reference.kind == Kind::Animation)
                found << QStringLiteral("%1:%2%3")
                             .arg(r.line)
                             .arg(r.reference.number)
                             .arg(r.reference.fromTrigger ? "t" : "");
        }
        QCOMPARE(found, (QStringList{"1:240t", "4:210t", "7:220t"}));

        const QString zss = QStringLiteral("[StateDef 200; anim: ifelse(anim = 250, 1, 2);]\n"
                                           "changeState{value: ifelse(anim = 260, 0, 11)}\n");
        QStringList inZss;
        for (const TextReference& r : textReferences(zss)) {
            if (r.reference.kind == Kind::Animation && r.reference.fromTrigger)
                inZss << QString::number(r.reference.number);
        }
        QCOMPARE(inZss, (QStringList{"250", "260"}));
    }

    void variableValues()
    {
        const QString text =
            QStringLiteral("[Statedef 200]\n"
                           "[State 200, a]\ntype = Null\ntrigger1 = (var(6) := ifelse(time, 10, 20)) || 1\n"
                           "[State 200, b]\ntype = VarAdd\ntrigger1 = 1\nv = 5\nvalue = 10\n"
                           "[State 200, c]\ntype = VarRandom\ntrigger1 = 1\nv = 7\nrange = 3, 4\n"
                           "[State 200, d]\ntype = VarRangeSet\ntrigger1 = 1\nfirst = 8\nlast = 9\nvalue = 50\n"
                           "[State 200, e]\ntype = Null\ntrigger1 = (var(10) := var(11) * 10) || 1\n"
                           "[State 200, f]\ntype = VarSet\ntrigger1 = 1\nvar(11) = 3\n"
                           "[State 200, g]\ntype = Null\ntrigger1 = (var(12) := var(12) + 1) || 1\n"
                           "[State 200, h]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 1000 + var(6)\n"
                           "[State 200, i]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 1100 + var(7)\n"
                           "[State 200, j]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 1200 + var(9)\n"
                           "[State 200, k]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 1300 + var(12)\n"
                           "[State 200, l]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = var(10)\n");
        VariableValues values;
        for (int pass = 0; pass < 2; ++pass)
            addVariableValues(text, values);
        QVERIFY(values.value("var(5)").contains(INT_MIN));
        QCOMPARE(values.value("var(7)"), (QSet<int>{3, 4}));
        QCOMPARE(values.value("var(9)"), (QSet<int>{50}));
        QVERIFY(values.value("var(10)").contains(30)); // var(11) is set below it, so the second pass finds it
        QVERIFY(values.value("var(12)").contains(INT_MIN));
        QSet<int> animations;
        for (const CodeReference& ref : possibleReferences(text, &values)) {
            if (ref.kind == Kind::Animation)
                animations.insert(ref.number);
        }
        for (int number : {1010, 1020, 1103, 1104, 1250, 30, 1300})
            QVERIFY2(animations.contains(number), qPrintable(QString::number(number)));
        // var(12) counts, so 1300 + var(12) can't be worked out further.
        QVERIFY(!animations.contains(1301));
    }

    void expressionValues()
    {
        using Values::Kind;
        const auto of = [](const char* text, Kind kind = Kind::Animation, int state = -1,
                           const VariableValues* variables = nullptr) {
            const auto values = Values::of(QString::fromLatin1(text), {variables, state, kind});
            if (!values)
                return QStringLiteral("unknown");
            QList<int> sorted(values->cbegin(), values->cend());
            std::sort(sorted.begin(), sorted.end());
            QStringList out;
            for (int n : sorted)
                out << QString::number(n);
            return out.join(QLatin1Char(' '));
        };
        QCOMPARE(of("120 + (StateType = C) + (StateType = A) * 2"), QStringLiteral("120 121 122 123"));
        QCOMPARE(of("cond(numexplod(4906),1250,1200)"), QStringLiteral("1200 1250"));
        QCOMPARE(of("Ifelse(enemynear,Movetype=A&&enemynear, vel x>0 && random<150,115,110)"),
                 QStringLiteral("110 115"));
        QCOMPARE(of("180+random%2"), QStringLiteral("180 181"));
        QCOMPARE(of("1000+100*(power >= 500)"), QStringLiteral("1000 1100"));
        QCOMPARE(of("ifelse(anim = [10, 20), 5, 6)"), QStringLiteral("5 6"));
        QCOMPARE(of("ifelse(command = \"a,b\", 7, 8)"), QStringLiteral("7 8"));
        QCOMPARE(of("ifelse(helper(5), anim = 3, 9, 10)"), QStringLiteral("9 10"));
        // A plain Anim is an animation the code already plays, but no state number; Anim + 1 can't be followed.
        QCOMPARE(of("anim"), QString());
        QCOMPARE(of("anim", Kind::State), QStringLiteral("unknown"));
        QCOMPARE(of("anim + 1"), QStringLiteral("unknown"));
        QCOMPARE(of("ifelse(time > 3, anim, 200)"), QStringLiteral("200"));
        QCOMPARE(of("StateNo + 1", Kind::State, 1000), QStringLiteral("1001"));
        QCOMPARE(of("StateNo + 1", Kind::State), QStringLiteral("unknown"));
        QCOMPARE(of("1.5"), QStringLiteral("unknown"));
        QCOMPARE(of("299.99"), QStringLiteral("unknown"));
        QCOMPARE(of("2.00"), QStringLiteral("2"));
        // A remainder stays below what it divides by, whatever is divided.
        QCOMPARE(of("5100 + (anim % 3)"), QStringLiteral("5098 5099 5100 5101 5102"));
        // Variables start at 0.
        VariableValues values;
        values.insert(QStringLiteral("var(5)"), {3});
        values.insert(QStringLiteral("var(6)"), {Values::Any, 4});
        QCOMPARE(of("var(5)", Kind::Animation, -1, &values), QStringLiteral("0 3"));
        QCOMPARE(of("var(7)", Kind::Animation, -1, &values), QStringLiteral("0"));
        QCOMPARE(of("var(6)", Kind::Animation, -1, &values), QStringLiteral("unknown"));
        // Too deep to follow, without running out of stack.
        QCOMPARE(
            of(qPrintable(QString(1000, QLatin1Char('(')) + QStringLiteral("1") + QString(1000, QLatin1Char(')')))),
            QStringLiteral("unknown"));
        QCOMPARE(of(qPrintable(QString(100000, QLatin1Char('-')) + QStringLiteral("5"))), QStringLiteral("unknown"));
        QCOMPARE(of("200 +"), QStringLiteral("unknown"));
        QCOMPARE(of("anim * 2"), QStringLiteral("unknown"));
        QCOMPARE(of("anim + 10"), QStringLiteral("unknown")); // without a place for the 10
        QSet<int> offsets;
        const auto counted =
            Values::of(QStringLiteral("ifelse(x, anim + 10, 200)"), {nullptr, -1, Kind::Animation}, &offsets);
        QVERIFY(counted && *counted == QSet<int>{200});
        QCOMPARE(offsets, QSet<int>{10});
        offsets.clear();
        QVERIFY(Values::of(QStringLiteral("root, stateno + 1"), {nullptr, 300, Kind::State}, &offsets));
        QCOMPARE(offsets, QSet<int>{1}); // the root's state, not 300
        QCOMPARE(of("root, anim"), QString());
        QCOMPARE(of("enemynear, anim"), QStringLiteral("unknown"));
        QCOMPARE(of("s7010 + 10*(random%3)"), QStringLiteral("7010 7020 7030"));
        QCOMPARE(of("f300"), QString());
        QCOMPARE(of("ifelse((GetHitVar(groundtype) = 1),5000,5010) + GetHitVar(animtype)"),
                 QStringLiteral("5000 5001 5002 5003 5004 5005 5010 5011 5012 5013 5014 5015"));
        QCOMPARE(of("26121 + time%2"), QStringLiteral("26120 26121 26122"));
        QCOMPARE(of("714+floor(5*random/1000.0)"), QStringLiteral("713 714 715 716 717 718"));
        QCOMPARE(of("GetHitVar(xvel)"), QStringLiteral("unknown"));
    }

    void variableChains()
    {
        const VariableValues values = Mugen::variableValues(
            {QStringLiteral("[Statedef 200]\n"
                            "[State 200, a]\ntype = Null\ntrigger1 = (var(3) := var(2) + 1000) || 1\n"
                            "[State 200, b]\ntype = Null\ntrigger1 = (var(2) := var(1)) || 1\n"
                            "[State 200, c]\ntype = Null\ntrigger1 = (var(1) := 5) || 1\n"
                            "[State 200, d]\ntype = VarSet\ntrigger1 = 1\nv = 8\nvalue = random%3\n"
                            "[State 200, e]\ntype = Null\ntrigger1 = (var(9) := var(10) + 1) || 1\n"
                            "[State 200, f]\ntype = VarSet\ntrigger1 = 1\nv = 10\nvalue = var(9)\n"
                            "[State 200, g]\ntype = VarSet\ntrigger1 = 1\nv = 11\nvalue = StateNo\n"
                            "[State 200, h]\ntype = VarSet\ntrigger1 = 1\nv = 12\nvalue = anim\n"
                            "[State 200, i]\ntype = VarSet\ntrigger1 = 1\nv = 13\nvalue = anim + 1\n")});
        QVERIFY(values.value("var(3)").contains(1005));
        QCOMPARE(values.value("var(8)"), (QSet<int>{0, 1, 2}));
        QVERIFY(values.value("var(9)").contains(Values::Any)); // they count each other up
        QCOMPARE(values.value("var(11)"), QSet<int>{200});
        QCOMPARE(values.value("var(12)"), QSet<int>{Values::CurrentAnimation});
        QVERIFY(values.value("var(13)").contains(Values::Any));
        // VarSet v = var(1) may set any variable.
        VariableValues picked;
        addVariableValues(QStringLiteral("[State 0, a]\ntype = VarSet\ntrigger1 = 1\nv = var(1)\nvalue = 3\n"), picked);
        QVERIFY(picked.value("*").contains(Values::Any));
        QVERIFY(!Values::of(QStringLiteral("var(4)"), {&picked, -1, Values::Kind::Animation}));
    }

    void unknownValues()
    {
        const QString text = QStringLiteral("[Statedef 200]\n"
                                            "[State 200, a]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = anim + 1\n"
                                            "[State 200, b]\ntype = ChangeState\ntrigger1 = 1\nvalue = StateNo + 1\n"
                                            "[State 200, c]\ntype = PlaySnd\ntrigger1 = 1\nvalue = var(1) * 2, 0\n"
                                            "[State 200, d]\ntype = HitDef\ntrigger1 = 1\nsparkno = ifelse(x, y, z)\n");
        QList<UnknownValue> unknowns;
        QList<CodeReference> refs;
        const VariableValues none; // var(1) is never set, so it stays 0
        refs = possibleReferences(text, &none, &unknowns);
        QCOMPARE(unknowns.size(), 1);
        QCOMPARE(unknowns.first().kind, Kind::Animation);
        QCOMPARE(unknowns.first().line, 4);
        QCOMPARE(unknowns.first().text, QStringLiteral("anim + 1"));
        // StateNo + 1 in [Statedef 200] is 201, and an unset var(1) * 2 is sound group 0.
        bool state201 = false;
        for (const CodeReference& ref : std::as_const(refs))
            state201 = state201 || (ref.kind == Kind::State && ref.number == 201);
        QVERIFY(state201);
    }

    void colors()
    {
        auto colorsOf = [](const QString& line, const char* section, const char* type) {
            CodeSection s;
            s.name = QLatin1String(section);
            s.type = QLatin1String(type);
            return lineColors(line, s);
        };
        QList<CodeColor> c = colorsOf(QStringLiteral("add = 30, -10, 300 ; glow"), "State", "PalFX");
        QCOMPARE(c.size(), 1);
        QCOMPARE(int(c.first().kind), int(CodeColor::Kind::Add));
        QCOMPARE(c.first().color(), QColor(30, 0, 255));
        QCOMPARE(QStringLiteral("add = 30, -10, 300 ; glow").mid(c.first().start, c.first().end - c.first().start),
                 QStringLiteral("30, -10, 300"));
        c = colorsOf(QStringLiteral("mul = 256, 128, 0"), "State", "AllPalFX");
        QCOMPARE(int(c.first().kind), int(CodeColor::Kind::Mul));
        QCOMPARE(c.first().color(), QColor(255, 128, 0));
        QCOMPARE(colorsOf(QStringLiteral("value = 255, 0, 0"), "State", "EnvColor").size(), 1);
        QCOMPARE(colorsOf(QStringLiteral("palfx.add = 1, 2, 3"), "State", "HitDef").size(), 1);
        QCOMPARE(colorsOf(QStringLiteral("color = 0, 0, 40"), "Shadow", "").size(), 1);
        QVERIFY(colorsOf(QStringLiteral("add = var(1), 0, 0"), "State", "PalFX").isEmpty());
        QVERIFY(colorsOf(QStringLiteral("value = 255, 0, 0"), "State", "PalFX").isEmpty());

        QCOMPARE(CodeColor::text(QColor(255, 128, 0), CodeColor::Kind::Mul), QStringLiteral("256, 129, 0"));
        QCOMPARE(CodeColor::text(QColor(255, 128, 0), CodeColor::Kind::Rgb), QStringLiteral("255, 128, 0"));
    }

    void missingTargets()
    {
        CodeTargets targets;
        targets.statesKnown = true;
        targets.states = {0, 200, 820};
        targets.customStates = {820};
        targets.animationsKnown = true;
        targets.animations = {0, 200};
        targets.soundsKnown = true;
        targets.sounds = {CodeTargets::pair(0, 0)};
        targets.commandsKnown = true;
        targets.commands = {QStringLiteral("x")};
        const QString text =
            QStringLiteral("[Statedef 200]\n"
                           "anim = 201\n"
                           "[State 200, a]\ntype = ChangeState\ntrigger1 = StateNo = 777\nvalue = 300\n"
                           "[State 200, b]\ntype = ChangeState\ntrigger1 = 1\nvalue = 5000\n"
                           "[State 200, c]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 1, 0\n"
                           "[State 200, d]\ntype = ChangeAnim\n"
                           "trigger1 = SelfAnimExist(999) && command = \"y\"\nvalue = 200\n"
                           "[State 200, e]\ntype = HitDef\nhitsound = 5, 0\nsparkno = S7000\n"
                           "[Statedef 820]\nanim = 950\n"
                           "[State 820, a]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 951\n"
                           "[State 820, b]\ntype = ChangeAnim2\ntrigger1 = 1\nvalue = 952\n"
                           "[State 820, c]\ntype = ChangeAnim2\ntrigger1 = SelfAnimExist(953)\n"
                           "value = 953\n");
        MugenEngine engine;
        QStringList found;
        for (const Issue& issue : engine.checkReferences(text, QStringLiteral("state"), targets)) {
            QCOMPARE(int(issue.severity), int(Issue::Severity::Warning));
            found << QStringLiteral("%1: %2").arg(issue.line + 1).arg(issue.message);
        }
        QCOMPARE(found,
                 (QStringList{
                     "2: Animation 201 isn't in the animations.", "6: State 300 isn't defined in this character.",
                     "14: Sound 1,0 isn't in the sound file.", "17: Command \"y\" isn't defined in the commands file.",
                     "22: Animation 7000 isn't in the animations.", "32: Animation 952 isn't in the animations."}));

        targets.commonStatesKnown = true;
        targets.soundsKnown = false;
        found.clear();
        for (const Issue& issue : engine.checkReferences(text, QStringLiteral("state"), targets))
            found << issue.message;
        QVERIFY(found.contains(QStringLiteral("State 5000 isn't defined in this character.")));
        QVERIFY(!found.contains(QStringLiteral("Sound 1,0 isn't in the sound file.")));
    }

    // Ikemen GO loads common1.cns.zss and the [Common] files of save/config.ini for every character.
    void ikemenCommonFiles()
    {
        QTemporaryDir root;
        const QString engine = root.path();
        writeFile(engine + "/data/common1.cns.zss", "[StateDef 0; type: S; physics: S;]\n[StateDef 5000; type: S;]\n");
        writeFile(engine + "/data/common.const", "[Constants]\nStateDizzy = 6565300\n");
        writeFile(engine + "/data/common.cmd", "[Command]\nname = \"holdfwd\"\ncommand = /$F\n");
        writeFile(engine + "/data/common.air", "[Begin Action 5300]\n0,0, 0,0, 1\n");
        writeFile(engine + "/data/dizzy.zss", "[StateDef const(StateDizzy); type: S;]\n");
        writeFile(engine + "/data/mine.zss", "[StateDef const(MyState); type: S;]\n");
        const QString dir = engine + "/chars/test";
        writeFile(dir + "/test.def", "[Info]\nname = \"Test\"\nikemenversion = 1.0\n[Files]\ncmd = test.cmd\n"
                                     "cns = test.cns\nst = test.cns\nstcommon = common1.cns\nanim = test.air\n");
        writeFile(dir + "/test.air", "[Begin Action 0]\n0,0, 0,0, 1\n");
        writeFile(dir + "/test.cmd", "[Command]\nname = \"x\"\ncommand = x\n[Statedef -1]\n");
        const QByteArray cns = "[Constants]\nMyState = 1234\n"
                               "[Statedef 200]\ntype = S\n"
                               "[State 200, a]\ntype = ChangeState\ntrigger1 = command = \"holdfwd\"\nvalue = 6565300\n"
                               "[State 200, b]\ntype = ChangeAnim\ntrigger1 = command = \"x\"\nvalue = 5300\n"
                               "[State 200, c]\ntype = ChangeState\ntrigger1 = 1\nvalue = 4242\n"
                               "[State 200, d]\ntype = ChangeState\ntrigger1 = 1\nvalue = 1234\n";
        writeFile(dir + "/test.cns", cns);

        MugenEngine engine2;
        QString error;
        auto check = [&](QStringList* found) {
            std::unique_ptr<Project> project(engine2.openProject(dir + "/test.def", &error));
            QVERIFY2(project, qPrintable(error));
            const CodeTargets targets = engine2.codeTargets(*project);
            QVERIFY(targets.commonStatesKnown);
            for (const Issue& issue : engine2.checkReferences(QString::fromUtf8(cns), QStringLiteral("state"), targets))
                *found << QStringLiteral("%1: %2").arg(issue.line + 1).arg(issue.message);

            CodeReference command;
            command.kind = Kind::Command;
            command.name = QStringLiteral("holdfwd");
            QCOMPARE(QFileInfo(engine2.codeDefinition(*project, command).filePath).fileName(),
                     QStringLiteral("common.cmd"));
            CodeReference stand;
            stand.kind = Kind::State;
            stand.number = 5000;
            QCOMPARE(QFileInfo(engine2.codeDefinition(*project, stand).filePath).fileName(),
                     QStringLiteral("common1.cns.zss"));
        };

        // Without save/config.ini, Ikemen GO 1.0's own list, which doesn't have mine.zss.
        QStringList found;
        check(&found);
        QCOMPARE(found, (QStringList{"16: State 4242 isn't defined in this character.",
                                     "20: State 1234 isn't defined in this character."}));

        writeFile(engine + "/save/config.ini", "[Common]\nAir = data/common.air\nCmd = data/common.cmd\n"
                                               "Const = data/common.const\nStates = data/dizzy.zss\n"
                                               "States2 = data/mine.zss ; the character's constants count\n");
        found.clear();
        check(&found);
        QCOMPARE(found, QStringList{"16: State 4242 isn't defined in this character."});

        // Like the engine, a kind the file doesn't name keeps its default: here everything but the extra states.
        writeFile(engine + "/save/config.ini", "[Common]\nStates2 = data/mine.zss\n");
        found.clear();
        check(&found);
        QCOMPARE(found, QStringList{"16: State 4242 isn't defined in this character."});
    }
};

QTEST_MAIN(MugenReferencesTest)
#include "MugenReferencesTest.moc"
