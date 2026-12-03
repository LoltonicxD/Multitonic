#pragma once

#include "tools/photo/Document.h"
#include "tools/photo/Params.h"

#include <array>
#include <vector>

// Réglages d'image (niveaux, courbes, teinte/saturation…). Ils servent à la fois aux
// calques de réglage (non destructifs) et au menu Image › Réglages (destructif).
namespace mt::photo {

struct AdjustmentInfo
{
    QString key;
    QString name;
    QString shortcut; // ex. « Ctrl+L »
};
QVector<AdjustmentInfo> adjustmentKinds();
QString adjustmentName(const QString &key);
ParamList adjustmentParams(const QString &key);
Adjustment makeAdjustment(const QString &key);

// Courbe : points (x, y) dans 0..255 → table de 256 valeurs (spline monotone).
std::array<float, 256> curveTable(const QVariantList &points);
// Niveaux : [noir entrée, blanc entrée, gamma, noir sortie, blanc sortie].
std::array<float, 256> levelsTable(const QVariantList &levels);
QVariantList defaultLevels();
QVariantList defaultCurve();

// Réglage préparé (tables précalculées) appliqué pixel par pixel, couleurs 0..1 non prémultipliées.
class PreparedAdjustment
{
public:
    explicit PreparedAdjustment(const Adjustment &adj);
    void apply(float &r, float &g, float &b) const;
    bool isIdentity() const { return m_identity; }

private:
    enum class K { None, BrightnessContrast, Levels, Curves, Exposure, Vibrance, HueSaturation, ColorBalance,
                   BlackWhite, PhotoFilter, ChannelMixer, Invert, Posterize, Threshold, GradientMap, SelectiveColor };
    K m_kind = K::None;
    bool m_identity = false;
    // Tables : maître puis R, G, B.
    std::array<float, 256> m_lut[4];
    bool m_useLut = false;
    float m_p[48] = {};
    std::vector<float> m_gradient; // 256 × RGB
    void lut(float &r, float &g, float &b) const;
};

// Applique un réglage à une image ARGB32 prémultipliée, pondéré par « mask »
// (Grayscale8 de même taille, ou nul = partout).
void applyAdjustment(QImage &image, const Adjustment &adj, const QImage &mask = {}, const QPoint &maskOffset = {});

// Conversions de couleur utilitaires (0..1).
void rgbToHsl(float r, float g, float b, float &h, float &s, float &l);
void hslToRgb(float h, float s, float l, float &r, float &g, float &b);
float luminance(float r, float g, float b);

} // namespace mt::photo
