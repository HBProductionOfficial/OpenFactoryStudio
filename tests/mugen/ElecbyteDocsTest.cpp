#include "engines/mugen/docs/ElecbyteDocs.h"
#include "engines/mugen/docs/IkemenWiki.h"

#include "core/app/Paths.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

const char* kControllers =
    "<html><head><title>x</title><style>p { color: red }</style></head><body>\n"
    "<div class=\"document\" id=\"controllers\">\n"
    "<div class=\"section\" id=\"controller-reference\">\n"
    "<h1>Reference</h1>\n"
    "<div class=\"section\" id=\"changestate\">\n"
    "<h2><a class=\"toc-backref\" href=\"#id20\">ChangeState</a></h2>\n"
    "<p>Moves the player to another state. More text here.</p>\n"
    "<dl class=\"docutils\">\n"
    "<dt>Required parameters:</dt>\n"
    "<dd><dl class=\"first last docutils\">\n"
    "<dt>value = <em>state_no</em> (int)</dt>\n"
    "<dd>The state to go to.</dd>\n"
    "</dl>\n"
    "</dd>\n"
    "<dt>Optional parameters:</dt>\n"
    "<dd><dl class=\"first last docutils\">\n"
    "<dt>ctrl = <em>ctrl_flag</em> (int)</dt>\n"
    "<dd>The control flag. Second sentence.</dd>\n"
    "<dt>x, y = <em>a</em>, <em>b</em> (float)</dt>\n"
    "<dd>Both axes.</dd>\n"
    "</dl>\n"
    "</dd>\n"
    "</dl>\n"
    "<p>See <a class=\"reference\" href=\"#hitdef\">HitDef</a>, <a href=\"trigger.html#time\">Time</a> and\n"
    "<a href=\"http://example.com/\">a site</a>.<img src=\"\\\\server\\share\\pic.png\"></p>\n"
    "<pre class=\"literal-block\">\n"
    "type = ChangeState\n"
    "value = 0\n"
    "</pre>\n"
    "</div>\n"
    "<div class=\"section\" id=\"hitdef\">\n"
    "<h2>HitDef</h2>\n"
    "<p>Starts an attack.</p>\n"
    "</div>\n"
    "</div>\n"
    "</div></body></html>";

const char* kTriggers = "<div class=\"section\" id=\"time\"><h2>Time</h2><p>Ticks in the state.</p></div>\n"
                        "<div class=\"section\" id=\"abs-math\"><h2>abs (math)</h2><p>The absolute value.</p></div>";

const char* kCns =
    "<div class=\"section\" id=\"details-on-statedef\"><h3>StateDef</h3>\n"
    "<div class=\"section\" id=\"movetype\"><h4>movetype</h4><p>What the player is doing.</p></div></div>";

} // namespace

class ElecbyteDocsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void entries()
    {
        QTemporaryDir engine;
        writeFile(engine.filePath("docs/sctrls.html"), kControllers);
        writeFile(engine.filePath("docs/trigger.html"), kTriggers);
        writeFile(engine.filePath("docs/cns.html"), kCns);
        QTemporaryDir other;
        const QString folder = ElecbyteDocs::docsFolderOf({other.path(), QString(), engine.path()});
        QCOMPARE(folder, QDir::cleanPath(engine.filePath("docs")));
        const auto docs = ElecbyteDocs::forFolder(folder);
        QCOMPARE(ElecbyteDocs::forFolder(folder), docs); // parsed once

        const ElecbyteDocs::Entry* change = docs->controller(QStringLiteral("ChangeState"));
        QVERIFY(change);
        QCOMPARE(change->title, QStringLiteral("ChangeState"));
        QCOMPARE(change->summary, QStringLiteral("Moves the player to another state."));
        QCOMPARE(change->params.value(QStringLiteral("value")).summary, QStringLiteral("The state to go to."));
        QCOMPARE(change->params.value(QStringLiteral("ctrl")).summary, QStringLiteral("The control flag."));
        QCOMPARE(change->params.value(QStringLiteral("y")).anchor, QStringLiteral("param-x"));
        QVERIFY(change->html.contains(QStringLiteral("<a name=\"param-value\"></a>")));
        QVERIFY(change->html.contains(QStringLiteral("<a href=\"ofsdoc:sctrls/hitdef\">HitDef</a>")));
        QVERIFY(change->html.contains(QStringLiteral("<a href=\"ofsdoc:trigger/time\">Time</a>")));
        QVERIFY(change->html.contains(QStringLiteral("a site")));
        QVERIFY(!change->html.contains(QStringLiteral("example.com")));
        QVERIFY(!change->html.contains(QStringLiteral("img")));
        QVERIFY(!change->html.contains(QStringLiteral("server")));
        QVERIFY(!change->html.contains(QStringLiteral("class=")));
        QVERIFY(change->html.contains(QStringLiteral("<pre>")));
        QVERIFY(!change->html.contains(QStringLiteral("ChangeState</h2>"))); // the title is shown on its own

        QCOMPARE(docs->controller(QStringLiteral("hitdef"))->summary, QStringLiteral("Starts an attack."));
        QCOMPARE(docs->trigger(QStringLiteral("Time"))->title, QStringLiteral("Time"));
        QCOMPARE(docs->trigger(QStringLiteral("Abs"))->id, QStringLiteral("abs-math"));
        QCOMPARE(docs->statedefParam(QStringLiteral("MoveType"))->summary, QStringLiteral("What the player is doing."));
        QCOMPARE(docs->entry(QStringLiteral("trigger"), QStringLiteral("time")), docs->trigger(QStringLiteral("time")));
        QVERIFY(!docs->controller(QStringLiteral("NoSuchThing")));

        QTest::qWait(20);
        writeFile(engine.filePath("docs/trigger.html"),
                  "<div class=\"section\" id=\"time\"><h2>Time</h2><p>Changed text here.</p></div>");
        QFile changed(engine.filePath("docs/trigger.html"));
        QVERIFY(changed.open(QIODevice::Append));
        QVERIFY(changed.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        changed.close();
        QCOMPARE(ElecbyteDocs::forFolder(folder)->trigger(QStringLiteral("time"))->summary,
                 QStringLiteral("Changed text here."));
    }

    void realPages()
    {
        const QString docsFolder = ElecbyteDocs::docsFolderOf({qEnvironmentVariable("OFS_CORPUS_MUGEN")});
        if (docsFolder.isEmpty())
            QSKIP("OFS_CORPUS_MUGEN is not set to a M.U.G.E.N folder with docs");
        SyntaxDatabase syntax;
        QVERIFY(syntax.load(Paths::dataDir() + QStringLiteral("/engines/mugen/syntax.xml")));
        const auto docs = ElecbyteDocs::forFolder(docsFolder);
        // Pages of 1.0 don't describe what came with 1.1, and those of 1.1 beta 1 lack Zoom.
        const bool pages11 = docs->trigger(QStringLiteral("CameraZoom")) != nullptr;
        QStringList missing;
        for (const SyntaxBlock& block : syntax.fileType(QStringLiteral("state"))->blocks) {
            if (block.section.compare(QLatin1String("State"), Qt::CaseInsensitive) != 0 || block.typeName.isEmpty() ||
                (!pages11 && block.minver == QLatin1String("1.1")) ||
                block.typeName.compare(QLatin1String("Zoom"), Qt::CaseInsensitive) == 0)
                continue;
            const ElecbyteDocs::Entry* entry = docs->controller(block.typeName);
            if (!entry || entry->summary.isEmpty())
                missing << block.typeName;
        }
        for (const SyntaxTrigger& trigger : syntax.triggers()) {
            if (!pages11 && trigger.minver == QLatin1String("1.1"))
                continue;
            QString name = trigger.name;
            name.remove(QLatin1Char('*'));
            const ElecbyteDocs::Entry* entry = docs->trigger(name);
            if (!entry || entry->summary.isEmpty())
                missing << name;
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
        const ElecbyteDocs::Entry* hitdef = docs->controller(QStringLiteral("HitDef"));
        QVERIFY(hitdef->params.contains(QStringLiteral("pausetime")));
        QVERIFY(!hitdef->params.value(QStringLiteral("pausetime")).summary.isEmpty());
    }

    void ikemenWikiSection()
    {
        const QString page = QStringLiteral(
            "# Controllers\n"
            "## <a name=\"new_mapset\">MapSet</a> (nightly build only)\n"
            "Sets a map value. Second sentence.\n"
            "\n"
            "<img src=\"\\\\server\\share\\x.png\"> ![a picture](http://example.com/p.png) and "
            "[the source](https://github.com/ikemen-engine/Ikemen-GO) and [elsewhere](https://example.com/).\n"
            "\n"
            "**Required parameters:**\n"
            "**map = *map_name* (string)**  \n"
            "The map to set.\n"
            "```ini\n"
            "# not a heading inside code\n"
            "type = MapSet\n"
            "```\n"
            "### <a name=\"new_mapset_value\">value</a>\n"
            "The value to store.\n"
            "## <a name=\"new_other\">Other</a>\n"
            "Another entry.\n");
        const IkemenWiki::Section map = IkemenWiki::extract(page, QStringLiteral("new_mapset"));
        QCOMPARE(map.title, QStringLiteral("MapSet (nightly build only)"));
        QCOMPARE(map.summary, QStringLiteral("Sets a map value."));
        QVERIFY(map.html.contains(QStringLiteral("type = MapSet")));
        QVERIFY(map.html.contains(QStringLiteral("not a heading inside code")));
        QVERIFY(map.html.contains(QStringLiteral("The value to store."))); // a lower heading belongs to the entry
        QVERIFY(!map.html.contains(QStringLiteral("Another entry.")));
        QVERIFY(map.html.contains(QStringLiteral("<a href=\"https://github.com/ikemen-engine/Ikemen-GO\">")));
        QVERIFY(map.html.contains(QStringLiteral("elsewhere")));
        QVERIFY(!map.html.contains(QStringLiteral("example.com")));
        QVERIFY(map.html.contains(QStringLiteral("<b>Required parameters:</b>")));
        QVERIFY(map.html.contains(QStringLiteral("<b><i>map_name</i></b>")));
        QVERIFY(map.html.contains(QStringLiteral("<pre><code>")));
        QVERIFY(!map.html.contains(QStringLiteral("server")));
        QVERIFY(!map.html.contains(QStringLiteral("<img")));
        QVERIFY(map.html.contains(QStringLiteral("a picture")));

        QCOMPARE(IkemenWiki::extract(page, QStringLiteral("new_mapset_value")).summary,
                 QStringLiteral("The value to store."));
        QVERIFY(IkemenWiki::extract(page, QStringLiteral("missing")).html.isEmpty());
    }

    void ikemenWikiAddresses()
    {
        QString page;
        QString anchor;
        QVERIFY(IkemenWiki::parseUrl(
            QStringLiteral("https://github.com/ikemen-engine/Ikemen-GO/wiki/State-controllers-(new)#new_mapset"), &page,
            &anchor));
        QCOMPARE(page, QStringLiteral("State-controllers-(new)"));
        QCOMPARE(anchor, QStringLiteral("new_mapset"));
        QVERIFY(IkemenWiki::parseUrl(
            QStringLiteral(
                "https://github.com/ikemen-engine/Ikemen-GO/wiki/Character-features#def_info_Fightfx.Prefix"),
            &page, &anchor));
        QCOMPARE(anchor, QStringLiteral("def_info_Fightfx.Prefix"));
        QVERIFY(!IkemenWiki::parseUrl(QString(), nullptr, nullptr));
        QVERIFY(!IkemenWiki::parseUrl(QStringLiteral("http://github.com/ikemen-engine/Ikemen-GO/wiki/X#y"), &page,
                                      &anchor));
        QVERIFY(!IkemenWiki::parseUrl(QStringLiteral("https://example.com/ikemen-engine/Ikemen-GO/wiki/X"), &page,
                                      &anchor));
        QVERIFY(!IkemenWiki::parseUrl(QStringLiteral("https://github.com/ikemen-engine/Ikemen-GO/wiki/../x"), &page,
                                      &anchor));
        QVERIFY(!IkemenWiki::parseUrl(QStringLiteral("https://github.com/ikemen-engine/Ikemen-GO/wiki/a/b#c"), &page,
                                      &anchor));
        QVERIFY(!IkemenWiki::parseUrl(QStringLiteral("https://github.com/ikemen-engine/Ikemen-GO/wiki/a#c\"d"), &page,
                                      &anchor));
    }

    void noDocs()
    {
        QTemporaryDir engine;
        QVERIFY(ElecbyteDocs::docsFolderOf({engine.path()}).isEmpty());
        QVERIFY(ElecbyteDocs::forFolder(engine.path())->isEmpty());
    }
};

QTEST_MAIN(ElecbyteDocsTest)
#include "ElecbyteDocsTest.moc"
