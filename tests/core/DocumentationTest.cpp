#include "core/app/Paths.h"
#include "core/code/DocumentationTopic.h"
#include "core/docs/ReferencePages.h"
#include "core/docs/SafeHtml.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QTest>
#include <QTextDocument>

using namespace OFS;

class DocumentationTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QVERIFY(m_syntax.load(Paths::dataDir() + QStringLiteral("/engines/mugen/syntax.xml"))); }

    // Documentation read from a user's folder keeps its text and loses anything that could load from elsewhere.
    void safeHtml()
    {
        QCOMPARE(SafeHtml::clean(QStringLiteral("<p class=\"x\" style=\"color:red\">Hi <em>there</em></p>")),
                 QStringLiteral("<p>Hi <em>there</em></p>"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("a<script>alert(1)</script>b<style>p{}</style>c<!-- note -->d")),
                 QStringLiteral("abcd"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("<img src=\"\\\\server\\share\\x.png\">text")), QStringLiteral("text"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("<a href=\"\\\\server\\share\">here</a>")), QStringLiteral("here"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("<iframe src=\"x\"></iframe><object data=\"y\">z</object>")),
                 QStringLiteral("z"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("1 < 2 & 3 > 2 &amp; &#65; &bogus")),
                 QStringLiteral("1 &lt; 2 &amp; 3 &gt; 2 &amp; &#65; &amp;bogus"));
        auto link = [](const QString& href) {
            return href == QLatin1String("#hitdef") ? QStringLiteral("ofsdoc:sctrls/hitdef") : QString();
        };
        QCOMPARE(SafeHtml::clean(QStringLiteral("See <a class=\"r\" href=\"#hitdef\">HitDef</a> and "
                                                "<a href=\"http://elecbyte.com\">the site</a>."),
                                 link),
                 QStringLiteral("See <a href=\"ofsdoc:sctrls/hitdef\">HitDef</a> and the site."));
        QCOMPARE(SafeHtml::clean(QStringLiteral("<a href=\"#hitdef\">open")), QStringLiteral("open"));
        QCOMPARE(SafeHtml::clean(QStringLiteral("<a href=\"#hitdef\">open"), link),
                 QStringLiteral("<a href=\"ofsdoc:sctrls/hitdef\">open</a>"));
        QCOMPARE(SafeHtml::plainText(QStringLiteral("<p>Sets   the <b>state</b>&nbsp;number.</p>")),
                 QStringLiteral("Sets the state number."));
    }

    void topics()
    {
        QTextDocument doc(QStringLiteral("[Statedef 200]\n"
                                         "type = S\n"
                                         "movetype = A\n"
                                         "[State 200, Hit]\n"
                                         "type = HitDef\n"
                                         "trigger1 = AnimElem = 3 ; Time\n"
                                         "pausetime = 12, 12\n"
                                         "unknownkey = 1\n"));
        const QString text = doc.toPlainText();
        auto at = [&](const char* word, int skip = 0) {
            return documentationTopicAt(doc, int(text.indexOf(QLatin1String(word))) + skip, m_syntax,
                                        QStringLiteral("state"));
        };
        DocTopic t = at("movetype", 2);
        QCOMPARE(t.kind, QStringLiteral("statedef"));
        QCOMPARE(t.name, QStringLiteral("movetype"));
        QVERIFY(!t.weak);
        QCOMPARE(at("type = S", 1).kind, QStringLiteral("statedef"));
        t = at("S\n");
        QCOMPARE(t.kind, QStringLiteral("statedef"));
        QCOMPARE(t.name, QStringLiteral("type"));
        QVERIFY(t.weak);
        t = at("Statedef", 2);
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("StateDef"));
        QVERIFY(t.param.isEmpty());
        QVERIFY(!t.weak);
        QVERIFY(at("200]").weak);

        t = at("HitDef", 2);
        QCOMPARE(t.kind, QStringLiteral("sctrl"));
        QCOMPARE(t.name, QStringLiteral("HitDef"));
        QVERIFY(t.param.isEmpty());
        QCOMPARE(t.start, int(text.indexOf(QLatin1String("HitDef"))));
        QCOMPARE(t.end, t.start + 6);
        t = at("type = HitDef");
        QCOMPARE(t.kind, QStringLiteral("sctrl"));
        QCOMPARE(t.name, QStringLiteral("HitDef"));

        t = at("pausetime", 4);
        QCOMPARE(t.kind, QStringLiteral("sctrl"));
        QCOMPARE(t.name, QStringLiteral("HitDef"));
        QCOMPARE(t.param, QStringLiteral("pausetime"));
        QVERIFY(!at("unknownkey").isValid());
        t = at("12, 12");
        QCOMPARE(t.kind, QStringLiteral("sctrl"));
        QCOMPARE(t.param, QStringLiteral("pausetime"));
        QVERIFY(t.weak);

        // The keys every controller has.
        t = at("trigger1", 2);
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("State"));
        QCOMPARE(t.param, QStringLiteral("trigger1"));
        t = at("State 200", 2);
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("State"));
        QVERIFY(t.param.isEmpty());
        QVERIFY(at("Hit]").weak);

        t = at("AnimElem", 1);
        QCOMPARE(t.kind, QStringLiteral("trigger"));
        QCOMPARE(t.name, QStringLiteral("AnimElem"));
        QVERIFY(!at("Time").isValid()); // in a comment
        QCOMPARE(t.fileType, QStringLiteral("state"));
        t = at("3 ;");
        QCOMPARE(t.kind, QStringLiteral("trigger"));
        QCOMPARE(t.name, QStringLiteral("AnimElem"));
        QVERIFY(t.weak);
    }

    void edgeCases()
    {
        auto at = [&](const QString& source, const char* word, const QString& fileType = QStringLiteral("state"),
                      int skip = 0) {
            QTextDocument doc(source);
            return documentationTopicAt(doc, int(source.indexOf(QLatin1String(word))) + skip, m_syntax, fileType);
        };
        const QString state = QStringLiteral("[Statedef 200]\n[State 200, a]\ntype = CtrlSet\n");
        QCOMPARE(at(state + "trigger1 = ifelse(time > 5, 1, 2)\n", "2)").name.toLower(), QStringLiteral("ifelse"));
        QCOMPARE(at(state + "trigger1 = cond(var(1) = 1, 7, 3)\n", "3)").name.toLower(), QStringLiteral("cond"));
        QCOMPARE(at(state + "trigger1 = HitDefAttr = SC, NA\n", "NA").name.toLower(), QStringLiteral("hitdefattr"));
        QCOMPARE(at(state + "trigger1 = AnimElem = 2, >= 0\n", "0\n").name.toLower(), QStringLiteral("animelem"));
        QCOMPARE(at(state + "trigger1 = Time = [2, 5]\n", "5]").name.toLower(), QStringLiteral("time"));
        QCOMPARE(at(state + "trigger1 = command = \"Time\"\n", "Time", QStringLiteral("state"), 1).name.toLower(),
                 QStringLiteral("command"));
        DocTopic t = at(QStringLiteral("[Info]\ndisplayname = \"Alive Man\"\n"), "Alive", QStringLiteral("char"), 1);
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.param, QStringLiteral("displayname"));
        QCOMPARE(at(QStringLiteral("[State 0, x]\ntype = ChangeState;c\n"), ";c").name, QStringLiteral("ChangeState"));
        // The type's text never becomes the name of a page.
        QVERIFY(
            !at(QStringLiteral("[State 0, x]\ntype = ../../../index\n"), "type", QStringLiteral("state"), 1).isValid());
        QCOMPARE(at(QStringLiteral("[State 0, x]\ntype = changestate\n"), "type", QStringLiteral("state"), 1).name,
                 QStringLiteral("ChangeState"));
        QCOMPARE(at(QStringLiteral("[Begin  Action 200]\n0,0, 0,0, 5\n"), "Begin", QString(), 1).kind,
                 QStringLiteral("air"));
    }

    void indexedKeys()
    {
        QTextDocument doc(QStringLiteral("[Statedef 200]\n[State 200, v]\ntype = VarSet\ntrigger1 = 1\nvar(12) = 5\n"));
        const QString text = doc.toPlainText();
        for (const char* word : {"var(", "12)", "5\n"}) {
            const DocTopic t = documentationTopicAt(doc, int(text.indexOf(QLatin1String(word))) + 1, m_syntax,
                                                    QStringLiteral("state"));
            QVERIFY2(t.kind == QLatin1String("sctrl"), word);
            QCOMPARE(t.name, QStringLiteral("VarSet"));
            QCOMPARE(t.param, QStringLiteral("var"));
        }
    }

    void expressionTopics()
    {
        QTextDocument doc(QStringLiteral("[Statedef 200]\n"
                                         "[State 200, a]\n"
                                         "type = VelSet\n"
                                         "trigger1 = StateType = S && GetHitVar(animtype) = 2\n"
                                         "trigger2 = root, var(1) = 5\n"
                                         "x = const(velocity.walk.fwd.x) * const(data.life)\n"));
        const QString text = doc.toPlainText();
        auto at = [&](const char* word, int skip = 1) {
            return documentationTopicAt(doc, int(text.indexOf(QLatin1String(word))) + skip, m_syntax,
                                        QStringLiteral("state"));
        };
        DocTopic t = at("S &&", 0);
        QCOMPARE(t.kind, QStringLiteral("trigger"));
        QCOMPARE(t.name.toLower(), QStringLiteral("statetype"));
        QVERIFY(t.weak);
        t = at("animtype");
        QCOMPARE(t.name.toLower(), QStringLiteral("gethitvar"));
        QCOMPARE(at("2\n", 0).name.toLower(), QStringLiteral("gethitvar"));
        t = at("root");
        QCOMPARE(t.kind, QStringLiteral("redirect"));
        QCOMPARE(t.name.toLower(), QStringLiteral("root"));
        QVERIFY(!t.weak);
        QCOMPARE(at("5\n", 0).name.toLower(), QStringLiteral("var"));
        t = at("walk");
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("Velocity"));
        QCOMPARE(t.param, QStringLiteral("walk.fwd"));
        QCOMPARE(t.fileType, QStringLiteral("state"));
        QCOMPARE(text.mid(t.start, t.end - t.start), QStringLiteral("velocity.walk.fwd.x"));
        // Life is a trigger too, but here it is the constant.
        t = at("life");
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.param, QStringLiteral("life"));
    }

    void airTopics()
    {
        QTextDocument doc(QStringLiteral("[Begin Action 200]\n"
                                         "Clsn2Default: 1\n"
                                         " Clsn2[0] = -10, 0, 10, -70\n"
                                         "200,0, 0,0, 5, H, A ; a frame\n"
                                         "Loopstart\n"));
        const QString text = doc.toPlainText();
        auto at = [&](const char* word, int skip = 1) {
            return documentationTopicAt(doc, int(text.indexOf(QLatin1String(word))) + skip, m_syntax, QString());
        };
        DocTopic t = at("Begin");
        QCOMPARE(t.kind, QStringLiteral("air"));
        QVERIFY(t.param.isEmpty());
        QVERIFY(!t.weak);
        QVERIFY(at("200]").weak);
        QCOMPARE(at("Clsn2Default").param, QStringLiteral("clsn2default"));
        t = at("70");
        QCOMPARE(t.param, QStringLiteral("clsn2"));
        QVERIFY(t.weak);
        QCOMPARE(at("200,0", 0).param, QStringLiteral("group"));
        QCOMPARE(at("5, H", 0).param, QStringLiteral("time"));
        QCOMPARE(at("H, A", 0).param, QStringLiteral("flip"));
        QCOMPARE(at("A ;", 0).param, QStringLiteral("trans"));
        QVERIFY(!at("frame").isValid()); // in a comment
        QCOMPARE(at("Loopstart").param, QStringLiteral("loopstart"));
    }

    void zssTopics()
    {
        QTextDocument doc(QStringLiteral("[StateDef 200; type: S;]\n"
                                         "if time = 1 {\n"
                                         "  let speed = $y;\n"
                                         "  velSet{x: const(velocity.walk.fwd.x)}\n"
                                         "}\n"));
        const QString text = doc.toPlainText();
        auto at = [&](const char* word, int skip = 1) {
            return documentationTopicAt(doc, int(text.indexOf(QLatin1String(word))) + skip, m_syntax,
                                        QStringLiteral("zss"));
        };
        DocTopic t = at("if");
        QCOMPARE(t.kind, QStringLiteral("zss"));
        QCOMPARE(t.param, QStringLiteral("if"));
        t = at("StateDef", 2);
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("StateDef"));
        t = at("S;", 0);
        QCOMPARE(t.kind, QStringLiteral("statedef"));
        QCOMPARE(t.name, QStringLiteral("type"));
        QVERIFY(t.weak);
        QCOMPARE(at("time").kind, QStringLiteral("trigger"));
        t = at("$y", 1);
        QCOMPARE(t.kind, QStringLiteral("zss"));
        QCOMPARE(t.param, QStringLiteral("let"));
        QCOMPARE(at("speed").param, QStringLiteral("let"));
        t = at("walk");
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.param, QStringLiteral("walk.fwd"));
    }

    void otherFiles()
    {
        auto topicIn = [&](const QString& source, const char* word, const QString& fileType, int skip = 1) {
            QTextDocument doc(source);
            return documentationTopicAt(doc, int(source.indexOf(QLatin1String(word))) + skip, m_syntax, fileType);
        };
        const QString stage = QStringLiteral("[BG sky]\ntype = parallax\nspriteno = 0,0\n");
        DocTopic t = topicIn(stage, "spriteno", QStringLiteral("stage"));
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("BG>Parallax"));
        QCOMPARE(t.param, QStringLiteral("spriteno"));
        QCOMPARE(topicIn(stage, "type", QStringLiteral("stage")).param, QStringLiteral("type"));
        QCOMPARE(topicIn(stage, "parallax", QStringLiteral("stage")).param, QStringLiteral("type"));
        QCOMPARE(topicIn(stage, "BG", QStringLiteral("stage"), 0).name, QStringLiteral("BG>Parallax"));

        const QString cmd = QStringLiteral("[Command]\nname = \"x\"\ncommand = ~D, F, x\n");
        t = topicIn(cmd, "command =", QStringLiteral("command"));
        QCOMPARE(t.name, QStringLiteral("Command"));
        QCOMPARE(t.param, QStringLiteral("command"));
        QCOMPARE(topicIn(cmd, "D,", QStringLiteral("command"), 0).param, QStringLiteral("command"));

        const QString select = QStringLiteral("[Characters]\nkfm, stages/kfm.def, order=2\nrandomselect\n");
        t = topicIn(select, "kfm,", QStringLiteral("select"));
        QCOMPARE(t.name, QStringLiteral("Characters"));
        QVERIFY(t.param.isEmpty());
        QCOMPARE(topicIn(select, "order", QStringLiteral("select")).param, QStringLiteral("order"));
        QCOMPARE(topicIn(select, "randomselect", QStringLiteral("select")).param, QStringLiteral("randomselect"));
    }

    void keyTopics()
    {
        SyntaxDatabase db;
        QVERIFY(
            db.loadFromData("<syntax><file type=\"char\"><block type=\"Info\"><param name=\"name\" type=\"string\"/>"
                            "<param name=\"ikemenversion\" type=\"any\" minver=\"ikemen\" "
                            "doc=\"https://github.com/ikemen-engine/Ikemen-GO/wiki/Character-features#v\"/>"
                            "</block></file></syntax>"));
        QTextDocument doc(QStringLiteral("[Info]\nname = \"x\"\nikemenversion = 1.0\n"));
        const QString text = doc.toPlainText();
        const DocTopic t =
            documentationTopicAt(doc, int(text.indexOf(QLatin1String("ikemen"))) + 2, db, QStringLiteral("char"));
        QCOMPARE(t.kind, QStringLiteral("key"));
        QCOMPARE(t.name, QStringLiteral("Info"));
        QCOMPARE(t.param, QStringLiteral("ikemenversion"));
        QCOMPARE(t.fileType, QStringLiteral("char"));
        const DocTopic name =
            documentationTopicAt(doc, int(text.indexOf(QLatin1String("name"))) + 1, db, QStringLiteral("char"));
        QCOMPARE(name.kind, QStringLiteral("key"));
        QCOMPARE(name.param, QStringLiteral("name"));
        QTextDocument typo(QStringLiteral("[Info]\nnmae = \"x\"\n"));
        QVERIFY(!documentationTopicAt(typo, 9, db, QStringLiteral("char")).isValid());
    }

    void referencePages()
    {
        const QString html = QStringLiteral(
            "<h2>[State]</h2><p>Intro.</p><table>"
            "<tr><td><a name=\"param-triggern\"></a><b>trigger1, trigger2, ...</b></td><td>expression</td>"
            "<td>Lines with the same number must all be true. More.</td></tr>"
            "<tr><td><a name=\"param-persistent\"></a><b>persistent</b></td><td>integer</td>"
            "<td>How often it runs.</td></tr></table>");
        ReferencePages::Row row;
        QVERIFY(ReferencePages::findRow(html, QStringLiteral("trigger3"), &row));
        QCOMPARE(row.anchor, QStringLiteral("param-triggern"));
        QCOMPARE(row.summary, QStringLiteral("Lines with the same number must all be true."));
        QVERIFY(ReferencePages::findRow(html, QStringLiteral("Persistent"), &row));
        QCOMPARE(row.summary, QStringLiteral("How often it runs."));
        QVERIFY(!ReferencePages::findRow(html, QStringLiteral("ignorehitpause")));
        QCOMPARE(ReferencePages::pageTitle(html), QStringLiteral("[State]"));

        DocTopic key;
        key.kind = QStringLiteral("key");
        key.fileType = QStringLiteral("motif");
        key.name = QStringLiteral("TitleBG>Normal");
        QCOMPARE(ReferencePages::stems(key, &m_syntax),
                 (QStringList{QStringLiteral("key.motif.titlebg"), QStringLiteral("key.stage.bg")}));
        key.fileType = QStringLiteral("command");
        key.name = QStringLiteral("StateDef");
        QCOMPARE(ReferencePages::stems(key, &m_syntax),
                 (QStringList{QStringLiteral("key.command.statedef"), QStringLiteral("key.state.statedef")}));

        const DocPage page = ReferencePages::generated(m_syntax, QStringLiteral("fight"), QStringLiteral("Lifebar"),
                                                       QStringLiteral("p1.front.spr"));
        QVERIFY(page.isValid());
        QCOMPARE(page.title, QStringLiteral("[Lifebar]"));
        QCOMPARE(page.summary, QStringLiteral("The sprite to show: group, number."));
        QVERIFY(page.html.contains(QStringLiteral("name=\"param-p1.front.spr\"")));
        QVERIFY(!ReferencePages::generated(m_syntax, QStringLiteral("fight"), QStringLiteral("Nothing"), {}).isValid());
    }

private:
    SyntaxDatabase m_syntax;
};

QTEST_MAIN(DocumentationTest)
#include "DocumentationTest.moc"
