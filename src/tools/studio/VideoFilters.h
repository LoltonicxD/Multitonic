#pragma once

#include "tools/studio/AudioDsp.h"
#include "tools/studio/Properties.h"

#include <QImage>
#include <QList>

namespace mt::studio {

// Filtres vidéo appliqués à l'image d'une source avant composition (correction des couleurs,
// incrustation, LUT, flou…). Calcul CPU parallélisé par lignes.
QList<FilterTypeInfo> videoFilterTypes();
PropertyList videoFilterProperties(const QString &type);

// Applique la chaîne de filtres activés ; « timeSec » sert aux filtres animés (défilement).
QImage applyVideoFilters(const QImage &input, const QList<FilterInstance> &filters, double timeSec);
QImage applyVideoFilter(const QImage &input, const FilterInstance &filter, double timeSec);

} // namespace mt::studio
