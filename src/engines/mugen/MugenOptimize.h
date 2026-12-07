#pragma once

#include "core/engine/Engine.h"
#include "core/sprites/SpriteDocument.h"
#include "engines/mugen/MugenReferences.h"

#include <QChar>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace OFS {
class Project;
}

namespace OFS::Mugen::Optimize {

QString textOf(const Project& project, const QString& path);

// Like the engines, a file is ZSS by its extension.
QChar commentOf(const QString& path);

inline qint64 pair(int group, int number)
{
    return (qint64(group) << 32) | quint32(number);
}

inline OptimizeItem itemOf(OptimizeItem::Kind kind, int number, int index, int position, const QString& path)
{
    OptimizeItem item;
    item.kind = kind;
    item.number = number;
    item.index = index;
    item.position = position;
    item.filePath = path;
    return item;
}

// The item is then ticked only on its own.
inline void caution(OptimizeItem& item, const QString& why)
{
    if (why.isEmpty())
        return;
    item.caution = why;
    item.note += QLatin1Char(' ') + why;
}

// "A", "A and B", "A, B and C".
QString joined(const QStringList& parts);

// Empty when the character isn't in a chars folder.
struct GameUse
{
    QSet<qint64> sprites;
    QSet<int> animations;
    QSet<int> states;
    QSet<QString> commands;    // in lower case
    QSet<int> animationChecks; // anim = 5000 in their custom states
    int characters = 0;
    QByteArray stamp;
};
// Each character is read again only when one of its files changed, or every one when `fresh` is set.
GameUse gameUse(const Project& project, OptimizeProgress* progress = nullptr, bool fresh = false);

class Progress
{
public:
    static constexpr int Steps = 6;

    explicit Progress(OptimizeProgress* progress)
        : m_progress(progress)
    {}
    void step(int number, const QString& what)
    {
        if (m_progress)
            m_progress->setStep(number, Steps, what);
    }
    bool canceled() const { return m_progress && m_progress->canceled; }

private:
    OptimizeProgress* m_progress;
};

struct CodeText
{
    QString path;
    QString text;
    QList<TextReference> references;
    QList<CodeReference> possible; // worked-out values
    QList<UnknownValue> unknowns;
    QList<RelativeValue> relatives;
};

// Numbers the code works out from what can't be followed, like anim + 1. Unused items of that kind are only listed.
struct Unknown
{
    QString where;
    int count = 0;

    bool any() const { return count > 0; }
    void add(const QString& file, int line, const QString& text);
    QString note() const;
};

// A sound or sprite whose index is worked out keeps its whole group.
struct Used
{
    QSet<int> states;
    QSet<int> animations;
    QSet<qint64> sprites;
    QSet<qint64> sounds;
    QSet<int> spriteGroups;
    QSet<int> soundGroups;
    QSet<QString> commands;
    QSet<qint64> palettes;
    QSet<int> paletteGroups;
    bool palettesUnknown = false;
    VariableValues variables;   // read first, from every file
    QSet<int> stateOffsets;     // StateNo + 1 outside a known state: one more than any state it goes to
    QSet<int> animationOffsets; // anim + 10: 10 more than any animation it plays
    Unknown unknownStates;
    Unknown unknownAnimations;
    Unknown unknownSounds; // a group
    Unknown unknownSprites;

    void add(const CodeReference& ref);
    void read(const QString& text);
    void read(const CodeText& code);
    void readPalettes(const QString& text);
};

struct Names
{
    QHash<int, QList<OptimizeReference>> animations; // a plain number in the character's files
    QHash<qint64, QList<OptimizeReference>> sounds;
    QHash<int, QString> animationsElsewhere; // named in a file that isn't the character's, like the common states
    QHash<qint64, QString> soundsElsewhere;
    QHash<int, QString> animationsWorkedOut; // a worked-out value may name it, in this file
    QHash<int, QString> soundGroupsWorkedOut;
    QList<std::pair<int, int>> animationRanges; // anim >= 1400, anim = [100, 110]: the numbers they hold
    QSet<int> animationChecks;                  // anim = 210, anim != 210 or PrevAnim = 210 in any file
    QSet<int> animationsOfOthers;
    QSet<int> animationsOfOtherPlayers; // played with animplayerno, which may name another player's animation
    QSet<int> copiedAnimations;
    QSet<int> keptAnimations; // by the user
    QSet<qint64> keptSounds;
    Unknown unknownChecks; // anim = var(1): it may check any animation

    bool animationChecked(int number) const;
    QString animationMustStay(int number, bool character) const;
    QString soundMustStay(int group, int index, bool character) const;
};
Names namesIn(const Project& project, const QList<CodeText>& code, const GameUse& game);

// `end` is past the last line.
struct Block
{
    int number = 0; // of a state
    QString name;   // of a command
    int start = 0;
    int header = 0;
    int end = 0;
    // False when other sections sit between a state's controllers, so its lines aren't in one piece.
    bool whole = true;
};

QList<Block> stateBlocks(const QStringList& lines, bool zss);
// `name` is the header without its brackets.
QList<Block> controllerBlocks(const QStringList& lines);
QList<Block> commandBlocks(const QStringList& lines);

// `files` are the character's own state files in the order the engine reads them.
void listStates(const Project& project, const QStringList& files, const QSet<int>& used, const Unknown& unknown,
                bool character, QList<OptimizeItem>& out);
void listControllers(const Project& project, const QStringList& files, QList<OptimizeItem>& out);
void listCommands(const Project& project, const QStringList& files, const QSet<QString>& used,
                  QList<OptimizeItem>& out);
void listCommentedCode(const Project& project, const QStringList& files, QList<OptimizeItem>& out);
void listFiles(const Project& project, QList<OptimizeItem>& out);

using SpriteFiles = QList<std::pair<QString, SpriteDocument>>;

// From the editor when the file is open, or else from disk.
SpriteDocument spritesOf(const Project& project, const QString& path);
qint64 spriteSize(const SpriteEntry& sprite);
void listSprites(const SpriteFiles& files, const Used& used, bool character, QList<OptimizeItem>& out);
int firstStaying(const QList<OptimizeCopy>& copies);
// `kept` are those the code names.
void listPalettes(const SpriteFiles& files, const KeptPalettes& kept, QList<OptimizeItem>& out);
void listSounds(const Project& project, const Used& used, const Names& names, bool character, QList<OptimizeItem>& out);

} // namespace OFS::Mugen::Optimize
