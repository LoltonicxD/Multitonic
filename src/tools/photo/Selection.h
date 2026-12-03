#pragma once

#include <QImage>
#include <QLineF>
#include <QPainterPath>
#include <QVector>

// Sélections : masques Grayscale8 de la taille du canevas (255 = sélectionné).
namespace mt::photo::sel {

enum class Mode { Replace, Add, Subtract, Intersect };

QImage empty(const QSize &size);
QImage full(const QSize &size);
QImage fromPath(const QSize &size, const QPainterPath &path, bool antialias = true);

// Combine « shape » avec la sélection courante (nulle = aucune sélection).
QImage combine(const QImage &current, const QImage &shape, Mode mode);

// Baguette magique / pot de peinture : pixels proches de la couleur du point de départ.
QImage colorRange(const QImage &premul, const QPoint &seed, int tolerance, bool contiguous, bool antialias = true);

QImage feather(const QImage &mask, double radius);
QImage expand(const QImage &mask, double radius);
QImage contract(const QImage &mask, double radius);
QImage border(const QImage &mask, double width);
QImage smooth(const QImage &mask, double radius);
QImage invert(const QImage &mask);
// Couche alpha d'un calque comme sélection.
QImage fromAlpha(const QImage &premul);

bool isEmpty(const QImage &mask);
QRect bounds(const QImage &mask);
// Contour (segments horizontaux / verticaux en coordonnées canevas) pour les « fourmis ».
QVector<QLineF> outline(const QImage &mask);

} // namespace mt::photo::sel
