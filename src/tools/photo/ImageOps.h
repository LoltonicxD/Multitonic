#pragma once

#include <QImage>
#include <QRect>

#include <vector>

// Opérations d'image bas niveau partagées par les filtres, les styles et la sélection.
namespace mt::photo::ops {

// Flou gaussien approché (3 flous boîte). ARGB32 prémultiplié ou Grayscale8.
QImage gaussianBlur(const QImage &image, double radius);
QImage boxBlur(const QImage &image, int radius);

// Couche alpha d'une image ARGB32 prémultipliée (Grayscale8).
QImage alphaChannel(const QImage &image);
// Distance euclidienne de chaque pixel au pixel « allumé » (>= 128) le plus proche.
std::vector<float> distanceToOn(const QImage &gray);
// Dilatation / érosion d'un masque de niveaux de gris, avec bords adoucis.
QImage dilate(const QImage &gray, double radius);
QImage erode(const QImage &gray, double radius);

// Échantillonnage bilinéaire (bords étendus si clamp, sinon transparent).
QRgb sampleBilinear(const QImage &premul, double x, double y, bool clampEdges = true);

// out = a + (b - a) × masque (masque Grayscale8 de la taille du canevas, image posée en offset).
void blendByMask(QImage &target, const QImage &original, const QImage &filtered, const QImage &mask,
                 const QPoint &offset);

// Remplit d'une couleur (non prémultipliée) en conservant l'alpha de chaque pixel × opacité.
QImage tinted(const QImage &alpha, const QColor &color, double opacity);

// Multiplie l'alpha de « image » par le masque (Grayscale8, même taille).
void multiplyAlpha(QImage &image, const QImage &mask, double opacity = 1.0);

// Image entièrement transparente ?
bool isEmpty(const QImage &image);
// Rectangle des pixels non transparents (ou non nuls pour Grayscale8).
QRect opaqueBounds(const QImage &image);

// Histogramme de luminance et des 3 couches (4 × 256).
std::vector<int> histogram(const QImage &image);

} // namespace mt::photo::ops
