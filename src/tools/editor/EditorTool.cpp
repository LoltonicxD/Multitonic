#include "tools/editor/EditorTool.h"

#include "tools/editor/EditorPage.h"

namespace mt {

QString EditorTool::name() const
{
    return QObject::tr("Montage vidéo");
}

QString EditorTool::description() const
{
    return QObject::tr("Coupez, assemblez et étalonnez vos clips : timeline, transitions, textes, musique, "
                       "filtres et colorimétrie avec aperçu en direct.");
}

ToolPage *EditorTool::createPage(QWidget *parent)
{
    return new editor::EditorPage(parent);
}

} // namespace mt
