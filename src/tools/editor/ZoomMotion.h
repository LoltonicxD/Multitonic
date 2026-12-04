#pragma once

#include <QImage>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

// Zooms animés d'un clip, façon CapCut : quelques images clés (instant, niveau de zoom, point visé)
// reliées par une courbe d'accélération. Des préréglages en un clic créent les images clés.
// Le même calcul sert à l'aperçu (C++) et à l'export (expression FFmpeg).
namespace mt::editor {

enum class ZoomEase {
    Smooth,   // départ et arrivée en douceur
    Linear,
    EaseIn,   // démarre lentement, finit vite
    EaseOut,  // démarre vite, finit en douceur (zoom « punch »)
    Hold,     // saut net à l'image clé suivante
};

struct ZoomKey
{
    double time = 0;              // secondes depuis le début du clip (sur la timeline)
    double scale = 1;             // 1 = image entière, 2 = zoom ×2
    QPointF center{0.5, 0.5};     // point visé, en fraction de l'image
    ZoomEase ease = ZoomEase::Smooth; // courbe jusqu'à l'image clé suivante

    QJsonObject toJson() const;
    static ZoomKey fromJson(const QJsonObject &o);
    bool operator==(const ZoomKey &o) const
    {
        return time == o.time && scale == o.scale && center == o.center && ease == o.ease;
    }
};

namespace zoom {

constexpr double kMinScale = 1.0;
constexpr double kMaxScale = 5.0;
constexpr int kMaxKeys = 40;

struct State
{
    double scale = 1;
    QPointF center{0.5, 0.5};
};

struct EaseKind
{
    ZoomEase id;
    QString key;
    QString label;
};
const QVector<EaseKind> &eases();
QString easeKey(ZoomEase e);
ZoomEase easeFrom(const QString &key);
// Courbe d'accélération : p ∈ [0, 1] → [0, 1].
double ease(ZoomEase e, double p);

// Trie, borne et dédoublonne les images clés.
void normalize(QVector<ZoomKey> &keys);
// État du zoom à l'instant t (secondes depuis le début du clip).
State evaluate(const QVector<ZoomKey> &keys, double t);
// Zone de l'image source affichée (fractions 0 – 1), le cadre ne sort jamais de l'image.
QRectF sourceRect(const State &s);
bool isActive(const QVector<ZoomKey> &keys);

// Aperçu : recadre l'image (bilinéaire) selon l'état du zoom à l'instant t.
void apply(QImage &image, const QVector<ZoomKey> &keys, double t);
// Export : filtre FFmpeg équivalent (vide si aucun zoom). « fps » = cadence des images du clip.
QString filter(const QVector<ZoomKey> &keys, double fps);

// Préréglages en un clic.
struct Preset
{
    QString id;
    QString label;
    QString description;
    bool usesPoint = false; // utilise le point choisi sur l'aperçu
};
const QVector<Preset> &presets();
const Preset *preset(const QString &id);
// Images clés d'un préréglage pour un clip de durée « length », intensité 0 – 100.
QVector<ZoomKey> makePreset(const QString &id, double length, double intensity, const QPointF &point = {0.5, 0.5});

} // namespace zoom

} // namespace mt::editor
