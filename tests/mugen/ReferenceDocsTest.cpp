#include "engines/mugen/MugenEngine.h"

#include "core/code/ZssContext.h"
#include "core/docs/ReferencePages.h"
#include "core/project/Project.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

Q_DECLARE_METATYPE(OFS::DocTopic)

using namespace OFS;
using namespace OFS::Mugen;

namespace {

DocTopic topicOf(const char* kind, const QString& name, const QString& param = {}, const QString& fileType = {})
{
    DocTopic topic;
    topic.kind = QLatin1String(kind);
    topic.name = name;
    topic.param = param;
    topic.fileType = fileType;
    return topic;
}

QString readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

} // namespace

class ReferenceDocsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_folder.isValid());
        QFile def(m_folder.filePath(QStringLiteral("ref.def")));
        QVERIFY(def.open(QIODevice::WriteOnly));
        def.write("[Info]\nname = \"Ref\"\nmugenversion = 1.1\n[Files]\ncns = ref.cns\nsprite = r.sff\nanim = r.air\n");
        def.close();
        QString error;
        m_project.reset(m_engine.openProject(def.fileName(), &error));
        QVERIFY2(m_project, qPrintable(error));
    }

    void pagesAndRows_data()
    {
        QTest::addColumn<DocTopic>("topic");
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("anchor");
        QTest::newRow("statedef") << topicOf("statedef", QStringLiteral("physics")) << "key.state.statedef.html"
                                  << "param-physics";
        QTest::newRow("trigger3") << topicOf("key", QStringLiteral("State"), QStringLiteral("trigger3"),
                                             QStringLiteral("state"))
                                  << "key.state.state.html" << "param-triggern";
        QTest::newRow("controller in a cmd")
            << topicOf("key", QStringLiteral("State"), QStringLiteral("persistent"), QStringLiteral("command"))
            << "key.state.state.html" << "param-persistent";
        QTest::newRow("data") << topicOf("key", QStringLiteral("Data"), QStringLiteral("life"), QStringLiteral("state"))
                              << "key.state.data.html" << "param-life";
        QTest::newRow("cmd statedef") << topicOf("key", QStringLiteral("StateDef"), {}, QStringLiteral("command"))
                                      << "key.state.statedef.html" << QString();
        QTest::newRow("bg") << topicOf("key", QStringLiteral("BG>Parallax"), QStringLiteral("width"),
                                       QStringLiteral("stage"))
                            << "key.stage.bg.html" << "param-width";
        QTest::newRow("title bg") << topicOf("key", QStringLiteral("TitleBG>Normal"), QStringLiteral("spriteno"),
                                             QStringLiteral("motif"))
                                  << "key.stage.bg.html" << "param-spriteno";
        QTest::newRow("player start") << topicOf("key", QStringLiteral("PlayerInfo"), QStringLiteral("p2startx"),
                                                 QStringLiteral("stage"))
                                      << "key.stage.playerinfo.html" << "param-pnstartx";
        QTest::newRow("air") << topicOf("air", QStringLiteral("Action"), QStringLiteral("time")) << "air.html"
                             << "param-time";
        QTest::newRow("zss") << topicOf("zss", QStringLiteral("ZSS"), QStringLiteral("let")) << "zss.html"
                             << "param-let";
        QTest::newRow("redirect") << topicOf("redirect", QStringLiteral("Root")) << "redirect.html" << "param-root";
        QTest::newRow("controller param") << topicOf("sctrl", QStringLiteral("HitDef"), QStringLiteral("pausetime"))
                                          << "sctrl.hitdef.html" << "param-pausetime";
    }

    void pagesAndRows()
    {
        QFETCH(DocTopic, topic);
        QFETCH(QString, file);
        QFETCH(QString, anchor);
        const DocPage page = m_engine.documentation(*m_project, topic);
        QVERIFY2(page.filePath.endsWith(QLatin1Char('/') + file), qPrintable(page.filePath));
        QCOMPARE(page.anchor, anchor);
        QVERIFY(!page.title.isEmpty());
        QVERIFY(!page.summary.isEmpty());
        QVERIFY(page.summary.size() < 300);
        QVERIFY(!page.source.isEmpty());
    }

    // Names come from the code, so they never leave the docs folder.
    void plainNamesOnly()
    {
        QVERIFY(
            !m_engine.documentationPage(*m_project, QStringLiteral("sctrl"), QStringLiteral("changestate")).isEmpty());
        QVERIFY(
            m_engine.documentationPage(*m_project, QStringLiteral("sctrl"), QStringLiteral("../../index")).isEmpty());
        QVERIFY(
            m_engine.documentationPage(*m_project, QStringLiteral("sctrl"), QStringLiteral("..\\..\\index")).isEmpty());
        QVERIFY(m_engine.documentationPage(*m_project, QStringLiteral("../en-us"), QStringLiteral("index")).isEmpty());
        QVERIFY(m_engine.documentationPage(*m_project, QStringLiteral("sctrl"), QStringLiteral("c:/x")).isEmpty());
        DocTopic topic;
        topic.kind = QStringLiteral("sctrl");
        topic.name = QStringLiteral("../../../index");
        QVERIFY(!m_engine.documentation(*m_project, topic).isValid());
    }

    // A screen pack key opens its written row, the one for every player.
    void screenPackPages()
    {
        DocPage page =
            m_engine.documentation(*m_project, topicOf("key", QStringLiteral("Lifebar"), QStringLiteral("p2.front.spr"),
                                                       QStringLiteral("fight")));
        QVERIFY2(page.filePath.endsWith(QStringLiteral("/key.fight.lifebar.html")), qPrintable(page.filePath));
        QCOMPARE(page.anchor, QStringLiteral("param-pn.front.spr"));
        QVERIFY(!page.summary.isEmpty());
        page = m_engine.documentation(*m_project, topicOf("key", QStringLiteral("Lifebar"),
                                                          QStringLiteral("p1.nothing"), QStringLiteral("fight")));
        QVERIFY(page.filePath.isEmpty());
        QCOMPARE(page.title, QStringLiteral("[Lifebar]"));
        QCOMPARE(page.summary, QStringLiteral("A key of the [Lifebar] section."));
    }

    // What only Ikemen GO has opens the Ikemen GO wiki.
    void everyKeyHasARow()
    {
        const SyntaxDatabase& db = *m_engine.syntax();
        QStringList missing;
        for (const char* fileType :
             {"char", "state", "command", "stage", "select", "fight", "motif", "storyboard", "font"}) {
            for (const SyntaxBlock& block : db.fileType(QLatin1String(fileType))->blocks) {
                if (block.section.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0 ||
                    block.name.startsWith(QLatin1Char(']')) || SyntaxDatabase::isIkemen(block.minver))
                    continue;
                const DocTopic header = topicOf("key", block.name, {}, QLatin1String(fileType));
                const DocPage page = m_engine.documentation(*m_project, header);
                if (page.filePath.isEmpty()) {
                    missing << QStringLiteral("%1 [%2]: no page").arg(QLatin1String(fileType), block.name);
                    continue;
                }
                const QString html = readFile(page.filePath);
                QStringList params;
                for (const SyntaxParam& param : db.params(QLatin1String(fileType), block)) {
                    if (!SyntaxDatabase::isIkemen(param.minver) && param.doc.isEmpty())
                        params << QString(param.name).replace(QLatin1Char('*'), QLatin1Char('1'));
                }
                if (db.isTypedSection(QLatin1String(fileType), block.section))
                    params << QStringLiteral("type");
                for (const QString& param : std::as_const(params)) {
                    if (!ReferencePages::findRow(html, param))
                        missing << QStringLiteral("%1 [%2] %3").arg(QLatin1String(fileType), block.name, param);
                }
            }
        }
        const QString air =
            readFile(m_engine.documentation(*m_project, topicOf("air", QStringLiteral("Action"))).filePath);
        for (const char* field : {"clsn1", "clsn2", "clsn1default", "clsn2default", "loopstart", "interpolate", "group",
                                  "image", "x", "y", "time", "flip", "trans", "xscale", "yscale", "angle"}) {
            if (!ReferencePages::findRow(air, QLatin1String(field)))
                missing << QStringLiteral("air %1").arg(QLatin1String(field));
        }
        const QString zss =
            readFile(m_engine.documentation(*m_project, topicOf("zss", QStringLiteral("ZSS"))).filePath);
        for (const QString& keyword : zssKeywords() + QStringList{QStringLiteral("function")}) {
            if (!ReferencePages::findRow(zss, keyword))
                missing << QStringLiteral("zss %1").arg(keyword);
        }
        const QString redirects =
            readFile(m_engine.documentation(*m_project, topicOf("redirect", QStringLiteral("Root"))).filePath);
        for (const char* name : {"parent", "root", "helper", "target", "partner", "enemy", "enemynear", "playerid"}) {
            if (!ReferencePages::findRow(redirects, QLatin1String(name)))
                missing << QStringLiteral("redirect %1").arg(QLatin1String(name));
        }
        const QString state = readFile(
            m_engine.documentation(*m_project, topicOf("key", QStringLiteral("State"), {}, QStringLiteral("state")))
                .filePath);
        for (const char* key : {"type", "triggerall", "trigger1", "persistent", "ignorehitpause"}) {
            if (!ReferencePages::findRow(state, QLatin1String(key)))
                missing << QStringLiteral("state %1").arg(QLatin1String(key));
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));
    }

private:
    QTemporaryDir m_folder;
    MugenEngine m_engine;
    std::unique_ptr<Project> m_project;
};

QTEST_MAIN(ReferenceDocsTest)
#include "ReferenceDocsTest.moc"
