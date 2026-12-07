#include "core/engine/Engine.h"

#include "core/code/CodeOutline.h"
#include "core/code/Snippet.h"
#include "core/code/VariableUsage.h"
#include "core/project/ProjectSearch.h"

#include "core/app/Paths.h"
#include "core/docs/ReferencePages.h"
#include "core/docs/SafeHtml.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>

namespace OFS {

Engine::Engine(QObject* parent)
    : QObject(parent)
{}

Engine::~Engine() = default;

void Engine::initialize(AppContext&) {}

EditorInfo Engine::editor(const QString& id) const
{
    for (const EditorInfo& e : editors()) {
        if (e.id == id)
            return e;
    }
    return {};
}

Project* Engine::newProject(const QString& typeId, const QString& folder, QString* error, const QString& variant)
{
    Q_UNUSED(folder)
    Q_UNUSED(variant)
    if (error)
        *error = tr("%1 has no blank project of type '%2'.").arg(displayName(), typeId);
    return nullptr;
}

Project* Engine::openSingleFile(const QString& filePath, QString* error)
{
    if (error)
        *error = tr("'%1' is not a file %2 can open.").arg(QDir::toNativeSeparators(filePath), displayName());
    return nullptr;
}

QString Engine::singleFileFilter() const
{
    return {};
}

QString Engine::scriptName() const
{
    return name().toUpper();
}

QString Engine::scriptProjectTypeId(int value) const
{
    const QList<ProjectTypeInfo> types = projectTypes();
    return value >= 0 && value < types.size() ? types[value].id : QString();
}

int Engine::scriptProjectType(const QString& typeId) const
{
    const QList<ProjectTypeInfo> types = projectTypes();
    for (int i = 0; i < types.size(); ++i) {
        if (types[i].id == typeId)
            return i;
    }
    return -1;
}

QMap<QString, QVariantMap> Engine::scriptEnums() const
{
    QVariantMap types;
    for (const ProjectTypeInfo& type : projectTypes())
        types.insert(type.id, type.id);
    return {{QStringLiteral("ProjectType"), types}};
}

QString Engine::projectFileFilter() const
{
    QStringList patterns;
    for (const QString& ext : projectExtensions())
        patterns << QStringLiteral("*.") + ext;
    return QStringLiteral("%1 (%2)").arg(displayName(), patterns.join(QLatin1Char(' ')));
}

bool Engine::canOpen(const QString& filePath) const
{
    return projectExtensions().contains(QFileInfo(filePath).suffix(), Qt::CaseInsensitive);
}

QString Engine::syntaxFileType(const Project&, const QString&) const
{
    return {};
}

IssueList Engine::validate(const Project&, const QString&, const QString&) const
{
    return {};
}

QString Engine::syntaxFileTypeForText(const Project& project, const QString& editorId, const QString& text) const
{
    Q_UNUSED(text);
    return syntaxFileType(project, editorId);
}

QImage Engine::portrait(Project& project) const
{
    Q_UNUSED(project);
    return {};
}

QStringList Engine::documentationVariants(const Project& project) const
{
    Q_UNUSED(project);
    return {QStringLiteral("common")};
}

QString Engine::documentationPage(const Project& project, const QString& kind, const QString& name) const
{
    // Names come from the code being edited, so they must stay a plain file name inside the docs folder.
    static const QRegularExpression plain(QStringLiteral("^[a-z0-9_.-]*$"));
    if (kind.isEmpty() || !plain.match(kind.toLower()).hasMatch() || !plain.match(name.toLower()).hasMatch() ||
        kind.contains(QLatin1String("..")) || name.contains(QLatin1String("..")))
        return {};
    const QString file = (name.isEmpty() ? kind.toLower() : kind.toLower() + QLatin1Char('.') + name.toLower()) +
                         QStringLiteral(".html");
    QStringList languages{m_language};
    if (m_language.compare(SourceLanguage, Qt::CaseInsensitive) != 0)
        languages << SourceLanguage;
    for (const QString& root : {userDataDir(), dataDir()}) {
        for (const QString& language : std::as_const(languages)) {
            for (const QString& variant : documentationVariants(project)) {
                const QString path = QStringLiteral("%1/docs/%2/%3/%4").arg(root, language, variant, file);
                if (QFileInfo::exists(path))
                    return path;
            }
        }
    }
    return {};
}

QList<DocTopic> Engine::documentationIndex(const Project&) const
{
    return {};
}

CodeReference Engine::codeReference(const QTextDocument&, int, const QString&) const
{
    return {};
}

CodeDefinition Engine::codeDefinition(const Project&, const CodeReference&) const
{
    return {};
}

QList<SearchHit> Engine::codeReferences(const Project&, const CodeReference&, bool) const
{
    return {};
}

QList<CodeColor> Engine::codeColors(const QTextBlock&, const QString&) const
{
    return {};
}

CodeTargets Engine::codeTargets(const Project&) const
{
    return {};
}

OptimizeReport Engine::optimizeReport(const Project&, const OptimizeOptions&) const
{
    return {};
}

KeptPalettes Engine::keptPalettes(const Project&) const
{
    return {};
}

IssueList Engine::checkReferences(const QString&, const QString&, const CodeTargets&) const
{
    return {};
}

DocPage Engine::documentation(const Project& project, const DocTopic& topic) const
{
    if (topic.kind == QLatin1String("link"))
        return {};
    const QString param = ReferencePages::paramOf(topic);
    for (const QString& stem : ReferencePages::stems(topic, syntax())) {
        DocPage page;
        page.filePath =
            documentationPage(project, stem.section(QLatin1Char('.'), 0, 0), stem.section(QLatin1Char('.'), 1));
        if (page.filePath.isEmpty())
            continue;
        QFile file(page.filePath);
        if (file.size() > 1024 * 1024 || !file.open(QIODevice::ReadOnly))
            continue;
        const QString html = QString::fromUtf8(file.readAll());
        ReferencePages::Row row;
        // A key the page leaves out is better told by what the syntax database knows about it.
        const bool hasRow = ReferencePages::findRow(html, param, &row);
        if (!param.isEmpty() && !hasRow && topic.kind == QLatin1String("key"))
            break;
        page.title = ReferencePages::pageTitle(html);
        if (page.title.isEmpty())
            page.title = topic.name;
        page.source = tr("From Open Factory Studio's reference");
        page.anchor = row.anchor;
        page.summary = row.summary;
        if (page.summary.isEmpty()) {
            static const QRegularExpression paragraph(QStringLiteral("<p>(.*?)</p>"),
                                                      QRegularExpression::CaseInsensitiveOption |
                                                          QRegularExpression::DotMatchesEverythingOption);
            const QRegularExpressionMatch m = paragraph.match(html);
            if (m.hasMatch())
                page.summary = SafeHtml::firstSentence(SafeHtml::plainText(m.captured(1)));
        }
        return page;
    }
    if (topic.kind == QLatin1String("key") && syntax())
        return ReferencePages::generated(*syntax(), topic.fileType, topic.name, topic.param);
    return {};
}

RunCopy Engine::prepareRun(const Project& project, const QString& engineDir) const
{
    Q_UNUSED(project);
    Q_UNUSED(engineDir);
    RunCopy copy;
    copy.error = tr("This engine cannot run projects.");
    return copy;
}

bool RunPlan::needsPlayers() const
{
    return std::any_of(players.cbegin(), players.cend(), [](const RunPlayer& player) { return !player.found; });
}

QString Engine::runItemFile(const QString& engineDir, RunItem item, const QString& name) const
{
    Q_UNUSED(engineDir);
    Q_UNUSED(item);
    Q_UNUSED(name);
    return {};
}

RunInstall Engine::planRunInstall(RunItem item, const QString& source, const QString& engineDir) const
{
    Q_UNUSED(item);
    Q_UNUSED(source);
    Q_UNUSED(engineDir);
    RunInstall install;
    install.error = tr("This engine cannot add characters or stages to its folder.");
    return install;
}

RunPlan Engine::planRun(const Project& project, const RunCopy& copy, const QString& executable,
                        const QString& parameters) const
{
    Q_UNUSED(project);
    Q_UNUSED(executable);
    RunPlan plan;
    // The name goes in after the split, so a folder name with spaces or quotes stays one argument.
    plan.arguments = QProcess::splitCommand(parameters);
    for (QString& argument : plan.arguments)
        argument.replace(QStringLiteral("%0"), copy.name);
    return plan;
}

QString Engine::runLogFile(const QString& engineDir) const
{
    Q_UNUSED(engineDir);
    return {};
}

QList<OutlineNode> Engine::outline(const Project& project, const QString& editorId, const QString& text) const
{
    Q_UNUSED(project);
    Q_UNUSED(editorId);
    return sectionOutline(text);
}

void Engine::scaleContactBoxes(Project& project, const QList<QPair<int, int>>& sprites, double widthScale,
                               double heightScale)
{
    Q_UNUSED(project);
    Q_UNUSED(sprites);
    Q_UNUSED(widthScale);
    Q_UNUSED(heightScale);
}

void Engine::runTool(const QString& actionId, const ToolContext& context)
{
    Q_UNUSED(actionId);
    Q_UNUSED(context);
}

VariableUsage Engine::variableUsage(const Project& project, const QString& editorId, const QString& text) const
{
    Q_UNUSED(project);
    Q_UNUSED(editorId);
    Q_UNUSED(text);
    return {};
}

QStringList Engine::codeTemplateDirs(const QString& editorId) const
{
    Q_UNUSED(editorId);
    return {};
}

SnippetLibrary& Engine::snippets()
{
    if (!m_snippets) {
        m_snippets = std::make_unique<SnippetLibrary>();
        reloadSnippets();
    }
    return *m_snippets;
}

void Engine::reloadSnippets()
{
    if (!m_snippets)
        m_snippets = std::make_unique<SnippetLibrary>();
    m_snippets->load({dataDir() + QStringLiteral("/snippets"), userSnippetDir()});
}

QString Engine::userSnippetDir() const
{
    return userDataDir() + QStringLiteral("/snippets");
}

QString Engine::dataDir() const
{
    return Paths::engineDataDir(name());
}

QString Engine::userDataDir() const
{
    return Paths::userEngineDir(name());
}

} // namespace OFS
