#include "GuiTestSupport.h"
#include "core/actions/ActionRegistry.h"
#include "core/code/CodeEditor.h"
#include "core/code/CodeHighlighter.h"
#include "core/project/Project.h"
#include "shell/CodePage.h"
#include "shell/ControllerTemplatesWidget.h"
#include "shell/MainWindow.h"
#include "shell/ProjectView.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QCompleter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextLayout>

using namespace OFS;
using namespace OFS::GuiTest;

namespace {

const char* const kStates = "# Sound helper\n"
                            "[Function Snd(b, s)]\n"
                            "playSnd{value: S $b, $s}\n"
                            "\n"
                            "# Stand\n"
                            "[StateDef 0; type: S; physics: S; anim: 0;]\n"
                            "if command = \"x\" {\n"
                            "    changeState{value: 200}\n"
                            "}\n"
                            "\n"
                            "# Light punch\n"
                            "[StateDef 200; type: S; anim: 200;]\n"
                            "call Snd(5, 0);\n"
                            "chngeState{value: 0}\n"
                            "if moveContact {\n"
                            "    turn{}\n"
                            "}\n";

} // namespace

class ZssEditorTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_context = makeContext();
        QVERIFY(m_dir.isValid());
        writeFile(m_dir.filePath("zss.def"), "[Info]\nname = \"Zss\"\nikemenversion = 1.0\n"
                                             "[Files]\ncmd = zss.cmd\ncns = zss.cns\nst = zss.zss\nanim = zss.air\n");
        writeFile(m_dir.filePath("zss.cns"), "[Data]\nlife = 1000\n");
        writeFile(m_dir.filePath("zss.cmd"), "[Command]\nname = \"x\"\ncommand = x\n[Statedef -1]\n");
        writeFile(m_dir.filePath("zss.air"), "[Begin Action 0]\n0,0, 0,0, 10\n\n[Begin Action 200]\n0,0, 0,0, 5\n");
        writeFile(m_dir.filePath("zss.zss"), kStates);
    }

    void cleanupTestCase() { delete m_context; }

    void init()
    {
        m_window = new MainWindow(*m_context);
        m_window->resize(1200, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QVERIFY(m_window->openProject(m_dir.filePath("zss.def")));
        m_view = m_window->currentProjectView();
        QVERIFY(m_view);
        m_editor = openStates("zss.zss");
        QVERIFY(m_editor);
    }

    void cleanup()
    {
        delete m_window;
        m_window = nullptr;
        m_view = nullptr;
        m_editor = nullptr;
    }

    void highlightsAndComments()
    {
        QCOMPARE(m_editor->fileType(), QStringLiteral("zss"));
        auto colored = [&](const QString& word, const char* role) {
            const QTextBlock block = m_editor->document()->find(word).block();
            const int column = int(block.text().indexOf(word));
            const QColor color = m_editor->highlighter()->format(QLatin1String(role)).foreground().color();
            for (const QTextLayout::FormatRange& range : block.layout()->formats()) {
                if (range.start == column && range.format.foreground().color() == color)
                    return true;
            }
            return false;
        };
        QVERIFY(colored(QStringLiteral("changeState"), "block_type"));
        // A trigger before the "{" of an if is still a trigger.
        QVERIFY(colored(QStringLiteral("moveContact"), "function"));
        QVERIFY(colored(QStringLiteral("turn"), "block_type"));

        placeCursor("call Snd", 0);
        trigger("code_comment");
        QCOMPARE(m_editor->textCursor().block().text(), QStringLiteral("#call Snd(5, 0);"));
        m_editor->undo();

        // Shift+Enter breaks the line like Enter, so the line numbers stay those of the file.
        const int blocks = m_editor->document()->blockCount();
        placeCursor("call Snd", 0);
        QTest::keyClick(m_editor, Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(m_editor->document()->blockCount(), blocks + 1);
        QVERIFY(!m_editor->toPlainText().contains(QChar(QChar::LineSeparator)));
        m_editor->undo();
    }

    void checksAndOutline()
    {
        const QString path = m_dir.filePath("zss.zss");
        QTRY_VERIFY(!m_view->issues().value(path).isEmpty());
        const IssueList issues = m_view->issues().value(path);
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.first().message, QStringLiteral("Unknown type 'chngeState'"));
        QCOMPARE(issues.first().fix, QStringLiteral("ChangeState"));
        QStringList outline;
        for (const OutlineNode& node : m_view->outlines().value(path))
            outline << node.text;
        QCOMPARE(outline, (QStringList{"Function Snd(b, s)", "0 - Stand", "200 - Light punch"}));
    }

    void goToDefinition()
    {
        placeCursor("Snd(5", 1);
        trigger("code_goto_definition");
        QCOMPARE(m_editor->textCursor().blockNumber(), 1);
        placeCursor("value: 200", 8);
        trigger("code_goto_definition");
        QVERIFY(m_editor->textCursor().block().text().startsWith(QLatin1String("[StateDef 200")));
    }

    void completionAndDocs()
    {
        auto complete = [&](const QString& typed) {
            QTextCursor end(m_editor->document());
            end.movePosition(QTextCursor::End);
            m_editor->setTextCursor(end);
            m_editor->setFocus();
            QTest::keyClicks(m_editor, typed);
            QStringList words;
            if (QTest::qWaitFor([&] { return m_editor->isCompleting(); }, 2000)) {
                const QAbstractItemModel* model = m_editor->completer()->popup()->model();
                for (int row = 0; row < model->rowCount(); ++row)
                    words << model->index(row, 0).data().toString();
            }
            m_editor->completer()->popup()->hide();
            while (m_editor->document()->isUndoAvailable())
                m_editor->undo();
            return words;
        };
        QVERIFY(complete(QStringLiteral("chan")).contains(QStringLiteral("ChangeState")));
        const QStringList params = complete(QStringLiteral("changeState{va"));
        QVERIFY2(params.contains(QStringLiteral("value")), qPrintable(params.join(", ")));
        QVERIFY(!params.contains(QStringLiteral("ChangeState")));
        QVERIFY(complete(QStringLiteral("if ti")).contains(QStringLiteral("Time")));

        auto topicAt = [&](const char* text, int skip) {
            const DocTopic topic = m_editor->documentationTopic(position(text, skip));
            return QStringList{topic.kind, topic.name, topic.param}.join(QLatin1Char('/'));
        };
        QCOMPARE(topicAt("changeState", 3), QStringLiteral("sctrl/ChangeState/"));
        QCOMPARE(topicAt("value: 200", 2), QStringLiteral("sctrl/ChangeState/value"));
        QCOMPARE(topicAt("command =", 2), QStringLiteral("trigger/Command/"));
        QCOMPARE(topicAt("physics:", 2), QStringLiteral("statedef/physics/"));
        QCOMPARE(topicAt("# Stand", 3), QStringLiteral("//"));
    }

    void templates()
    {
        auto* page = qobject_cast<CodePage*>(m_view->fileTabs(QStringLiteral("states"))->currentWidget());
        QVERIFY(page);
        auto* templates = page->findChild<ControllerTemplatesWidget*>();
        QVERIFY(templates);
        QTextCursor end(m_editor->document());
        end.movePosition(QTextCursor::End);
        m_editor->setTextCursor(end);
        Q_EMIT templates->insertRequested(QStringLiteral("[State 0, PosAdd]\ntype = PosAdd\ntrigger1 =\nx = 0\n"));
        QVERIFY(m_editor->toPlainText().endsWith(QStringLiteral("posAdd{\n    x: 0;\n}\n")));
        m_editor->undo();
    }

private:
    void trigger(const char* id)
    {
        QAction* action = m_context->actions().action(QLatin1String(id));
        QVERIFY2(action && action->isEnabled(), id);
        action->trigger();
    }

    CodeEditor* openStates(const char* file)
    {
        m_context->actions().action("editor_st")->trigger();
        QTabWidget* tabs = m_view->fileTabs(QStringLiteral("states"));
        for (int i = 0; tabs && i < tabs->count(); ++i) {
            if (tabs->widget(i)->property("filePath").toString().endsWith(QLatin1String(file)))
                tabs->setCurrentIndex(i);
        }
        return m_view->currentCodeEditor();
    }

    int position(const char* text, int skip) const
    {
        return int(m_editor->toPlainText().indexOf(QLatin1String(text))) + skip;
    }

    void placeCursor(const char* text, int skip)
    {
        QTextCursor cursor = m_editor->textCursor();
        cursor.setPosition(position(text, skip));
        m_editor->setTextCursor(cursor);
    }

    AppContext* m_context = nullptr;
    QTemporaryDir m_dir;
    MainWindow* m_window = nullptr;
    ProjectView* m_view = nullptr;
    CodeEditor* m_editor = nullptr;
};

QTEST_MAIN(ZssEditorTest)
#include "ZssEditorTest.moc"
