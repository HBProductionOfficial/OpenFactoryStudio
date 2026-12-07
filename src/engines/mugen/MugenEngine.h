#pragma once

#include "core/engine/Engine.h"

#include <QHash>
#include <QMutex>

#include <memory>
#include <mutex>

namespace OFS {
class SyntaxDatabase;
}

namespace OFS::Mugen {

namespace Optimize {
struct GameUse;
}

class MugenEngine : public Engine
{
    Q_OBJECT

public:
    explicit MugenEngine(QObject* parent = nullptr);
    ~MugenEngine() override;

    // The engine's name: its settings file, data folder and options page are named after it.
    static constexpr QLatin1StringView Id{"mugen"};
    QString name() const override;
    QString displayName() const override;
    QList<EngineVersion> versions() const override;
    static QList<EngineVersion> versionList();
    static QString versionName(const QString& id);
    QList<ProjectTypeInfo> projectTypes() const override;
    QStringList projectExtensions() const override;

    void initialize(AppContext& context) override;
    QList<EditorInfo> editors() const override;
    QList<MenuSpec> menus() const override;
    QList<MenuItemSpec> toolsMenuItems() const override;
    Project* openProject(const QString& filePath, QString* error) override;
    Project* newProject(const QString& typeId, const QString& folder, QString* error,
                        const QString& variant = QString()) override;
    QString codeTemplateText(const QString& text, const QString& fileType) const override;
    static bool isPlainCode(const QString& fileType);
    Project* openSingleFile(const QString& filePath, QString* error) override;
    QString singleFileFilter() const override;
    QMap<QString, QVariantMap> scriptEnums() const override;
    QString scriptProjectTypeId(int value) const override;
    int scriptProjectType(const QString& typeId) const override;
    QMap<int, QString> scriptFileFilters() const override;
    EngineWorkspace* createWorkspace(const QString& editorId, Project& project, AppContext& context,
                                     QWidget* parent) override;
    EngineDebugSession* createDebugSession(Project& project, QObject* parent) override;
    const SyntaxDatabase* syntax() const override;
    const CompletionModels* completion() const override;
    QStringList codeTemplateDirs(const QString& editorId) const override;
    RunCopy prepareRun(const Project& project, const QString& engineDir) const override;
    RunPlan planRun(const Project& project, const RunCopy& copy, const QString& executable,
                    const QString& parameters) const override;
    QString runLogFile(const QString& engineDir) const override;
    QString runItemFile(const QString& engineDir, RunItem item, const QString& name) const override;
    RunInstall planRunInstall(RunItem item, const QString& source, const QString& engineDir) const override;
    QList<OutlineNode> outline(const Project& project, const QString& editorId, const QString& text) const override;
    VariableUsage variableUsage(const Project& project, const QString& editorId, const QString& text) const override;
    QStringList toolActions() const override;
    void scaleContactBoxes(Project& project, const QList<QPair<int, int>>& sprites, double widthScale,
                           double heightScale) override;
    bool hasContactBoxes() const override { return true; }
    QImage portrait(Project& project) const override;
    void runTool(const QString& actionId, const ToolContext& context) override;

protected:
    QStringList documentationVariants(const Project& project) const override;

public:
    QString syntaxFileType(const Project& project, const QString& editorId) const override;
    QString syntaxFileTypeForText(const Project& project, const QString& editorId, const QString& text) const override;
    IssueList validate(const Project& project, const QString& editorId, const QString& text) const override;
    DocPage documentation(const Project& project, const DocTopic& topic) const override;
    QList<DocTopic> documentationIndex(const Project& project) const override;
    CodeReference codeReference(const QTextDocument& document, int position, const QString& fileType) const override;
    CodeDefinition codeDefinition(const Project& project, const CodeReference& reference) const override;
    QList<SearchHit> codeReferences(const Project& project, const CodeReference& reference,
                                    bool withDefinitions = false) const override;
    QList<CodeColor> codeColors(const QTextBlock& block, const QString& fileType) const override;
    CodeTargets codeTargets(const Project& project) const override;
    OptimizeReport optimizeReport(const Project& project, const OptimizeOptions& options = {}) const override;
    KeptPalettes keptPalettes(const Project& project) const override;
    // In the order M.U.G.E.N reads them: st, then st0 to st9 by their number, then the commands.
    // The first [Statedef] with a number wins.
    QStringList ownStateFiles(const Project& project) const;
    IssueList checkReferences(const QString& text, const QString& fileType, const CodeTargets& targets) const override;

private:
    void exportHtml(const ToolContext& context);
    QString elecbyteDocsFolder(const Project& project) const;
    QString ikemenDocAddress(const DocTopic& topic) const;
    DocPage ikemenDocumentation(const DocTopic& topic, const QString& address) const;
    QString commonStatesFile(const Project& project) const;
    QStringList stateFiles(const Project& project) const;
    QStringList commandFiles(const Project& project) const;
    QStringList codeFiles(const Project& project, bool character) const;
    OptimizeReport buildOptimizeReport(const Project& project, const OptimizeOptions& options,
                                       const Optimize::GameUse& game) const;
    // What a report depends on, or empty when that can't be told quickly.
    QByteArray optimizeKey(const Project& project, const OptimizeOptions& options, const Optimize::GameUse& game,
                           bool character) const;
    struct OptimizeMemo
    {
        QByteArray key;
        OptimizeReport report;
    };
    mutable QMutex m_optimizeMutex;
    mutable QHash<QString, OptimizeMemo> m_optimizeMemo;
    mutable QStringList m_optimizeOrder; // the projects of m_optimizeMemo, the last one first
    // Loaded on first use, which can be in an analysis thread: once, and only seen when complete.
    mutable std::once_flag m_syntaxLoaded;
    mutable std::unique_ptr<SyntaxDatabase> m_syntax;
    mutable std::once_flag m_completionLoaded;
    mutable std::unique_ptr<CompletionModels> m_completion;
    AppContext* m_context = nullptr;
};

} // namespace OFS::Mugen
