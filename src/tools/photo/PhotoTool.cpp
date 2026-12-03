#include "tools/photo/PhotoTool.h"

#include "tools/photo/PhotoPage.h"

namespace mt {

QString PhotoTool::name() const
{
    return QObject::tr("Éditeur photo");
}

QString PhotoTool::description() const
{
    return QObject::tr("Retouchez et composez vos images : calques, masques, groupes, styles de calque, "
                       "réglages, filtres, sélections et outils de peinture.");
}

ToolPage *PhotoTool::createPage(QWidget *parent)
{
    return new photo::PhotoPage(parent);
}

} // namespace mt
