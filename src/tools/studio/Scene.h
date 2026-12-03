#pragma once

#include "tools/studio/AudioDsp.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QTransform>
#include <QVariantMap>

namespace mt::studio {

// Ajustement dans un cadre de délimitation (comme « Type de cadre » d'OBS).
enum class BoundsType { None = 0, Stretch, ScaleInner, ScaleOuter, ScaleToWidth, ScaleToHeight, MaxOnly };

// Transformation d'un élément de scène, dans les coordonnées du canevas.
struct ItemTransform
{
    QPointF pos{0, 0};        // coin supérieur gauche du cadre (avant rotation)
    double rotation = 0;      // degrés, autour du centre du cadre
    QSizeF scale{1, 1};
    BoundsType boundsType = BoundsType::None;
    QSizeF bounds{0, 0};
    int cropLeft = 0, cropTop = 0, cropRight = 0, cropBottom = 0;
    bool flipH = false, flipV = false;

    QVariantMap toMap() const;
    static ItemTransform fromMap(const QVariantMap &m);
    bool operator==(const ItemTransform &o) const;
};

// Géométrie calculée d'un élément pour une taille de source donnée.
struct ItemGeometry
{
    QSizeF box;               // taille du cadre (non tourné)
    QRectF drawRect;          // où l'image est dessinée, en coordonnées du cadre
    QRect sourceRect;         // partie de la source utilisée (après rognage)
    QTransform toCanvas;      // cadre → canevas (translation + rotation)
    bool clip = false;        // rogner au cadre (ScaleOuter)

    QPolygonF canvasPolygon() const { return toCanvas.map(QPolygonF(QRectF(QPointF(0, 0), box))); }
    QRectF canvasBoundingRect() const { return canvasPolygon().boundingRect(); }
};

ItemGeometry computeGeometry(const ItemTransform &t, const QSize &sourceSize);

struct SceneItem
{
    QString id;
    QString sourceId;
    bool visible = true;
    bool locked = false;
    ItemTransform transform;
    QString blend = QStringLiteral("normal"); // normal, additive, multiply, screen, overlay, darken, lighten
    bool smooth = true;                       // filtrage lors de la mise à l'échelle

    QVariantMap toMap() const;
    static SceneItem fromMap(const QVariantMap &m);
};

struct Scene
{
    QString id;
    QString name;
    QList<SceneItem> items; // de l'arrière-plan (0) au premier plan

    QVariantMap toMap() const;
    static Scene fromMap(const QVariantMap &m);
    int indexOfItem(const QString &itemId) const;
    SceneItem *item(const QString &itemId);
    const SceneItem *item(const QString &itemId) const;
};

// Transitions entre scènes.
struct TransitionSpec
{
    QString type = QStringLiteral("fade"); // cut, fade, fade_color, slide, swipe, wipe, zoom, blur
    int durationMs = 300;
    QColor color = Qt::black;               // fondu vers une couleur
    QString direction = QStringLiteral("left"); // left, right, up, down
    double softness = 0.15;                 // balayage : largeur du bord adouci

    QVariantMap toMap() const;
    static TransitionSpec fromMap(const QVariantMap &m);
};

struct TransitionType
{
    QString id;
    QString label;
    bool hasDirection = false;
    bool hasColor = false;
};
QList<TransitionType> transitionTypes();

// Fond de la transition entre deux images de même taille, avec p ∈ [0, 1].
QImage blendTransition(const QImage &from, const QImage &to, const TransitionSpec &spec, double p);

} // namespace mt::studio
