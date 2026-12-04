#pragma once

#include "tools/editor/EditProject.h"

#include <QImage>
#include <QSize>
#include <QString>

// Rendu des transitions pour l'aperçu et les vignettes. Chaque transition reproduit le calcul
// du filtre « xfade » de FFmpeg utilisé à l'export, pour que l'aperçu corresponde au fichier final.
namespace mt::editor::transitions {

// Image de « a » vers « b » ; x = avancement de 0 (tout « a ») à 1 (tout « b »).
// Les deux images doivent avoir la même taille (format 32 bits) ; le résultat est en RGBX8888.
QImage render(const QImage &a, const QImage &b, double x, const QString &type);

// Images d'exemple pour les vignettes animées (0 = clip sortant, 1 = clip entrant).
QImage sampleFrame(int which, const QSize &size);

} // namespace mt::editor::transitions
