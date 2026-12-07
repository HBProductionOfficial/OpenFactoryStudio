#pragma once

#include "core/CoreExport.h"

#include <QColor>
#include <QList>
#include <QSet>
#include <QString>

namespace OFS {

struct OFS_CORE_EXPORT CodeReference
{
    enum class Kind
    {
        None,
        State,
        Animation,
        Command,
        Sound,
        Sprite,
        Function, // a ZSS function, in "call Name()"
        Model,    // the 3D model file of an Ikemen GO stage, in "model = stage.glb"
    };
    Kind kind = Kind::None;
    int number = 0;           // the state or animation, or the group of a sound or sprite
    int index = 0;            // the number of a sound or sprite in its group
    QString name;             // the name of a command or function, or the model's file
    bool common = false;      // in the fight data shared by all characters ("F5,0"), not in the project
    bool definition = false;  // the definition itself, such as "200" in [Statedef 200]
    bool fromTrigger = false; // in an expression (StateNo = 200), which may name anything on purpose
    QString controller;       // the type of the controller whose parameter it is ("ChangeAnim")
    QString key;              // that parameter, in lower case ("value")
    int start = -1;           // where the value is in the document
    int end = -1;

    bool isValid() const { return kind != Kind::None; }
    bool sameTarget(const CodeReference& other) const;
    // "state 200", "animation 200", "command "x"", "sound 5,0" or "sprite 0,1", for menus and captions.
    QString caption() const;
};

struct OFS_CORE_EXPORT CodeDefinition
{
    QString filePath;
    int line = -1; // 0-based
    QString name;  // the comment line above it, such as "Stand Light Punch"
    QString detail;

    bool isValid() const { return !filePath.isEmpty() && line >= 0; }
};

// Gathered on the main thread and checked in a worker thread. A kind whose file isn't loaded isn't checked.
struct OFS_CORE_EXPORT CodeTargets
{
    static qint64 pair(int group, int number) { return (qint64(group) << 32) | quint32(number); }

    bool statesKnown = false;
    bool commonStatesKnown = false;
    QSet<int> states;
    QSet<int> customStates; // states the opponent is put in (p2stateno, TargetState): its own animations play there
    bool animationsKnown = false;
    QSet<int> animations;
    bool soundsKnown = false;
    QSet<qint64> sounds;
    bool spritesKnown = false;
    QSet<qint64> sprites;
    bool commandsKnown = false;
    QSet<QString> commands;
};

struct OFS_CORE_EXPORT CodeColor
{
    enum class Kind
    {
        Rgb, // 0 to 255 each
        Add, // added to the colors (PalFX add), shown as the color added
        Mul, // multiplied, 256 is 1 (PalFX mul), shown as the tint it gives
    };
    Kind kind = Kind::Rgb;
    int start = -1; // the three numbers in the line's text, from the first digit to the end of the third number
    int end = -1;
    int values[3] = {0, 0, 0};

    QColor color() const;
    // The numbers that give `color`, as "r, g, b".
    static QString text(const QColor& color, Kind kind);
};

} // namespace OFS
