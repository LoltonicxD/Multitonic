#include "tools/library/LibraryTool.h"

#include "tools/library/LibraryPage.h"

namespace mt {

QString LibraryTool::name() const
{
    return QObject::tr("Dépôt de vidéos");
}

QString LibraryTool::description() const
{
    return QObject::tr("Rassemblez vos vidéos en un seul endroit : miniatures, infos techniques, "
                       "favoris, étiquettes et recherche instantanée.");
}

ToolPage *LibraryTool::createPage(QWidget *parent)
{
    return new LibraryPage(parent);
}

} // namespace mt
