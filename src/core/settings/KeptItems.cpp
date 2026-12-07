#include "core/settings/KeptItems.h"

#include "core/settings/XmlRecordFile.h"

#include <QDir>
#include <QFileInfo>

#include <optional>

namespace OFS {

namespace {

using Kind = OptimizeItem::Kind;

const QString kRoot = QStringLiteral("optimize");
const QString kElement = QStringLiteral("keep");
const QString kProject = QStringLiteral("project");
const QString kKind = QStringLiteral("kind");
const QString kNumber = QStringLiteral("number");
const QString kIndex = QStringLiteral("index");

const QList<std::pair<Kind, QString>>& kindNames()
{
    static const QList<std::pair<Kind, QString>> names{{Kind::Sprite, QStringLiteral("sprite")},
                                                       {Kind::Animation, QStringLiteral("animation")},
                                                       {Kind::Sound, QStringLiteral("sound")},
                                                       {Kind::State, QStringLiteral("state")}};
    return names;
}

std::optional<Kind> kindOf(const QString& name)
{
    for (const auto& [kind, text] : kindNames()) {
        if (text == name)
            return kind;
    }
    return std::nullopt;
}

QString nameOf(Kind kind)
{
    for (const auto& [known, text] : kindNames()) {
        if (known == kind)
            return text;
    }
    return {};
}

bool hasIndex(Kind kind)
{
    return kind == Kind::Sprite || kind == Kind::Sound;
}

QString cleanPath(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool samePath(const QString& a, const QString& b)
{
#if defined(Q_OS_WIN)
    return cleanPath(a).compare(cleanPath(b), Qt::CaseInsensitive) == 0;
#else
    return cleanPath(a) == cleanPath(b);
#endif
}

OptimizeKept normalized(const OptimizeKept& item)
{
    return {item.kind, item.number, hasIndex(item.kind) ? item.index : 0};
}

} // namespace

KeptItems::KeptItems(QObject* parent)
    : QObject(parent)
{}

void KeptItems::load(const QString& path)
{
    m_path = path;
    read();
}

void KeptItems::read()
{
    m_entries.clear();
    m_readable = true;
    if (QFileInfo::exists(m_path)) {
        const auto result = XmlRecordFile::read(m_path, kRoot, kElement);
        m_readable = result.ok();
        for (const XmlRecord& record : result.records) {
            const QString project = record.value(kProject);
            const std::optional<Kind> kind = kindOf(record.value(kKind));
            bool numberOk = false;
            bool indexOk = false;
            const int number = record.value(kNumber).toInt(&numberOk);
            const int index = record.value(kIndex, QStringLiteral("0")).toInt(&indexOk);
            if (project.isEmpty() || !kind || !numberOk || !indexOk)
                continue;
            const OptimizeKept item = normalized({*kind, number, index});
            if (!of(project).contains(item))
                m_entries.append({cleanPath(project), item});
        }
    }
}

bool KeptItems::save(QString* error) const
{
    if (m_path.isEmpty() || !m_readable) {
        if (error)
            *error = m_path.isEmpty() ? QStringLiteral("not loaded") : m_path + QStringLiteral(" can't be read");
        return false;
    }
    QList<XmlRecord> records;
    for (const Entry& entry : m_entries)
        records.append(XmlRecord{{kProject, entry.project},
                                 {kKind, nameOf(entry.item.kind)},
                                 {kNumber, QString::number(entry.item.number)},
                                 {kIndex, QString::number(entry.item.index)}});
    return XmlRecordFile::write(m_path, kRoot, kElement, records, error);
}

QList<OptimizeKept> KeptItems::of(const QString& project) const
{
    QList<OptimizeKept> out;
    for (const Entry& entry : m_entries) {
        if (samePath(entry.project, project))
            out.append(entry.item);
    }
    return out;
}

void KeptItems::add(const QString& project, const QList<OptimizeKept>& items)
{
    if (!m_path.isEmpty() && m_readable)
        read();
    const QList<OptimizeKept> before = of(project);
    QList<OptimizeKept> added;
    for (const OptimizeKept& item : items) {
        const OptimizeKept kept = normalized(item);
        if (nameOf(kept.kind).isEmpty() || before.contains(kept) || added.contains(kept))
            continue;
        added.append(kept);
        m_entries.append({cleanPath(project), kept});
    }
    if (added.isEmpty())
        return;
    save();
    Q_EMIT changed();
}

void KeptItems::remove(const QString& project, const QList<OptimizeKept>& items)
{
    if (!m_path.isEmpty() && m_readable)
        read();
    QList<OptimizeKept> gone;
    for (const OptimizeKept& item : items)
        gone.append(normalized(item));
    const qsizetype removed = m_entries.removeIf([&project, &gone](const Entry& entry) {
        return samePath(entry.project, project) && gone.contains(entry.item);
    });
    if (removed == 0)
        return;
    save();
    Q_EMIT changed();
}

void KeptItems::clear()
{
    if (m_entries.isEmpty())
        return;
    m_entries.clear();
    save();
    Q_EMIT changed();
}

} // namespace OFS
