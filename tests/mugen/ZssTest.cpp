#include "engines/mugen/Zss.h"

#include "core/code/CodeFormatter.h"
#include "core/code/CodeHighlighter.h"
#include "core/code/ZssContext.h"
#include "core/syntax/SyntaxDatabase.h"
#include "core/theme/ColorSet.h"
#include "engines/mugen/MugenOutline.h"
#include "engines/mugen/MugenReferences.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

using Kind = CodeReference::Kind;

const char* const kSample = "# Walk\n"
                            "[Function Snd(b, s)]\n"
                            "playSnd{value: S $b, $s}\n"
                            "\n"
                            "# Stand light punch\n"
                            "[StateDef 200; type: S; physics: S;\n"
                            "  anim: 200; ctrl: 0;]\n"
                            "if animElem = 3 && command = \"x\" {\n"
                            "    call Snd(5, 0);\n"
                            "    hitDef{attr: S, NA; damage: 23; p2stateno: 820;\n"
                            "        hitsound: 5, 0}\n"
                            "} else if time = 0 {\n"
                            "    playSnd{value: 0, 0} # a comment {\n"
                            "}\n"
                            "let n = stateNo = 210;\n"
                            "for i = 0; 3 { var(1) := $i; }\n"
                            "persistent(0) ignoreHitPause if animTime = 0 {\n"
                            "    changeState{value: 0; ctrl: 1}\n"
                            "}\n";

QStringList referenceList(const QString& text)
{
    QStringList out;
    for (const TextReference& found : textReferences(text)) {
        const CodeReference& r = found.reference;
        QString what;
        switch (r.kind) {
        case Kind::State:
            what = QStringLiteral("state %1").arg(r.number);
            break;
        case Kind::Animation:
            what = QStringLiteral("anim %1").arg(r.number);
            break;
        case Kind::Sound:
            what = QStringLiteral("sound %1,%2").arg(r.number).arg(r.index);
            break;
        case Kind::Command:
            what = QStringLiteral("command %1").arg(r.name);
            break;
        case Kind::Function:
            what = QStringLiteral("function %1").arg(r.name);
            break;
        default:
            what = QStringLiteral("other");
        }
        if (r.definition)
            what += QStringLiteral(" def");
        if (r.fromTrigger)
            what += QStringLiteral(" trigger");
        if (r.common)
            what += QStringLiteral(" common");
        out << QStringLiteral("%1:%2 %3").arg(found.line + 1).arg(r.start).arg(what);
    }
    return out;
}

} // namespace

class ZssTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void tellsZssFromCns()
    {
        QVERIFY(Zss::isZss(QString::fromLatin1(kSample)));
        QVERIFY(Zss::isZss(QStringLiteral("[StateDef -2]\nvelSet{x: 0}\n")));
        QVERIFY(Zss::isZss(QStringLiteral("; old header\n[StateDef 0; type: S;]\n")));
        QVERIFY(Zss::isZss(QStringLiteral("[Statedef -3]\nignoreHitPause if 1 {\n}\n")));
        QVERIFY(!Zss::isZss(QString()));
        QVERIFY(!Zss::isZss(QStringLiteral("; States\n[Statedef 200]\ntype = S\n")));
        QVERIFY(!Zss::isZss(QStringLiteral("[Statedef 200]\npersistent = 0\n")));
        QVERIFY(!Zss::isZss(QStringLiteral("[State 200, a] ; x {\ntype = Null\n")));
        QVERIFY(!Zss::isZss(QStringLiteral("[Data]\nlife = 1000\n")));
    }

    void parses()
    {
        const Zss::Script script = Zss::parse(QString::fromLatin1(kSample));
        QCOMPARE(script.headers.size(), 2);
        QCOMPARE(int(script.headers.at(0).kind), int(Zss::Header::Kind::Function));
        QCOMPARE(script.headers.at(0).id, QStringLiteral("Snd"));
        QCOMPARE(script.headers.at(0).arguments, (QStringList{"b", "s"}));
        const Zss::Header& statedef = script.headers.at(1);
        QCOMPARE(statedef.id, QStringLiteral("200"));
        QStringList keys;
        for (const Zss::Param& p : statedef.params)
            keys << p.key + QLatin1Char('=') + p.value;
        QCOMPARE(keys, (QStringList{"type=S", "physics=S", "anim=200", "ctrl=0"}));

        QStringList controllers;
        for (const Zss::Controller& c : script.controllers) {
            QStringList params;
            for (const Zss::Param& p : c.params)
                params << p.key + QLatin1Char('=') + p.value;
            controllers << QStringLiteral("%1@%2:%3[%4]")
                               .arg(c.name)
                               .arg(c.nameSpan.line + 1)
                               .arg(c.header)
                               .arg(params.join(QLatin1Char('|')));
        }
        QCOMPARE(controllers, (QStringList{"playSnd@3:0[value=S $b, $s]",
                                           "hitDef@10:1[attr=S, NA|damage=23|p2stateno=820|hitsound=5, 0]",
                                           "playSnd@13:1[value=0, 0]", "changeState@18:1[value=0|ctrl=1]"}));
        QCOMPARE(script.calls.size(), 1);
        QCOMPARE(script.calls.first().line, 8);
    }

    void references()
    {
        QCOMPARE(referenceList(QString::fromLatin1(kSample)),
                 (QStringList{"2:10 function Snd def", "6:10 state 200 def", "7:8 anim 200", "8:29 command x trigger",
                              "9:9 function Snd", "10:47 state 820", "11:18 sound 5,0 common", "13:19 sound 0,0",
                              "15:18 state 210 trigger", "18:23 state 0"}));

        QTextDocument doc(QString::fromLatin1(kSample));
        const int call = int(doc.toPlainText().indexOf(QStringLiteral("call Snd"))) + 6;
        const CodeReference ref = referenceAt(doc, call);
        QCOMPARE(int(ref.kind), int(Kind::Function));
        QCOMPARE(ref.name, QStringLiteral("Snd"));
        QCOMPARE(findFunction(doc.toPlainText(), QStringLiteral("snd")), 1);
        QString name;
        QCOMPARE(findStatedef(doc.toPlainText(), 200, &name), 5);
        QCOMPARE(name, QStringLiteral("Stand light punch"));
    }

    void validates()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax-ikemen.xml")));
        QVERIFY(Zss::validate(db, QString::fromLatin1(kSample)).isEmpty());

        const QString typos = QStringLiteral("[StateDef 0; tipe: S;]\n"
                                             "chngeState{value: 0}\n"
                                             "changeState{valeu: 0; ctrl: 1}\n"
                                             "dizzyPointsAdd{value: 10}\n");
        QStringList found;
        for (const Issue& issue : Zss::validate(db, typos))
            found
                << QStringLiteral("%1:%2 %3 > %4").arg(issue.line + 1).arg(issue.column).arg(issue.message, issue.fix);
        const QStringList expected{"1:13 Unknown parameter 'tipe' for 'StateDef' block > type",
                                   "2:0 Unknown type 'chngeState' > ChangeState",
                                   "3:0 Missing required parameter 'value' > ",
                                   "3:12 Unknown parameter 'valeu' for 'ChangeState' block > value"};
        QVERIFY2(found == expected, qPrintable(found.join(QStringLiteral(" | "))));

        // Local variables need a let.
        const QString expressions = QStringLiteral("[StateDef 0]\n"
                                                   "let n = 1;\n"
                                                   "if Tiem > 3 && $n {\n"
                                                   "    var(1) := $m;\n"
                                                   "}\n"
                                                   "explod{anim: F(60 + $n); pos: 0, 0}\n");
        found.clear();
        for (const Issue& issue : Zss::validate(db, expressions))
            found
                << QStringLiteral("%1:%2 %3 > %4").arg(issue.line + 1).arg(issue.column).arg(issue.message, issue.fix);
        const QStringList expectedExpressions{"3:3 Unknown trigger 'Tiem' > Time",
                                              "4:14 Local variable '$m' isn't declared with let > $n"};
        QVERIFY2(found == expectedExpressions, qPrintable(found.join(QStringLiteral(" | "))));
    }

    void outline()
    {
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        const Outline outline = mugenOutline(QString::fromLatin1(kSample), &db, QStringLiteral("zss"));
        QCOMPARE(outline.size(), 2);
        QCOMPARE(outline.at(0).text, QStringLiteral("Function Snd(b, s)"));
        QCOMPARE(outline.at(1).text, QStringLiteral("200 - Stand light punch"));
        QCOMPARE(outline.at(1).icon, QStringLiteral("st_s"));
        QCOMPARE(outline.at(1).children.size(), 3);
        QCOMPARE(outline.at(1).children.at(0).text, QStringLiteral("hitDef"));
        QCOMPARE(outline.at(1).children.at(0).children.size(), 4);
    }

    // Case labels and for heads have ":" and ";" of their own, and don't change what follows them.
    void contexts()
    {
        auto at = [](const QString& text) {
            QTextDocument doc(text);
            const ZssContext context = zssContextAt(doc, int(text.size()));
            return QStringLiteral("%1 %2 %3").arg(int(context.kind)).arg(context.name).arg(context.atKey);
        };
        const QString statement = QString::number(int(ZssContext::Kind::Statement));
        const QString controller = QString::number(int(ZssContext::Kind::Controller));
        QCOMPARE(at(QStringLiteral("switch stateNo {\n case 0:\n    pla")), statement + QStringLiteral("  0"));
        QCOMPARE(at(QStringLiteral("switch stateNo {\n case 10; 20:\n    playSnd{va")),
                 controller + QStringLiteral(" playSnd 1"));
        QCOMPARE(at(QStringLiteral("switch stateNo {\n default:\n    turn{")), controller + QStringLiteral(" turn 1"));
        QCOMPARE(at(QStringLiteral("for i = 0; 10; 1 {\n    pos")), statement + QStringLiteral("  0"));
        QCOMPARE(at(QStringLiteral("for i = 0; 3 {\n    var(1) := 1;\n    posAdd{x")),
                 controller + QStringLiteral(" posAdd 1"));
    }

    // A header or brace that isn't closed yet ends at the next header, the way the engine reads it.
    void unfinished()
    {
        Zss::Script script = Zss::parse(QStringLiteral("[StateDef 300; type: S;\n"
                                                       "[StateDef 301; type: S;]\n"
                                                       "posAdd{x: f(1\n"
                                                       "[StateDef 302]\n"
                                                       "turn{}\n"));
        QStringList ids;
        for (const Zss::Header& h : script.headers)
            ids << h.id;
        QCOMPARE(ids, (QStringList{"300", "301", "302"}));
        QCOMPARE(script.controllers.size(), 2);
        QCOMPARE(script.controllers.last().name, QStringLiteral("turn"));
        QCOMPARE(script.controllers.last().header, 2);

        const QString text = QStringLiteral("[StateDef +1]\n"
                                            "let r = call Pick(1);\n"
                                            "velSet{x: ifelse(stateNo = 200, 1, 0)}\n");
        QCOMPARE(referenceList(text), (QStringList{"2:13 function Pick", "3:27 state 200 trigger"}));
    }

    void swatchesAndFormat()
    {
        QTextDocument doc(QStringLiteral("[StateDef 0]\n"
                                         "if time = 0 {\n"
                                         "palFx{time: 10; add: 32, 16, 0;\n"
                                         "mul: 256,128,64}\n"
                                         "envColor{value: 255, 0, 0}\n"
                                         "}\n"));
        auto colorsAt = [&doc](int line) {
            QStringList out;
            for (const CodeColor& c : blockColors(doc.findBlockByNumber(line)))
                out << QStringLiteral("%1-%2 %3,%4,%5")
                           .arg(c.start)
                           .arg(c.end)
                           .arg(c.values[0])
                           .arg(c.values[1])
                           .arg(c.values[2]);
            return out;
        };
        QCOMPARE(colorsAt(2), QStringList{"21-30 32,16,0"});
        QCOMPARE(colorsAt(3), QStringList{"5-15 256,128,64"});
        QCOMPARE(colorsAt(4), QStringList{"16-25 255,0,0"});
        QVERIFY(colorsAt(1).isEmpty());

        const QStringList lines = doc.toPlainText().split(QLatin1Char('\n'));
        QCOMPARE(CodeFormatter::processZss(lines, 0, 5),
                 (QStringList{"[StateDef 0]", "if time = 0 {", "\tpalFx{time: 10; add: 32, 16, 0;",
                              "\t\tmul: 256,128,64}", "\tenvColor{value: 255, 0, 0}", "}"}));
        QCOMPARE(CodeFormatter::processZss({"if a {", "  # x {", "b{text: \"}\"}", "}"}, 1, 3),
                 (QStringList{"\t# x {", "\tb{text: \"}\"}", "}"}));
    }

    void otherLanguages()
    {
        ColorSet colors;
        const QStringList roles{"comment", "block", "block_type", "number", "string", "keyword", "function", "const"};
        for (int i = 0; i < roles.size(); ++i)
            colors.set(roles.at(i), ColorSet::Entry{QColor(10 + i * 20, 0, 0)});
        auto colorAt = [](const QTextDocument& doc, int line, int column) {
            const QTextBlock block = doc.findBlockByNumber(line);
            for (const QTextLayout::FormatRange& range : block.layout()->formats()) {
                if (column >= range.start && column < range.start + range.length)
                    return range.format.foreground().color();
            }
            return QColor();
        };
        auto role = [&](const char* name) {
            return colors.color(QLatin1String(name));
        };

        QTextDocument lua(QStringLiteral("local x = 10 -- note\n--[[ long\ncomment ]] y = \"s\""));
        CodeHighlighter luaHighlighter(&lua, nullptr, QStringLiteral("lua"));
        luaHighlighter.setColorSet(colors);
        QCOMPARE(colorAt(lua, 0, 0), role("block"));    // local
        QCOMPARE(colorAt(lua, 0, 10), role("number"));  // 10
        QCOMPARE(colorAt(lua, 0, 14), role("comment")); // -- note
        QCOMPARE(colorAt(lua, 2, 0), role("comment"));  // inside the long comment
        QCOMPARE(colorAt(lua, 2, 15), role("string"));

        QTextDocument glsl(
            QStringLiteral("#version 120\nuniform sampler2D tex; /* a\nb */ vec4 c = texture2D(tex, v);"));
        CodeHighlighter glslHighlighter(&glsl, nullptr, QStringLiteral("glsl"));
        glslHighlighter.setColorSet(colors);
        QCOMPARE(colorAt(glsl, 0, 3), role("block"));      // #version
        QCOMPARE(colorAt(glsl, 1, 0), role("block"));      // uniform
        QCOMPARE(colorAt(glsl, 1, 8), role("block_type")); // sampler2D
        QCOMPARE(colorAt(glsl, 2, 0), role("comment"));    // b */
        QCOMPARE(colorAt(glsl, 2, 14), role("function"));  // texture2D(

        QTextDocument moves(QStringLiteral("<#f0f000>:Throws:</>\nKung Fu Throw\t[_B/_F]_+^Y"));
        CodeHighlighter movesHighlighter(&moves, nullptr, QStringLiteral("movelist"));
        movesHighlighter.setColorSet(colors);
        QCOMPARE(colorAt(moves, 0, 0), role("const"));             // <#f0f000>
        QCOMPARE(colorAt(moves, 0, 10), QColor(0xf0, 0xf0, 0x00)); // the text in its color
        QCOMPARE(colorAt(moves, 1, 15), role("function"));         // _B
        QCOMPARE(colorAt(moves, 1, 23), role("keyword"));          // ^Y
    }

    void templates()
    {
        QFile file(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/sctrls/ChangeState.sctrl"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString zss = Zss::fromCnsController(QString::fromUtf8(file.readAll()));
        QCOMPARE(zss, QStringLiteral("# ChangeState: Moves the player to another state\n"
                                     "changeState{\n"
                                     "    value: 0;   # state number\n"
                                     "    # ctrl: 1;  # 1 = give control\n"
                                     "    # anim: 0;  # animation number\n"
                                     "}\n"));
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        const QDir sctrls(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/sctrls"));
        for (const QString& name : sctrls.entryList({QStringLiteral("*.sctrl")}, QDir::Files)) {
            QFile each(sctrls.filePath(name));
            QVERIFY(each.open(QIODevice::ReadOnly));
            const QString text = Zss::fromCnsController(QString::fromUtf8(each.readAll()));
            QVERIFY2(Zss::isZss(text), qPrintable(name));
            const Zss::Script script = Zss::parse(text);
            QCOMPARE(script.controllers.size() + script.headers.size(), 1);
            QVERIFY2(Zss::validate(db, text).isEmpty(), qPrintable(name));
        }
    }

    void ikemenFiles()
    {
        const QString dir = qEnvironmentVariable("OFS_IKEMEN_DIR");
        if (dir.isEmpty())
            QSKIP("OFS_IKEMEN_DIR is not set");
        SyntaxDatabase db;
        QVERIFY(db.load(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax.xml")));
        QVERIFY(db.merge(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/syntax-ikemen.xml")));
        QStringList files;
        for (const char* sub : {"data", "chars/kfm_zss", "chars/kfm_zaxis"}) {
            const QDir folder(dir + QLatin1Char('/') + QLatin1String(sub));
            for (const QString& name : folder.entryList({QStringLiteral("*.zss")}, QDir::Files))
                files << folder.filePath(name);
        }
        QVERIFY(!files.isEmpty());
        QStringList problems;
        int references = 0;
        for (const QString& path : std::as_const(files)) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString text =
                QString::fromUtf8(file.readAll()).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            if (!Zss::isZss(text))
                problems << path + QStringLiteral(": not seen as ZSS");
            for (const Issue& issue : Zss::validate(db, text))
                problems << QStringLiteral("%1:%2 %3")
                                .arg(QFileInfo(path).fileName())
                                .arg(issue.line + 1)
                                .arg(issue.message);
            references += int(textReferences(text).size());
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
        qInfo("%d files, %d references", int(files.size()), references);
    }
};

QTEST_MAIN(ZssTest)
#include "ZssTest.moc"
