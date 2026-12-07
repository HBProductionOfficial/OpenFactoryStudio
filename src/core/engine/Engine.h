#pragma once

#include "core/CoreExport.h"
#include "core/actions/MenuSpec.h"
#include "core/app/Languages.h"
#include "core/code/CodeReference.h"
#include "core/docs/Documentation.h"
#include "core/editors/EditorInfo.h"
#include "core/syntax/Issue.h"

#include <QIcon>
#include <QMutex>
#include <QRect>

#include <QImage>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtPlugin>
#include <algorithm>

#include <atomic>
#include <functional>
#include <memory>

class QTextBlock;
class QTextDocument;
class QWidget;

namespace OFS {

class AppContext;
class EngineDebugSession;
class EngineWorkspace;

class AppContext;
class CompletionModels;
struct OutlineNode;
class Project;
struct SearchHit;
class SnippetLibrary;
class SyntaxDatabase;
struct VariableUsage;

struct EngineVersion
{
    QString id;
    QString name;
};

// When copies merge, this place names the copy that stays instead.
struct OptimizeReference
{
    QString filePath;
    int line = 0;  // from 0
    int start = 0; // in the line
    int end = 0;
};

struct OptimizeCopy
{
    int number = 0; // the group of a sprite, sound or palette, or the number of an animation or state
    int index = 0;  // the number of a sprite, sound or palette in its group
    int position = 0;
    int length = 0; // the lines of a [Statedef]
    QString filePath;
    QString note;     // how it differs from the first copy
    QString mustStay; // why it can't go, or empty
    qint64 saves = 0;
    QList<OptimizeReference> references; // for copies with other numbers
};

// A sprite only unused animations show. It goes with them, once every one of them goes.
struct OptimizeFreed
{
    QString filePath;
    QList<int> positions; // its copies in the sprite file
    int group = 0;
    int number = 0;
    qint64 saves = 0;
    QList<int> alsoShownBy; // the other unused animations that show it
};

// `position` counts from 0: in the file for sprites, sounds and palettes, among the file's animations for animations.
// Code items take `length` lines from line `position`, comments above included; the header is on line `index`.
struct OptimizeItem
{
    enum class Kind
    {
        Sprite,
        Animation,
        Sound,
        State,
        Controller, // one that never runs
        Command,
        Palette,
        SameFrames,         // an animation with the frames of another, only listed: the code plays it by number
        File,               // only listed: nothing removes it
        SharedPicture,      // a sprite that stores a picture another sprite has: it shares that one
        Border,             // a sprite with a transparent border, which is cropped to `area` where it stays
        SameColors,         // a palette with the colors of another: its sprites move to that one
        CommentedAnimation, // an animation that is commented out: `lines` go
        RepeatedBoxes,      // boxes that frames in a row repeat: `lines` go and `rewrites` make one default block
        MonoSound,          // a stereo sound whose two channels are the same, which is stored in mono
        SameSound,          // a sound with the data of another, only listed: the code plays it by number
        CommentedCode,      // a [State], [Statedef] or [Command] that is commented out
    };
    Kind kind = Kind::Sprite;
    int number = 0; // the group of a sprite, sound or palette, or the number of an animation or state
    int index = 0;  // the number of a sprite, sound or palette in its group
    int position = 0;
    QString filePath;
    // Why it is listed, or how a second copy compares with the copy the engine uses.
    QString note;
    int length = 0;
    QString name; // of a command, or a controller's header
    // For a second copy, the copy the engine uses. For SameFrames, the animation with the same frames.
    QString usedFilePath;
    int usedPosition = -1;
    int usedLength = 0;
    qint64 saves = 0; // bytes, or lines for what is in a text file
    QList<int> lines;
    QList<std::pair<int, QString>> rewrites;
    QRect area;
    // The copy at `stays` stays and the others go, apart from those that must stay.
    // In SameFrames, SameSound and SameColors groups, code that names a copy that goes then names the one that stays.
    QList<OptimizeCopy> copies;
    int stays = 0;
    // A sprite that stays instead of the first copy takes its axis and palette, so it shows the same way.
    bool takeAxis = true;
    bool takePalette = true;

    // An unused animation: the sprites that go with it when `withSprites` is on.
    QList<OptimizeFreed> freed;
    bool withSprites = true;
    // Why it may still be used. Such an item is ticked only on its own, never with its area or check.
    QString caution;

    bool isGroup() const { return !copies.isEmpty(); }
    qint64 freedSaves() const
    {
        qint64 total = 0;
        for (const OptimizeFreed& sprite : freed)
            total += sprite.alsoShownBy.isEmpty() ? sprite.saves : 0;
        return withSprites ? total : 0;
    }
    bool isDuplicate() const { return usedPosition >= 0 || isGroup(); }
    bool goes(int copy) const
    {
        return copy != stays && copy >= 0 && copy < copies.size() && copies.at(copy).mustStay.isEmpty();
    }
    // The engine uses the first copy of a number that is left, so every copy before this one must be able to go.
    bool canStay(int copy) const
    {
        if (copy < 0 || copy >= copies.size())
            return false;
        if (kind != Kind::Sprite && kind != Kind::Animation && kind != Kind::Sound && kind != Kind::State)
            return true;
        return std::all_of(copies.cbegin(), copies.cbegin() + copy,
                           [](const OptimizeCopy& before) { return before.mustStay.isEmpty(); });
    }
    qint64 groupSaves() const
    {
        qint64 total = 0;
        for (int i = 0; i < copies.size(); ++i)
            total += goes(i) ? copies.at(i).saves : 0;
        return total;
    }
    bool canApply() const
    {
        if (kind == Kind::File)
            return false;
        if (!isGroup())
            return kind != Kind::SameFrames && kind != Kind::SameSound;
        if (!canStay(stays))
            return false;
        for (int i = 0; i < copies.size(); ++i) {
            if (goes(i))
                return true;
        }
        return false;
    }
    bool inText() const
    {
        return kind == Kind::Animation || kind == Kind::State || kind == Kind::Controller || kind == Kind::Command ||
               kind == Kind::SameFrames || kind == Kind::CommentedAnimation || kind == Kind::RepeatedBoxes ||
               kind == Kind::CommentedCode;
    }
};

// A number the user keeps out of Tools > Optimize project, because other characters may use it on this one.
// A Sprite or Sound has a group `number` and an `index`, and an Animation or State only a number.
struct OptimizeKept
{
    OptimizeItem::Kind kind = OptimizeItem::Kind::Animation;
    int number = 0;
    int index = 0;

    bool operator==(const OptimizeKept&) const = default;
};

// Palettes the code switches to (RemapPal and the like), which stay even when no sprite uses them.
struct KeptPalettes
{
    bool all = false;                    // the code works a palette group out, so any palette may be the one
    QList<std::pair<int, int>> palettes; // group and number, or -1 for every number of the group

    bool keeps(int group, int number) const
    {
        return all || std::any_of(palettes.cbegin(), palettes.cend(), [group, number](const auto& kept) {
                   return kept.first == group && (kept.second < 0 || kept.second == number);
               });
    }
};

// Set on the searching thread and read by the window. Setting `canceled` stops the engine at its next step.
struct OptimizeProgress
{
    std::atomic<int> step{0};
    std::atomic<int> steps{0};
    std::atomic<bool> canceled{false};

    void setStep(int number, int count, const QString& what)
    {
        const QMutexLocker lock(&m_mutex);
        m_text = what;
        steps = count;
        step = number;
    }
    QString text() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_text;
    }

private:
    mutable QMutex m_mutex;
    QString m_text;
};

struct OptimizeOptions
{
    QList<OptimizeKept> kept;
    bool fresh = false; // search again even when nothing changed since the last report
    OptimizeProgress* progress = nullptr;
};

struct OptimizeReport
{
    bool supported = false;
    bool canceled = false;
    QList<OptimizeItem> items;
    // What is never listed, because the engine or other characters use it.
    QStringList kept;
};

struct ProjectTypeInfo
{
    QString id; // "char", "stage", "font", "storyboard", "motif", "fight" or "select"
    QString name;
};

// Copy of a project made in the engine folder for Run in engine.
struct OFS_CORE_EXPORT RunCopy
{
    QString name;
    QStringList files;
    QStringList folders;
    QString error;
    bool inPlace = false;   // already in the engine folder and runs from there
    QString root;           // the engine folder the files and folders are in
    mutable QString record; // the list remember() wrote the copy down in, until remove()

    bool isValid() const { return error.isEmpty() && !name.isEmpty(); }
    // Writes the copy down in <userDir>/run-copies.txt until remove(), so a later start can clean up after a crash.
    // A copy without a root isn't written down.
    void remember(const QString& userDir);
    void remove() const;
    // Takes away copies written down by programs that aren't running anymore.
    // Only files inside the copy's engine folder that nothing changed since are deleted.
    static void removeLeftovers(const QString& userDir);
};

struct RunPlayer
{
    int argument = -1;  // its place in RunPlan::arguments
    int number = 0;     // 1 for player 1
    QString name;       // as the command line names it, empty when one has to be picked
    bool found = false; // the engine folder has it, or it is the project's own run copy
};

struct RunStage
{
    int argument = -1; // its place in RunPlan::arguments, -1 when the line names no stage of its own
    QString name;
    bool found = true; // the engine folder has it
};

// When a character or the stage is missing, the program asks for one the engine folder has in its place.
struct OFS_CORE_EXPORT RunPlan
{
    QStringList arguments;
    QList<RunPlayer> players;
    QStringList characters; // what the engine folder has, as the command line names them
    RunStage stage;
    QStringList stages; // what the engine folder has, when the stage is missing
    // What would stop the engine, one sentence each. The program asks before it runs anyway.
    QStringList problems;

    bool needsPlayers() const;
    bool needsStage() const { return stage.argument >= 0 && !stage.found; }
};

enum class RunItem
{
    Character,
    Stage,
};

// A character or stage copied into an engine folder, for a run that names it.
struct OFS_CORE_EXPORT RunInstall
{
    QString name;                             // how the command line names it once it is there
    QList<std::pair<QString, QString>> files; // from, to
    QStringList notFound;                     // files its definition names that weren't there to copy
    QStringList kept;                         // files the engine already has, which stay as they are
    QStringList leftOut;                      // files of a type it may not bring, like a program
    qint64 bytes = 0;
    QString error;

    bool isValid() const { return error.isEmpty() && !files.isEmpty(); }
    // Never writes over a file. `progress` gets the files done so far and returns false to stop.
    // When it stops or fails, the files it copied are taken away again.
    bool copy(QString* problem, const std::function<bool(int)>& progress = {}) const;
};

// Command line that starts an engine on a run copy, with %0 replaced by the copy's name.
struct EngineLaunch
{
    QString program;
    QStringList arguments;
    QString workingDir;
    RunCopy copy;
};

// What an engine's own tool dialogs (like the Throw creator) work on.
struct ToolContext
{
    QWidget* parent = nullptr;
    Project* project = nullptr;
    QList<Project*> projects;
    std::function<void(const QString&)> insertText;
    std::function<void(const QString& editorId, const QString& text)> insertInEditor;
    int spriteIndex = -1;
    std::function<QIcon(const QString&)> icon;
    std::function<QString(const QString& caption, const QString& path, const QString& filter)> saveFileName;
};

// A game engine supported by the editor. Each one is a plugin under engines/<name>/ with its own
// data folder. The Engine plugins document in docs explains how plugins work.
class OFS_CORE_EXPORT Engine : public QObject
{
    Q_OBJECT

public:
    explicit Engine(QObject* parent = nullptr);
    ~Engine() override;

    // Short id, also the name of the data folder (data/engines/<name>).
    virtual QString name() const = 0;
    virtual QString displayName() const = 0;
    virtual QList<EngineVersion> versions() const = 0;
    virtual QList<ProjectTypeInfo> projectTypes() const = 0;

    virtual QStringList projectExtensions() const = 0;

    virtual void initialize(AppContext& context);

    virtual QList<EditorInfo> editors() const { return {}; }
    EditorInfo editor(const QString& id) const;

    virtual QList<MenuSpec> menus() const { return {}; }
    virtual QList<MenuItemSpec> toolsMenuItems() const { return {}; }

    virtual QString projectFileFilter() const;

    virtual bool canOpen(const QString& filePath) const;

    // The caller owns the project.
    virtual Project* openProject(const QString& filePath, QString* error) = 0;

    virtual QString codeTemplateText(const QString& text, const QString& fileType) const
    {
        Q_UNUSED(fileType)
        return text;
    }

    // A blank in-memory project that will save into folder (Project > New, FF.emptyProject). A variant picks
    // other blank files of the same type, like "ikemen" for an Ikemen GO character.
    virtual Project* newProject(const QString& typeId, const QString& folder, QString* error,
                                const QString& variant = QString());
    virtual Project* openSingleFile(const QString& filePath, QString* error);
    virtual QString singleFileFilter() const;
    virtual QImage portrait(Project& project) const;

    // Name of the global script table ("MUGEN") that holds scriptEnums():
    // enum name -> (value name -> value), e.g. ProjectType -> Character -> "char".
    virtual QString scriptName() const;
    virtual QMap<QString, QVariantMap> scriptEnums() const;
    virtual QString scriptProjectTypeId(int value) const;
    virtual int scriptProjectType(const QString& typeId) const;
    // Engine:singleFileFilters(): file patterns for each FF.FileType.
    virtual QMap<int, QString> scriptFileFilters() const { return {}; }

    virtual EngineWorkspace* createWorkspace(const QString& editorId, Project& project, AppContext& context,
                                             QWidget* parent)
    {
        Q_UNUSED(editorId)
        Q_UNUSED(project)
        Q_UNUSED(context)
        Q_UNUSED(parent)
        return nullptr;
    }
    virtual EngineDebugSession* createDebugSession(Project& project, QObject* parent)
    {
        Q_UNUSED(project)
        Q_UNUSED(parent)
        return nullptr;
    }

    virtual const SyntaxDatabase* syntax() const { return nullptr; }
    virtual QString syntaxFileType(const Project& project, const QString& editorId) const;
    // File type of one file from its text, because one editor can hold several kinds (a motif's
    // definitions editor also shows its select and fight files). Defaults to syntaxFileType().
    virtual QString syntaxFileTypeForText(const Project& project, const QString& editorId, const QString& text) const;

    virtual IssueList validate(const Project& project, const QString& editorId, const QString& text) const;

    virtual QList<OutlineNode> outline(const Project& project, const QString& editorId, const QString& text) const;
    virtual VariableUsage variableUsage(const Project& project, const QString& editorId, const QString& text) const;

    virtual RunCopy prepareRun(const Project& project, const QString& engineDir) const;
    // By default %0 becomes the copy's name and no character is checked.
    virtual RunPlan planRun(const Project& project, const RunCopy& copy, const QString& executable,
                            const QString& parameters) const;
    // Log the engine writes while running, shown in Engine Output. A folder means the newest file
    // the run wrote there. When empty, Engine Output shows what the engine printed.
    virtual QString runLogFile(const QString& engineDir) const;
    // The file of a character or stage, named as a command line names it, in an engine folder. Empty when it isn't
    // there.
    virtual QString runItemFile(const QString& engineDir, RunItem item, const QString& name) const;
    // What adding the character or stage of `source`, its .def file, to an engine folder copies.
    virtual RunInstall planRunInstall(RunItem item, const QString& source, const QString& engineDir) const;

    // Called after the Sprites editor resized sprites, so boxes drawn on them scale too.
    virtual void scaleContactBoxes(Project& project, const QList<QPair<int, int>>& sprites, double widthScale,
                                   double heightScale);
    virtual bool hasContactBoxes() const { return false; }

    virtual QStringList toolActions() const { return {}; }
    virtual void runTool(const QString& actionId, const ToolContext& context);

    virtual const CompletionModels* completion() const { return nullptr; }

    virtual QString documentationPage(const Project& project, const QString& kind, const QString& name) const;
    // Also asked for a link inside a page (kind "link"). By default the program's own reference page.
    virtual DocPage documentation(const Project& project, const DocTopic& topic) const;
    virtual QList<DocTopic> documentationIndex(const Project& project) const;

    virtual CodeReference codeReference(const QTextDocument& document, int position, const QString& fileType) const;
    virtual CodeDefinition codeDefinition(const Project& project, const CodeReference& reference) const;
    // With `withDefinitions`, the definitions too ([Statedef 200] itself), for renaming.
    virtual QList<SearchHit> codeReferences(const Project& project, const CodeReference& reference,
                                            bool withDefinitions = false) const;
    virtual QList<CodeColor> codeColors(const QTextBlock& block, const QString& fileType) const;
    // Called on the main thread.
    virtual CodeTargets codeTargets(const Project& project) const;
    // Called in a worker thread.
    virtual IssueList checkReferences(const QString& text, const QString& fileType, const CodeTargets& targets) const;
    // May run on another thread: files open in editors are read from that thread's ProjectSnapshot.
    virtual OptimizeReport optimizeReport(const Project& project, const OptimizeOptions& options = {}) const;
    virtual KeptPalettes keptPalettes(const Project& project) const;

    void setLanguage(const QString& language) { m_language = language; }
    QString language() const { return m_language; }

    virtual QStringList codeTemplateDirs(const QString& editorId) const;

    SnippetLibrary& snippets();
    void reloadSnippets();
    QString userSnippetDir() const;

    QString dataDir() const;
    QString userDataDir() const;

protected:
    virtual QStringList documentationVariants(const Project& project) const;

private:
    std::unique_ptr<SnippetLibrary> m_snippets;
    QString m_language = SourceLanguage;
};

class EnginePlugin
{
public:
    virtual ~EnginePlugin() = default;
    virtual Engine* createEngine(QObject* parent) = 0;
};

} // namespace OFS

#define OFS_ENGINE_PLUGIN_IID "org.openfactorystudio.EnginePlugin/1"
Q_DECLARE_INTERFACE(OFS::EnginePlugin, OFS_ENGINE_PLUGIN_IID)
