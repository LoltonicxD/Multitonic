#include "core/ToolRegistry.h"

#include "tools/audio/AudioTool.h"
#include "tools/audioconv/AudioConvTool.h"
#include "tools/converter/ConverterTool.h"
#include "tools/document/DocumentTool.h"
#include "tools/downloader/DownloaderTool.h"
#include "tools/editor/EditorTool.h"
#include "tools/fillkey/FillKeyTool.h"
#include "tools/library/LibraryTool.h"
#include "tools/photo/PhotoTool.h"
#include "tools/regie/RegieTool.h"
#include "tools/removebg/RemoveBgTool.h"
#include "tools/resizer/ResizerTool.h"
#include "tools/schema/SchemaTool.h"
#include "tools/studio/StudioTool.h"
#include "tools/temptaff/TempTaffTool.h"
#include "core/AppEvents.h"

#include <QHash>
#include <QSettings>

#include <algorithm>

namespace mt {

ToolRegistry &ToolRegistry::instance()
{
    static ToolRegistry registry;
    return registry;
}

void ToolRegistry::registerBuiltinTools()
{
    auto &r = instance();
    if (!r.m_tools.empty())
        return;
    r.add(std::make_unique<LibraryTool>());
    r.add(std::make_unique<ConverterTool>());
    r.add(std::make_unique<EditorTool>());
    r.add(std::make_unique<AudioTool>());
    r.add(std::make_unique<PhotoTool>());
    r.add(std::make_unique<StudioTool>());
    r.add(std::make_unique<SchemaTool>());
    r.add(std::make_unique<DownloaderTool>());
    r.add(std::make_unique<AudioConvTool>());
    r.add(std::make_unique<RemoveBgTool>());
    r.add(std::make_unique<DocumentTool>());
    r.add(std::make_unique<FillKeyTool>());
    r.add(std::make_unique<ResizerTool>());
    r.add(std::make_unique<TempTaffTool>());
    r.add(std::make_unique<RegieTool>());
    // ➜ Les prochains outils s'ajoutent ici.
}

void ToolRegistry::add(std::unique_ptr<Tool> tool)
{
    m_tools.push_back(std::move(tool));
}

Tool *ToolRegistry::find(const QString &id) const
{
    for (const auto &t : m_tools)
        if (t->id() == id)
            return t.get();
    return nullptr;
}

QList<ToolCategory> ToolRegistry::categories()
{
    return {
        {QStringLiteral("video"), QObject::tr("Vidéo"),
         QObject::tr("Ranger, monter, convertir et récupérer vos vidéos."), QStringLiteral("film")},
        {QStringLiteral("audio"), QObject::tr("Audio"),
         QObject::tr("Enregistrer, éditer et convertir le son."), QStringLiteral("music")},
        {QStringLiteral("image"), QObject::tr("Image"),
         QObject::tr("Retoucher, détourer et redimensionner vos images."), QStringLiteral("image")},
        {QStringLiteral("live"), QObject::tr("Scène et diffusion"),
         QObject::tr("Direct multi-plateformes, plans de feu, régie, gélatines et planning de salle."), QStringLiteral("sliders")},
        {QStringLiteral("work"), QObject::tr("Travail et documents"),
         QObject::tr("Suivi d'heures et conversion de documents."), QStringLiteral("utilities/file-text")},
        {QStringLiteral("other"), QObject::tr("Autres outils"), QString(), QStringLiteral("sparkles")},
    };
}

QString ToolRegistry::categoryOf(const QString &toolId)
{
    static const QHash<QString, QString> map = {
        {QStringLiteral("library"), QStringLiteral("video")},
        {QStringLiteral("editor"), QStringLiteral("video")},
        {QStringLiteral("converter"), QStringLiteral("video")},
        {QStringLiteral("downloader"), QStringLiteral("video")},
        {QStringLiteral("audio"), QStringLiteral("audio")},
        {QStringLiteral("audioconv"), QStringLiteral("audio")},
        {QStringLiteral("photo"), QStringLiteral("image")},
        {QStringLiteral("removebg"), QStringLiteral("image")},
        {QStringLiteral("resizer"), QStringLiteral("image")},
        {QStringLiteral("fillkey"), QStringLiteral("image")},
        {QStringLiteral("studio"), QStringLiteral("live")},
        {QStringLiteral("schema"), QStringLiteral("live")},
        {QStringLiteral("regie"), QStringLiteral("live")},
        {QStringLiteral("temptaff"), QStringLiteral("work")},
        {QStringLiteral("document"), QStringLiteral("work")},
    };
    return map.value(toolId, QStringLiteral("other"));
}

std::vector<Tool *> ToolRegistry::toolsIn(const QString &categoryId) const
{
    std::vector<Tool *> out;
    for (const auto &t : m_tools)
        if (categoryOf(t->id()) == categoryId)
            out.push_back(t.get());
    return out;
}

QStringList ToolRegistry::favorites()
{
    QStringList ids = QSettings().value(QStringLiteral("home/favorites")).toStringList();
    // Un outil retiré d'une version à l'autre disparaît simplement des favoris.
    if (!instance().m_tools.empty())
        ids.erase(std::remove_if(ids.begin(), ids.end(), [](const QString &id) { return !instance().find(id); }),
                  ids.end());
    return ids;
}

bool ToolRegistry::isFavorite(const QString &toolId)
{
    return favorites().contains(toolId);
}

void ToolRegistry::setFavorite(const QString &toolId, bool favorite)
{
    QStringList ids = favorites();
    if (favorite == ids.contains(toolId))
        return;
    if (favorite)
        ids.append(toolId);
    else
        ids.removeAll(toolId);
    QSettings().setValue(QStringLiteral("home/favorites"), ids);
    emit AppEvents::instance()->favoritesChanged();
}

namespace {
QString fold(const QString &text)
{
    const QString d = text.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(d.size());
    for (const QChar c : d)
        if (c.category() != QChar::Mark_NonSpacing)
            out.append(c.toLower());
    return out;
}
} // namespace

bool ToolRegistry::matches(const Tool &tool, const QString &query)
{
    const QStringList words = fold(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return true;
    QString category;
    for (const ToolCategory &c : categories())
        if (c.id == categoryOf(tool.id()))
            category = c.name;
    const QString haystack = fold(tool.name() + QLatin1Char(' ') + tool.description() + QLatin1Char(' ') + category);
    for (const QString &w : words)
        if (!haystack.contains(w))
            return false;
    return true;
}

} // namespace mt
