#pragma once

#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

// Redimensionnement d'images : calcul des dimensions et rééchantillonnage de qualité.
namespace mt::resize {

enum class Mode {
    Percent,  // échelle en %
    Exact,    // largeur × hauteur (avec un mode d'ajustement)
    Width,    // largeur imposée, hauteur proportionnelle
    Height,   // hauteur imposée, largeur proportionnelle
    LongEdge, // plus grand côté imposé
};

enum class Fit {
    Contain, // tient dans le cadre, proportions gardées (résultat ≤ cadre)
    Cover,   // remplit le cadre puis recadre au centre
    Stretch, // déforme pour coller exactement
    Pad,     // tient dans le cadre puis complète avec une couleur (taille exacte)
};

enum class Quality { Fast, Smooth, Lanczos };

struct Preset
{
    QString id;
    QString group;
    QString label;
    QSize size;
};
QList<Preset> presets();

struct Spec
{
    Mode mode = Mode::Percent;
    double percent = 50;
    QSize size = QSize(1920, 1080);
    Fit fit = Fit::Contain;
    QColor padColor = Qt::black; // transparent possible
    bool noUpscale = true;
    Quality quality = Quality::Lanczos;

    QJsonObject toJson() const;
    static Spec fromJson(const QJsonObject &o);
};

// Résultat du calcul : l'image source est mise à l'échelle `scaled`, puis la zone
// `crop` (dans l'image mise à l'échelle) est posée en `offset` sur un canevas `canvas`.
struct Geometry
{
    QSize scaled;
    QRect crop;
    QSize canvas;
    QPoint offset;
    bool valid() const { return scaled.width() > 0 && scaled.height() > 0 && canvas.isValid(); }
};

Geometry compute(const QSize &source, const Spec &spec);
QImage apply(const QImage &source, const Spec &spec);
// Rééchantillonnage seul (taille exacte) selon la qualité demandée.
QImage resample(const QImage &source, const QSize &size, Quality quality);
// Lanczos 3 lobes, séparable, avec alpha prémultiplié (pas de franges sombres).
QImage lanczos(const QImage &source, const QSize &size);

// Nom de sortie à partir d'un modèle : {nom}, {l}, {h}, {pct}.
QString outputName(const QString &pattern, const QString &baseName, const QSize &size, double percent);

} // namespace mt::resize
