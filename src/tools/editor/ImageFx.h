#pragma once

#include <QImage>

#include <algorithm>
#include <cmath>

// Petits traitements d'image partagés par l'aperçu (effets, transitions, textes).
// Les fonctions travaillent sur des images 32 bits (4 octets par pixel, quel que soit l'ordre).
namespace mt::editor::fx {

inline double clamp01(double v)
{
    return std::clamp(v, 0.0, 1.0);
}

// Même définition que smoothstep() de FFmpeg (et du GLSL).
inline double smoothstep(double edge0, double edge1, double x)
{
    const double t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3 - 2 * t);
}

inline double fract(double v)
{
    return v - std::floor(v);
}

// Bruit pseudo-aléatoire déterministe dans [0, 1[ : même formule que les expressions FFmpeg
// « mod(abs(sin(n)*43758.5453),1) », pour que l'aperçu et l'export tombent sur les mêmes valeurs.
inline double hash(double n)
{
    return std::fmod(std::abs(std::sin(n) * 43758.5453), 1.0);
}

// Bruit 2D de la transition « dissolve » de FFmpeg.
inline double frand(double x, double y)
{
    return fract(std::sin(x * 12.9898 + y * 78.233) * 43758.545);
}

// Flou gaussien approché (trois flous en boîte), sigma en pixels.
void blur(QImage &image, double sigma);
// Flou horizontal en boîte (fenêtre de « size » pixels).
void boxBlurHorizontal(QImage &image, int size);

// Rayon d'un flou en boîte qui, appliqué trois fois, approche un flou gaussien de cet écart type.
int boxRadiusForSigma(double sigma);

} // namespace mt::editor::fx
