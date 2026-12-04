#include "tools/schema/SchemaTool.h"

#include "tools/schema/SchemaPage.h"

#include <QObject>

namespace mt {

QString SchemaTool::name() const
{
    return QObject::tr("Plan de feu et régie");
}

QString SchemaTool::description() const
{
    return QObject::tr("Dessinez vos synoptiques de régie vidéo (EVS, mélangeurs, grilles, synchro, PTZ…) "
                       "et vos plans de feu, câblés, légendés et exportables en PNG, SVG ou PDF.");
}

ToolPage *SchemaTool::createPage(QWidget *parent)
{
    return new schema::SchemaPage(parent);
}

} // namespace mt
