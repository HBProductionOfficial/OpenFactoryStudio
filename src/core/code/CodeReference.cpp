#include "core/code/CodeReference.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace OFS {

namespace {

struct CodeReferenceTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::CodeReferenceTexts)
};

} // namespace

bool CodeReference::sameTarget(const CodeReference& other) const
{
    if (kind != other.kind || common != other.common)
        return false;
    switch (kind) {
    case Kind::None:
        return false;
    case Kind::Command:
    case Kind::Function:
    case Kind::Model:
        return name.compare(other.name, Qt::CaseInsensitive) == 0;
    case Kind::Sound:
    case Kind::Sprite:
        return number == other.number && index == other.index;
    default:
        return number == other.number;
    }
}

QString CodeReference::caption() const
{
    switch (kind) {
    case Kind::State:
        return CodeReferenceTexts::tr("state %1").arg(number);
    case Kind::Animation:
        return CodeReferenceTexts::tr("animation %1").arg(number);
    case Kind::Command:
        return CodeReferenceTexts::tr("command \"%1\"").arg(name);
    case Kind::Sound:
        return CodeReferenceTexts::tr("sound %1,%2").arg(number).arg(index);
    case Kind::Sprite:
        return CodeReferenceTexts::tr("sprite %1,%2").arg(number).arg(index);
    case Kind::Function:
        return CodeReferenceTexts::tr("function %1").arg(name);
    case Kind::Model:
        return CodeReferenceTexts::tr("3D model %1").arg(name);
    case Kind::None:
        break;
    }
    return {};
}

QColor CodeColor::color() const
{
    int rgb[3];
    for (int i = 0; i < 3; ++i) {
        const int v = kind == Kind::Mul ? int(std::lround(values[i] * 255.0 / 256.0)) : values[i];
        rgb[i] = std::clamp(v, 0, 255);
    }
    return QColor(rgb[0], rgb[1], rgb[2]);
}

QString CodeColor::text(const QColor& color, Kind kind)
{
    auto value = [kind](int c) {
        return kind == Kind::Mul ? int(std::lround(c * 256.0 / 255.0)) : c;
    };
    return QStringLiteral("%1, %2, %3").arg(value(color.red())).arg(value(color.green())).arg(value(color.blue()));
}

} // namespace OFS
