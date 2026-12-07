#include "engines/mugen/debugger/DebugAddressMap.h"

#include "core/debug/ProcessMemory.h"

#include <QCoreApplication>
#include <QFile>
#include <QXmlStreamReader>

namespace OFS::Mugen {

namespace {

struct DebugAddressMapTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::DebugAddressMapTexts)
};

std::optional<DebugAddress::Type> typeOf(QStringView text)
{
    if (text.isEmpty() || text == u"int")
        return DebugAddress::Type::Int;
    if (text == u"float")
        return DebugAddress::Type::Float;
    if (text == u"double")
        return DebugAddress::Type::Double;
    if (text == u"byte")
        return DebugAddress::Type::Byte;
    if (text == u"string")
        return DebugAddress::Type::String;
    if (text == u"pointer")
        return DebugAddress::Type::Pointer;
    return std::nullopt;
}

// An empty text gives no number. Anything else must be a decimal number.
bool numberOf(const QXmlStreamAttributes& a, QStringView key, std::optional<std::uint32_t>* out, QString* problem)
{
    const QString text = a.value(key).toString().trimmed();
    if (text.isEmpty())
        return true;
    bool ok = false;
    const uint number = text.toUInt(&ok);
    if (!ok) {
        *problem = DebugAddressMapTexts::tr("\"%1\" is not a decimal number.").arg(text);
        return false;
    }
    *out = number;
    return true;
}

std::optional<DebugAddress> addressOf(const QXmlStreamAttributes& a, QString* problem)
{
    DebugAddress address;
    address.name = a.value(u"name").toString();
    if (!numberOf(a, u"value", &address.value, problem) || !numberOf(a, u"via", &address.via, problem))
        return std::nullopt;
    address.absolute = a.value(u"absolute") == u"true";
    const std::optional<DebugAddress::Type> type = typeOf(a.value(u"type"));
    if (!type) {
        *problem = DebugAddressMapTexts::tr("Unknown type \"%1\".").arg(a.value(u"type").toString());
        return std::nullopt;
    }
    address.type = *type;
    if (a.hasAttribute(u"count"))
        address.count = std::max(1, a.value(u"count").toInt());
    for (const QString& pair : a.value(u"enum").toString().split(u',', Qt::SkipEmptyParts)) {
        const qsizetype colon = pair.indexOf(u':');
        if (colon > 0)
            address.letters.insert(pair.left(colon).trimmed().toInt(), pair.mid(colon + 1).trimmed());
    }
    address.minus = a.value(u"minus").toString().trimmed();
    address.divide = a.value(u"divide").toString().trimmed();
    if (a.hasAttribute(u"add")) {
        bool ok = false;
        address.add = a.value(u"add").toDouble(&ok);
        if (!ok) {
            *problem = DebugAddressMapTexts::tr("\"%1\" is not a number.").arg(a.value(u"add").toString());
            return std::nullopt;
        }
    }
    return address;
}

// A minus names a game field, a divide a player field, and only fields with fractions take either.
QString conversionProblem(const DebugAddressMap& map, const DebugAddress& a)
{
    const bool converts = !a.minus.isEmpty() || !a.divide.isEmpty() || a.add != 0;
    if (!converts)
        return {};
    if (a.type != DebugAddress::Type::Float && a.type != DebugAddress::Type::Double)
        return DebugAddressMapTexts::tr("%1: only float and double fields take minus, add or divide.").arg(a.name);
    if (!a.minus.isEmpty() && !DebugAddressMap::gameFields().contains(a.minus))
        return DebugAddressMapTexts::tr("%1: minus names \"%2\", which isn't a game field the debugger reads.")
            .arg(a.name, a.minus);
    const DebugAddress* divide = a.divide.isEmpty() ? nullptr : map.find(a.divide);
    if (!a.divide.isEmpty() &&
        (!divide || divide->absolute || divide == &a || !divide->name.startsWith(QLatin1String("player_"))))
        return DebugAddressMapTexts::tr("%1: divide names \"%2\", which isn't another player field of this map.")
            .arg(a.name, a.divide);
    return {};
}

} // namespace

const QStringList& DebugAddressMap::gameFields()
{
    static const QStringList names{QStringLiteral("game_time"),    QStringLiteral("pause"),
                                   QStringLiteral("frame_paused"), QStringLiteral("screen_x"),
                                   QStringLiteral("screen_y"),     QStringLiteral("debug_mode"),
                                   QStringLiteral("debug_target")};
    return names;
}

int DebugAddress::elementSize() const
{
    switch (type) {
    case Type::Byte:
        return 1;
    case Type::Double:
        return 8;
    case Type::String:
        return std::max(1, count);
    case Type::Int:
    case Type::Float:
    case Type::Pointer:
        break;
    }
    return 4;
}

int DebugAddress::size() const
{
    return type == Type::String ? elementSize() : elementSize() * std::max(1, count);
}

QList<DebugAddressMap> DebugAddressMap::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = DebugAddressMapTexts::tr("Cannot read %1.").arg(path);
        return {};
    }
    return parse(file.readAll(), error);
}

QList<DebugAddressMap> DebugAddressMap::parse(const QByteArray& xml, QString* error)
{
    QList<DebugAddressMap> maps;
    QXmlStreamReader reader(xml);
    auto fail = [&](const QString& message) {
        if (error)
            *error = DebugAddressMapTexts::tr("Line %1: %2").arg(reader.lineNumber()).arg(message);
        return QList<DebugAddressMap>();
    };
    if (!reader.readNextStartElement())
        return fail(reader.errorString());
    while (reader.readNextStartElement()) {
        if (reader.name() != u"mugen") {
            reader.skipCurrentElement();
            continue;
        }
        DebugAddressMap map;
        const QXmlStreamAttributes head = reader.attributes();
        map.m_version = head.value(u"version").toString().toLower();
        for (const QString& library : head.value(u"imports").toString().split(u',', Qt::SkipEmptyParts))
            map.m_imports << library.trimmed().toLower();
        QString problem;
        if (!numberOf(head, u"stamp", &map.m_stamp, &problem))
            return fail(problem);
        while (reader.readNextStartElement()) {
            if (reader.name() != u"address") {
                reader.skipCurrentElement();
                continue;
            }
            const std::optional<DebugAddress> address = addressOf(reader.attributes(), &problem);
            if (!address)
                return fail(problem);
            if (!address->name.isEmpty()) {
                map.m_index.insert(address->name, int(map.m_addresses.size()));
                map.m_addresses << *address;
            }
            reader.skipCurrentElement();
        }
        for (const DebugAddress& a : std::as_const(map.m_addresses)) {
            if (const QString wrong = conversionProblem(map, a); !wrong.isEmpty())
                return fail(wrong);
        }
        maps << map;
    }
    if (reader.hasError())
        return fail(reader.errorString());
    return maps;
}

std::optional<DebugAddressMap> DebugAddressMap::forExecutable(const QList<DebugAddressMap>& maps,
                                                              const QString& executable)
{
    const QStringList libraries = Debug::importedLibraries(executable);
    if (libraries.isEmpty())
        return std::nullopt;
    std::optional<std::optional<std::uint32_t>> stamp;
    for (const DebugAddressMap& map : maps) {
        if (map.m_imports.isEmpty())
            continue;
        const bool all = std::all_of(map.m_imports.cbegin(), map.m_imports.cend(),
                                     [&libraries](const QString& library) { return libraries.contains(library); });
        if (!all)
            continue;
        if (map.m_stamp) {
            if (!stamp)
                stamp = Debug::linkTime(executable);
            if (*stamp != map.m_stamp)
                continue;
        }
        return map;
    }
    return std::nullopt;
}

const DebugAddress* DebugAddressMap::find(const QString& name) const
{
    const auto it = m_index.constFind(name);
    return it == m_index.cend() ? nullptr : &m_addresses[*it];
}

const DebugAddress* DebugAddressMap::known(const QString& name) const
{
    const DebugAddress* address = find(name);
    return address && address->isKnown() ? address : nullptr;
}

int DebugAddressMap::playerSize() const
{
    // A player's structure is a few kilobytes, so a map naming more than this is wrong.
    constexpr qint64 most = 1 << 20;
    qint64 end = 0;
    for (const DebugAddress& a : m_addresses) {
        if (!a.isKnown() || a.absolute || !a.name.startsWith(QLatin1String("player_")))
            continue;
        end = std::max(end, a.via ? qint64(*a.via) + 4 : qint64(*a.value) + a.size());
    }
    return int(std::min(end, most));
}

} // namespace OFS::Mugen
