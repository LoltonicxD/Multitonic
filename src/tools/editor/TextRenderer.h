#pragma once

#include "tools/editor/EditProject.h"

#include <QImage>
#include <QRectF>
#include <QSize>

class QPainter;

// Dessin des textes : le même code sert à l'aperçu et à l'export (images PNG
// superposées par FFmpeg), pour que le rendu final soit identique à l'écran.
namespace mt::editor::text {

// Durée par défaut des animations d'entrée et de sortie, en secondes.
constexpr double kAnimationDuration = 0.4;

QFont font(const TextClip &clip, const QSize &frame);
// Durée effective des animations d'entrée et de sortie (limitée à la moitié du texte).
double animationDuration(const TextClip &clip);
// Rectangle occupé par le texte (fond compris), sans animation.
QRectF bounds(const TextClip &clip, const QSize &frame);
// Dessine le texte ; « local » = temps écoulé depuis le début du texte (pour les animations).
void paint(QPainter &painter, const TextClip &clip, const QSize &frame, double local);
// Image transparente de la taille du cadre, avec le texte à l'instant « local ».
QImage render(const TextClip &clip, const QSize &frame, double local);
// Le texte est-il animé à l'instant local (sinon l'image est identique à l'image statique) ?
bool isAnimatedAt(const TextClip &clip, double local);

// Styles prêts à l'emploi (façon CapCut) : seule l'apparence change, pas le texte ni le minutage.
struct TextStyle
{
    QString name;
    TextClip look;
};
const QVector<TextStyle> &styles();
// Applique l'apparence de « style » à « clip » (police, couleurs, contour, ombre, lueur, fond).
void applyStyle(TextClip &clip, const TextClip &style);

} // namespace mt::editor::text
