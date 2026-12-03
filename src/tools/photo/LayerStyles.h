#pragma once

#include "tools/photo/Document.h"
#include "tools/photo/Params.h"

// Styles de calque (ombre portée, lueurs, biseau, contour, incrustations…).
namespace mt::photo {

ParamList effectParams(Effect e);
QVariantMap effectDefaults(Effect e);
// Active un effet avec ses réglages par défaut s'il n'en a pas encore.
void enableEffect(LayerStyle &style, Effect e, bool on = true);

// Rend le calque avec ses effets. « content » est le contenu brut (taille du canevas,
// ARGB32 prémultiplié) ; l'opacité de fond (fillOpacity) n'agit que sur le contenu.
QImage renderStyled(const QImage &content, const LayerStyle &style, double fillOpacity);

// Préréglages de style rapides (bouton « fx » du panneau des calques).
struct StylePreset
{
    QString name;
    LayerStyle style;
};
QVector<StylePreset> stylePresets();

} // namespace mt::photo
