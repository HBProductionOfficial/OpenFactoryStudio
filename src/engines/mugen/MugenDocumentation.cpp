#include "engines/mugen/MugenEngine.h"

#include "core/app/AppContext.h"
#include "core/engine/RunConfiguration.h"
#include "core/project/Project.h"
#include "core/syntax/SyntaxDatabase.h"
#include "engines/mugen/docs/ElecbyteDocs.h"
#include "engines/mugen/docs/IkemenWiki.h"
#include "engines/mugen/emulator/EmulatorSession.h"

#include <QDir>
#include <QFileInfo>

namespace OFS::Mugen {

QString MugenEngine::elecbyteDocsFolder(const Project& project) const
{
    QStringList engines{EmulatorSession::engineFolderOf(project.filePath())};
    if (m_context) {
        for (const RunConfiguration& run : RunConfiguration::load(m_context->engineConfig(name()))) {
            if (!run.executable.isEmpty())
                engines << QFileInfo(run.executable).absolutePath();
        }
    }
    return Mugen::ElecbyteDocs::docsFolderOf(engines);
}

namespace {

QString ikemenParamDoc(const SyntaxParam* param, const SyntaxBlock& block)
{
    return param ? SyntaxDatabase::paramDoc(*param, block) : QString();
}

} // namespace

QString MugenEngine::ikemenDocAddress(const DocTopic& topic) const
{
    const SyntaxDatabase* db = syntax();
    if (topic.kind == QLatin1String("redirect"))
        return db->redirectDoc(topic.name);
    if (topic.kind == QLatin1String("trigger")) {
        const SyntaxTrigger* trigger = db->trigger(topic.name);
        return trigger && SyntaxDatabase::isIkemen(trigger->minver) ? trigger->doc : QString();
    }
    if (topic.kind == QLatin1String("key")) {
        const SyntaxFileType* file = db->fileType(topic.fileType);
        if (!file)
            return {};
        for (const SyntaxBlock& block : file->blocks) {
            if (block.name.compare(topic.name, Qt::CaseInsensitive) != 0)
                continue;
            return ikemenParamDoc(db->param(topic.fileType, block, topic.param), block);
        }
        return {};
    }
    const bool statedef = topic.kind == QLatin1String("statedef");
    if (!statedef && topic.kind != QLatin1String("sctrl"))
        return {};
    const SyntaxFileType* state = db->fileType(QStringLiteral("state"));
    if (!state)
        return {};
    for (const SyntaxBlock& block : state->blocks) {
        const bool match = statedef ? block.section.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) == 0
                                    : block.section.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0 &&
                                          block.typeName.compare(topic.name, Qt::CaseInsensitive) == 0;
        if (!match)
            continue;
        const QString paramName = statedef ? topic.name : topic.param;
        if (!paramName.isEmpty()) {
            if (const QString doc = ikemenParamDoc(db->param(QStringLiteral("state"), block, paramName), block);
                !doc.isEmpty())
                return doc;
        }
        return !statedef && SyntaxDatabase::isIkemen(block.minver) ? block.doc : QString();
    }
    return {};
}

DocPage MugenEngine::ikemenDocumentation(const DocTopic& topic, const QString& address) const
{
    Mugen::IkemenWiki& wiki = Mugen::IkemenWiki::instance();
    wiki.setCacheFolder(userDataDir() + QStringLiteral("/docs-cache/ikemen"));
    const Mugen::IkemenWiki::Section section = wiki.section(address, !topic.forTooltip);
    DocPage page;
    page.source = tr("From the Ikemen GO wiki");
    const QString fallback = topic.kind == QLatin1String("key") ? topic.param : topic.name;
    page.title =
        topic.kind == QLatin1String("sctrl") ? topic.name : (section.title.isEmpty() ? fallback : section.title);
    const QString open = QStringLiteral("<p><a href=\"%1\">%2</a></p>")
                             .arg(address.toHtmlEscaped(), tr("Open this page in the browser").toHtmlEscaped());
    const QString heading = !topic.param.isEmpty() && !section.title.isEmpty()
                                ? QStringLiteral("<h3>%1</h3>").arg(section.title.toHtmlEscaped())
                                : QString();
    if (!section.html.isEmpty()) {
        page.html = heading + section.html + open;
        page.summary = section.summary;
    } else if (section.pending) {
        page.pending = true;
        page.html = QStringLiteral("<p>%1</p>").arg(tr("Getting the page from the Ikemen GO wiki...")) + open;
    } else if (!section.error.isEmpty()) {
        page.html = QStringLiteral("<p>%1</p>")
                        .arg(tr("The Ikemen GO wiki couldn't be reached: %1").arg(section.error).toHtmlEscaped()) +
                    open;
    } else {
        page.html = open;
    }
    if (page.summary.isEmpty())
        page.summary = tr("Only Ikemen GO has this. Ctrl+click shows its page from the Ikemen GO wiki.");
    return page;
}

DocPage MugenEngine::documentation(const Project& project, const DocTopic& topic) const
{
    // Only addresses on the Ikemen GO wiki, since the page links to it.
    if (const QString address = ikemenDocAddress(topic); Mugen::IkemenWiki::parseUrl(address, nullptr, nullptr))
        return ikemenDocumentation(topic, address);
    const QString folder = elecbyteDocsFolder(project);
    if (!folder.isEmpty()) {
        const std::shared_ptr<const Mugen::ElecbyteDocs> docs = Mugen::ElecbyteDocs::forFolder(folder);
        const Mugen::ElecbyteDocs::Entry* entry = nullptr;
        if (topic.kind == QLatin1String("sctrl"))
            entry = docs->controller(topic.name);
        else if (topic.kind == QLatin1String("trigger"))
            entry = docs->trigger(topic.name);
        else if (topic.kind == QLatin1String("statedef"))
            entry = docs->statedefParam(topic.name);
        else if (topic.kind == QLatin1String("link") && topic.name.startsWith(QLatin1String("ofsdoc:")))
            entry =
                docs->entry(topic.name.mid(7).section(QLatin1Char('/'), 0, 0), topic.name.section(QLatin1Char('/'), 1));
        if (entry) {
            DocPage page;
            page.title = entry->title;
            page.html = entry->html;
            page.summary = entry->summary;
            const auto param = entry->params.constFind(topic.param.toLower());
            if (!topic.param.isEmpty() && param != entry->params.cend()) {
                page.anchor = param->anchor;
                page.summary = param->summary;
            }
            page.source = tr("From Elecbyte's M.U.G.E.N documentation in %1").arg(QDir::toNativeSeparators(folder));
            return page;
        }
    }
    return Engine::documentation(project, topic);
}

} // namespace OFS::Mugen
