#pragma once

#include "core/anims/AirDocument.h"

#include <algorithm>
#include <climits>
#include <functional>

class QTextDocument;

namespace OFS::AirEdits {

// Edits of an AIR text for the Animations editor. Like Fighter Factory, each one rewrites only the
// lines it touches. Animations and frames are positions in AirDocument::parse(lines).

// Writes the lines as one undo step, replacing only the lines that differ.
OFS_CORE_EXPORT bool apply(QTextDocument* document, const QStringList& lines);
OFS_CORE_EXPORT QStringList lines(const QTextDocument* document);
// Drops comments and empty end fields, which the engines read the same way: "1,0, 0,0, 5, ," is "1,0, 0,0, 5".
OFS_CORE_EXPORT QStringList comparable(const QStringList& lines);

// The name is the "; name" line right above the header. An empty name removes it.
OFS_CORE_EXPORT void setName(QStringList& lines, int animation, const QString& name);
OFS_CORE_EXPORT void setNumber(QStringList& lines, int animation, int number);

OFS_CORE_EXPORT void setFrame(QStringList& lines, int animation, int frame, const AirFrame& value);
// One LoopStart per animation, so setting it moves it.
OFS_CORE_EXPORT void setLoopStart(QStringList& lines, int animation, int frame, bool on);
OFS_CORE_EXPORT void setInterpolation(QStringList& lines, int animation, int frame, int flag, bool on);
enum class Field
{
    Offset,
    Time,
    Flip,
    Transparency,
    Scale, // the angle is left as it is
};
OFS_CORE_EXPORT void applyToNext(QStringList& lines, int animation, int frame, Field field);

OFS_CORE_EXPORT int addAnimation(QStringList& lines, int after, int number, const QString& name,
                                 const QList<AirFrame>& frames);
OFS_CORE_EXPORT void deleteAnimation(QStringList& lines, int animation);
OFS_CORE_EXPORT int duplicateAnimation(QStringList& lines, int animation, int number);
OFS_CORE_EXPORT QStringList animationText(const QStringList& lines, int animation);

enum class ImportConflict
{
    Ask,
    Replace,
    Skip,
    AsIs,
};
struct AnimationImport
{
    int source = 0;
    int number = 0;
};
struct AnimationImportResult
{
    QList<int> added;
    int replaced = 0;
};
OFS_CORE_EXPORT AnimationImportResult importAnimations(QStringList& lines, int after, const QStringList& source,
                                                       const QList<AnimationImport>& items, ImportConflict conflict,
                                                       const std::function<bool(int number)>& askReplace = {});
OFS_CORE_EXPORT void replaceAnimation(QStringList& lines, int animation, const QStringList& text);

OFS_CORE_EXPORT int insertFrames(QStringList& lines, int animation, int after, const QList<AirFrame>& frames);
OFS_CORE_EXPORT AirFrame blankFrame(int time = 10);
OFS_CORE_EXPORT void deleteFrame(QStringList& lines, int animation, int frame);

struct OFS_CORE_EXPORT BoxRef
{
    int block = -1;
    int box = -1;
    bool isValid() const { return block >= 0 && box >= 0; }
    friend bool operator==(const BoxRef& a, const BoxRef& b) { return a.block == b.block && a.box == b.box; }
};
OFS_CORE_EXPORT BoxRef addBox(QStringList& lines, int animation, int frame, int type, const AirBox& box);
OFS_CORE_EXPORT void setBox(QStringList& lines, int animation, int frame, BoxRef ref, const AirBox& box);
// The rest of a block is renumbered from 0. An emptied block goes with its header.
OFS_CORE_EXPORT void deleteBoxes(QStringList& lines, int animation, int frame, const QList<BoxRef>& refs);
OFS_CORE_EXPORT void deleteFrameBoxes(QStringList& lines, int animation, int frame);
OFS_CORE_EXPORT void deleteAnimationBoxes(QStringList& lines, int animation);
OFS_CORE_EXPORT BoxRef switchBoxType(QStringList& lines, int animation, int frame, BoxRef ref);
OFS_CORE_EXPORT void switchBoxDefault(QStringList& lines, int animation, int frame, BoxRef ref);
OFS_CORE_EXPORT void copyPreviousBoxes(QStringList& lines, int animation, int frame);
OFS_CORE_EXPORT int replicateBoxes(QStringList& lines, int animation, int frame);
OFS_CORE_EXPORT void pasteBoxes(QStringList& lines, int animation, int frame, int type, const QList<AirBox>& boxes);

enum class AlignOperation
{
    OffsetAxis,
    OffsetBoxes,
    ResizeTopLeft,     // left -= x, top -= y
    ResizeBottomRight, // right += x, bottom += y
    ScaleBoxes,        // x and y in percent, of the inclusive box (at least 1 unit wide and high)
};
OFS_CORE_EXPORT void align(QStringList& lines, const QList<int>& animations, AlignOperation operation, int x, int y);

// Lines count from 0 in the text the change was found in.
struct OptimizeChange
{
    enum class Kind
    {
        CommentedAnimation,
        DefaultBoxes,
    };
    Kind kind = Kind::CommentedAnimation;
    int animation = 0;  // its number
    int boxType = 0;    // DefaultBoxes: 1 or 2
    int firstFrame = 0; // DefaultBoxes: from 0
    int lastFrame = 0;
    QList<int> removed;
    QList<std::pair<int, QString>> replaced;

    int firstLine() const
    {
        int line = removed.isEmpty() ? INT_MAX : *std::min_element(removed.cbegin(), removed.cend());
        for (const auto& [number, text] : replaced)
            line = std::min(line, number);
        return line == INT_MAX ? 0 : line;
    }
    int lastLine() const
    {
        int line = removed.isEmpty() ? 0 : *std::max_element(removed.cbegin(), removed.cend());
        for (const auto& [number, text] : replaced)
            line = std::max(line, number);
        return line;
    }
};

// A default block replaces identical regular boxes only where no later frame changes what it shows.
OFS_CORE_EXPORT QList<OptimizeChange> optimizeChanges(const QStringList& lines);
// Makes changes found in these same lines. Returns how many lines went.
OFS_CORE_EXPORT int applyOptimize(QStringList& lines, const QList<OptimizeChange>& changes);
OFS_CORE_EXPORT int optimize(QStringList& lines);

OFS_CORE_EXPORT QString boxText(int type, int index, const AirBox& box);
OFS_CORE_EXPORT QString blockHeaderText(int type, bool isDefault, int count);

} // namespace OFS::AirEdits
