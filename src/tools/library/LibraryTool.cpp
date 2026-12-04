#include "tools/library/LibraryTool.h"

#include "tools/library/LibraryPage.h"

namespace mt {

QString LibraryTool::name() const
{
    return QObject::tr("Dépôt de médias");
}

QString LibraryTool::description() const
{
    return QObject::tr("Rassemblez vidéos, images et sons dans un dossier qui vous suit : miniatures, infos "
                       "techniques, favoris, étiquettes, recherche et publication sur YouTube.");
}

ToolPage *LibraryTool::createPage(QWidget *parent)
{
    return new LibraryPage(parent);
}

} // namespace mt
