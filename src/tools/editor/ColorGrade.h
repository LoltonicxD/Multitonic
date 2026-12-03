#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <array>
#include <memory>

namespace mt::editor {

struct Rgb
{
    float r = 0, g = 0, b = 0;
};

// Roue chromatique : une teinte (0–360°) et une intensité (0–1).
struct ColorWheel
{
    double hue = 0;
    double amount = 0;
    bool isNeutral() const { return amount <= 1e-6; }
    bool operator==(const ColorWheel &o) const { return hue == o.hue && amount == o.amount; }
};

// Réglages de colorimétrie d'un clip. Tous les curseurs vont de -100 à 100
// (0 = neutre), sauf hue (-180..180°), fade (0..100) et les intensités (0..100).
struct ColorGrade
{
    // Lumière
    double exposure = 0;
    double brightness = 0;
    double contrast = 0;
    double highlights = 0;
    double shadows = 0;
    double whites = 0;
    double blacks = 0;
    // Couleur
    double temperature = 0;
    double tint = 0;
    double saturation = 0;
    double vibrance = 0;
    double hue = 0;
    // Effet
    double fade = 0;
    // Roues : ombres (lift), tons moyens (gamma), hautes lumières (gain)
    ColorWheel lift, gamma, gain;
    // Courbes : vides = identité. Points (x, y) dans [0, 1].
    QVector<QPointF> curveMaster, curveRed, curveGreen, curveBlue;
    // Filtre prédéfini (identifiant) et intensité
    QString filter;
    double filterIntensity = 100;
    // LUT externe (.cube) et intensité
    QString lutPath;
    double lutIntensity = 100;

    bool isIdentity() const;
    bool hasAdjustments() const; // réglages manuels (hors filtre et LUT)
    bool operator==(const ColorGrade &o) const;
    bool operator!=(const ColorGrade &o) const { return !(*this == o); }

    QJsonObject toJson() const;
    static ColorGrade fromJson(const QJsonObject &o);
};

struct FilterPreset
{
    QString id;
    QString name;
    ColorGrade grade;
};
const QVector<FilterPreset> &filterPresets();
const FilterPreset *findFilter(const QString &id);

// Courbe tonale échantillonnée (interpolation cubique monotone).
class ToneCurve
{
public:
    ToneCurve() = default;
    explicit ToneCurve(QVector<QPointF> points);
    bool isIdentity() const { return m_identity; }
    float map(float x) const;
    // Valeur interpolée exacte (utilisée pour dessiner la courbe).
    static double evaluate(const QVector<QPointF> &points, double x);
    static bool isIdentityCurve(const QVector<QPointF> &points);

private:
    bool m_identity = true;
    std::array<float, 1025> m_table{};
};

class CubeLut;

// Applique un ColorGrade à des couleurs. Les tables sont précalculées à la construction.
class ColorProcessor
{
public:
    explicit ColorProcessor(const ColorGrade &grade, std::shared_ptr<const CubeLut> userLut = {});
    ~ColorProcessor();
    Rgb apply(Rgb c) const;
    bool isIdentity() const { return m_identity; }

private:
    Rgb applyBasic(Rgb c) const;

    ColorGrade m_g;
    bool m_identity = true;
    bool m_basicIdentity = true;
    std::shared_ptr<const CubeLut> m_lut;
    std::unique_ptr<ColorProcessor> m_filter;
    float m_filterMix = 0;
    float m_lutMix = 0;
    float m_wb[3] = {1, 1, 1};
    float m_expo = 1;
    Rgb m_lift, m_gamma, m_gain;
    ToneCurve m_master, m_red, m_green, m_blue;
};

} // namespace mt::editor
