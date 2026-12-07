#pragma once

#include "core/anims/AirDocument.h"
#include "engines/mugen/runtime/Commands.h"
#include "engines/mugen/runtime/Expr.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace OFS::Mugen::Runtime {

struct IniSection;

// A parameter's text, and its comma-separated values compiled as expressions (empty when the text is
// not an expression list, like "attr = S, NA").
struct Param
{
    QString text;
    std::vector<Expr> values;
    int line = 0;
    QChar prefix; // 'F' (the engine's common files) or 'S' (the character's own) before the first value
    QString tail;

    bool isExpression() const { return !values.empty(); }
};

struct Controller
{
    QString label;
    QString type;
    QString file;
    int line = 0;
    std::vector<Expr> triggerAll;
    // trigger1, trigger2...: each a group of lines that must all hold. The controller runs when every
    // triggerall line and one group hold. Numbering stops at the first missing number.
    std::vector<std::vector<Expr>> triggers;
    std::vector<int> triggerAllLines;
    std::vector<std::vector<int>> triggerLines;
    QHash<QString, Param> params;
    // persistent = 0: once each time the state is entered. 1: whenever triggered. n: every n times.
    int persistent = 1;
    bool ignoreHitPause = false;

    const Param* param(const QString& name) const;
};

// Goes by the first line that tells ZSS and CNS apart. An empty text is CNS.
bool isZssText(const QString& text);

struct ZssStatement;
using ZssBlock = std::vector<ZssStatement>;

struct ZssStatement
{
    enum class Kind : std::uint8_t
    {
        Block, // { }, if with its else, a switch's case, for, while
        Controller,
        Let,
        Expression,
        Call, // call Name(1); or let a = call Name(1);
        Break,
        Continue,
    };
    enum class Loop : std::uint8_t
    {
        None,
        For,
        While,
    };

    Kind kind = Kind::Block;
    // A block with a condition gets one with only its file and line, for the debugger.
    std::shared_ptr<const Controller> controller;

    int persistent = 1;
    int persistentIndex = -1;
    // A block entered during a hit pause, and one whose own statements run then too.
    bool runsInHitPause = false;
    bool statementsInHitPause = false;
    bool conditional = false;
    Expr condition;
    std::shared_ptr<const ZssStatement> otherwise; // else, or the next case of a switch
    ZssBlock body;
    Loop loop = Loop::None;
    int forVariable = -1;
    Expr forValues[3]; // first value, last value, step

    std::vector<int> variables; // what let sets or where a call's returns go, -1 for _
    std::vector<Expr> values;
    Expr expression;
    QString function;
};

struct ZssFunction
{
    QString file;
    int line = 0;
    int arguments = 0;
    int returns = 0;
    int variables = 0; // arguments, then returns, then the others
    ZssBlock body;
};

struct StateDef
{
    int number = 0;
    QString file;
    int line = 0;
    QHash<QString, Param> params;
    std::vector<Controller> controllers;
    // A ZSS state's local variables start at 0 each frame.
    std::shared_ptr<const ZssBlock> zss;
    int zssVariables = 0;
    int zssPersistents = 0;

    const Param* param(const QString& name) const;
    std::size_t counterCount() const { return zss ? std::size_t(zssPersistents) : controllers.size(); }
};

struct LoadIssue
{
    QString file;
    int line = 0;
    QString message;
};

class CharacterData
{
public:
    CharacterData();

    // States come from st, st0 to st9, the command file, then the common states. The first definition
    // of a state wins.
    bool load(const QString& defPath, const QString& engineDir = QString(), QString* error = nullptr);
    using TextSource = std::function<std::optional<QString>(const QString& path)>;
    void setTextSource(TextSource source) { m_source = std::move(source); }
    QString name() const { return m_name; }
    void setName(const QString& name) { m_name = name; }
    QString displayName() const { return m_displayName; }
    QString author() const { return m_author; }
    void setAuthor(const QString& author) { m_author = author; }
    QString mugenVersion() const { return m_mugenVersion; }
    void setMugenVersion(const QString& version) { m_mugenVersion = version; }
    bool isMugen10() const;
    bool isMugen11() const;
    int localCoordWidth() const { return m_localCoordWidth; }
    void setLocalCoordWidth(int width) { m_localCoordWidth = width > 0 ? width : 320; }
    float localScale() const { return 320.0f / float(m_localCoordWidth); }
    QString spriteFile() const { return m_spriteFile; }
    QString soundFile() const { return m_soundFile; }
    const QStringList& paletteFiles() const { return m_paletteFiles; }

    // Constants are named as Const() reads them: "data.life", "size.head.pos.x", "velocity.jump.neu.y"
    // (also "velocity.jump.y").
    // Ikemen GO's [Constants] keep their names. replace false keeps those already there.
    void addConstants(const QString& text, const QString& file = QString(), bool replace = true);
    // The character's own files replace a state already loaded. The common states, loaded later, do not.
    void addStates(const QString& text, const QString& file = QString(), bool replace = true);
    void addZssStates(const QString& text, const QString& file = QString(), bool replace = true);
    // The first file that defines a function wins.
    const ZssFunction* function(const QString& name) const;

    float constant(const QString& name, float fallback = 0) const;
    float lifeMax() const { return constant(QStringLiteral("data.life")); }
    float powerMax() const { return constant(QStringLiteral("data.power")); }
    float defence() const { return constant(QStringLiteral("data.defence")); }
    float yAccel() const { return constant(QStringLiteral("movement.yaccel")); }
    bool hasConstant(const QString& name) const;
    void setConstant(const QString& name, float value);

    void setCommands(const QString& text, const QString& file = QString());
    const CommandList& commands() const { return m_commands; }

    void setAnimations(const QString& text);
    const AirAnimation* animation(int number) const;

    const QMap<int, StateDef>& states() const { return m_states; }
    const StateDef* state(int number) const;
    const QList<LoadIssue>& issues() const { return m_issues; }

private:
    friend class ZssReader;
    void addSection(const IniSection& section, const QString& prefix, bool replace = true);
    Param compileParam(const QString& text, int line, const QString& file, bool report,
                       const LocalNames* locals = nullptr);

    QString m_name;
    QString m_displayName;
    QString m_author;
    QString m_mugenVersion;
    int m_localCoordWidth = 320;
    QString m_spriteFile;
    QString m_soundFile;
    QStringList m_paletteFiles;
    QHash<QString, float> m_constants;
    AirDocument m_animations;
    CommandList m_commands;
    QMap<int, StateDef> m_states;
    QHash<QString, ZssFunction> m_functions;
    QList<LoadIssue> m_issues;
    TextSource m_source;
};

} // namespace OFS::Mugen::Runtime
