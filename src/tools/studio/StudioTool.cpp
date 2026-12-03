#include "tools/studio/StudioTool.h"

#include "tools/studio/StudioPage.h"

#include <QObject>

// Les icônes du studio sont dans leur propre fichier de ressources (resources/studio.qrc),
// initialisé ici pour ne pas toucher à main.cpp.
static void initStudioResources()
{
    Q_INIT_RESOURCE(studio);
}

namespace mt {

StudioTool::StudioTool()
{
    initStudioResources();
}

QString StudioTool::name() const
{
    return QObject::tr("Studio de diffusion");
}

QString StudioTool::description() const
{
    return QObject::tr("Enregistrez et diffusez en direct : scènes, captures d'écran, de jeu et de caméra, "
                       "mode studio avec aperçu et programme, mixeur audio complet.");
}

ToolPage *StudioTool::createPage(QWidget *parent)
{
    return new studio::StudioPage(parent);
}

} // namespace mt
