#include "tools/converter/ConverterTool.h"

#include "tools/converter/ConverterPage.h"

namespace mt {

QString ConverterTool::name() const
{
    return QObject::tr("Convertisseur de médias");
}

QString ConverterTool::description() const
{
    return QObject::tr("Changez le codec, la résolution, le balayage (entrelacé ↔ progressif) "
                       "et la fréquence d'images de vos vidéos, par lots.");
}

ToolPage *ConverterTool::createPage(QWidget *parent)
{
    return new ConverterPage(parent);
}

} // namespace mt
