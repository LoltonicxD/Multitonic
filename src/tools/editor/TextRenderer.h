#pragma once

#include "tools/editor/EditProject.h"

#include <QImage>
#include <QRectF>
#include <QSize>

class QPainter;

// Dessin des textes : le même code sert à l'aperçu et à l'export (images PNG
// superposées par FFmpeg), pour que le rendu final soit identique à l'écran.
namespace mt::editor::text {

// Durée des animations d'entrée et de sortie, en secondes.
constexpr double kAnimationDuration = 0.4;

QFont font(const TextClip &clip, const QSize &frame);
// Rectangle occupé par le texte (fond compris), sans animation.
QRectF bounds(const TextClip &clip, const QSize &frame);
// Dessine le texte ; « local » = temps écoulé depuis le début du texte (pour les animations).
void paint(QPainter &painter, const TextClip &clip, const QSize &frame, double local);
// Image transparente de la taille du cadre, avec le texte à l'instant « local ».
QImage render(const TextClip &clip, const QSize &frame, double local);
// Le texte est-il animé à l'instant local (sinon l'image est identique à l'image statique) ?
bool isAnimatedAt(const TextClip &clip, double local);

} // namespace mt::editor::text
