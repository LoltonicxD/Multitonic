#pragma once

#include <QColor>
#include <QGradientStops>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVariantMap>
#include <QVector>

// Modèle de l'éditeur photo : un document est une pile de calques (de bas en haut),
// éventuellement imbriqués dans des groupes, plus une sélection en niveaux de gris.
namespace mt::photo {

enum class BlendMode {
    Normal, Dissolve,
    Darken, Multiply, ColorBurn, LinearBurn, DarkerColor,
    Lighten, Screen, ColorDodge, LinearDodge, LighterColor,
    Overlay, SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix,
    Difference, Exclusion, Subtract, Divide,
    Hue, Saturation, Color, Luminosity,
    PassThrough, // groupes uniquement : les enfants se fondent directement dans le fond
    Count
};
QString blendModeName(BlendMode mode);
QString blendModeKey(BlendMode mode);
BlendMode blendModeFromKey(const QString &key);
// Modes proposés dans l'interface (séparateurs = BlendMode::Count).
QVector<BlendMode> blendModeMenu(bool group);

enum class LayerType { Pixel, Text, Shape, Fill, Adjustment, Group };
QString layerTypeKey(LayerType t);
LayerType layerTypeFromKey(const QString &key);

enum class GradientKind { Linear, Radial, Angle, Reflected, Diamond };
QString gradientKindName(GradientKind k);

struct Gradient
{
    GradientKind kind = GradientKind::Linear;
    QGradientStops stops{{0.0, Qt::black}, {1.0, Qt::white}};
    bool reverse = false;
    // Couleur pour une position 0..1 (interpolation linéaire entre les arrêts).
    QColor colorAt(double t) const;
};

// Valeur 0..1 du dégradé au point p, pour un tracé de « from » à « to ».
double gradientParam(GradientKind kind, const QPointF &from, const QPointF &to, const QPointF &p);
// Remplit « image » (ARGB32 prémultiplié) avec le dégradé.
void renderGradient(QImage &image, const Gradient &g, const QPointF &from, const QPointF &to,
                    const QPoint &imageOffset = {});

struct TextData
{
    QString text = QStringLiteral("Texte");
    QString family = QStringLiteral("Sans Serif");
    double size = 72;          // pixels
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikeout = false;
    bool allCaps = false;
    QColor color = Qt::black;
    int align = 0;             // 0 gauche, 1 centre, 2 droite
    double letterSpacing = 0;  // pixels
    double lineHeight = 1.2;   // multiple de la taille
    QPointF pos;               // coin haut-gauche du bloc
    double boxWidth = 0;       // 0 = texte libre, sinon largeur de paragraphe
    double rotation = 0;       // degrés
    bool antialias = true;
};

enum class ShapeKind { Rectangle, RoundedRect, Ellipse, Line, Polygon, Star, Arrow, Heart };
QString shapeKindName(ShapeKind k);

struct ShapeData
{
    ShapeKind kind = ShapeKind::Rectangle;
    QRectF rect;               // boîte englobante (Ligne / Flèche : du coin haut-gauche au bas-droit)
    double radius = 24;        // rectangle arrondi
    int sides = 5;             // polygone / étoile
    double innerRatio = 0.5;   // étoile
    double rotation = 0;
    bool fill = true;
    QColor fillColor = QColor(0x8B, 0x5C, 0xF6);
    bool stroke = false;
    QColor strokeColor = Qt::black;
    double strokeWidth = 4;
    int dash = 0;              // 0 plein, 1 tirets, 2 pointillés
};

enum class FillKind { Solid, Gradient, Pattern };

struct FillData
{
    FillKind kind = FillKind::Solid;
    QColor color = Qt::white;
    Gradient gradient;
    double angle = 90;         // degrés (dégradé)
    double scale = 100;        // %
    QColor color2 = QColor(0xCC, 0xCC, 0xCC); // motif : damier
    int patternSize = 32;
};

// Effets (styles de calque), dans l'ordre d'affichage du dialogue.
enum class Effect { DropShadow, InnerShadow, OuterGlow, InnerGlow, Bevel, Satin, ColorOverlay, GradientOverlay, Stroke, Count };
QString effectName(Effect e);
QString effectKey(Effect e);

struct LayerStyle
{
    bool on[int(Effect::Count)] = {};
    QVariantMap params[int(Effect::Count)];
    bool any() const;
    bool operator==(const LayerStyle &o) const;
};

struct Adjustment
{
    QString kind;             // clé (voir Adjustments.h)
    QVariantMap params;
};

struct Layer
{
    QString id;
    QString name;
    LayerType type = LayerType::Pixel;
    bool visible = true;
    bool locked = false;       // verrouillage total
    bool lockAlpha = false;    // transparence verrouillée
    bool lockPosition = false;
    double opacity = 1.0;      // opacité du calque (contenu + effets)
    double fillOpacity = 1.0;  // opacité du fond (contenu seul)
    BlendMode blend = BlendMode::Normal;
    bool clipped = false;      // masque d'écrêtage sur le calque du dessous
    QColor tag;                // couleur d'étiquette dans le panneau (invalide = aucune)

    // Calque de pixels : image ARGB32 prémultipliée posée en « offset » dans le canevas.
    QImage image;
    QPoint offset;

    // Masque de fusion (niveaux de gris, taille du canevas) ; nul = pas de masque.
    QImage mask;
    bool maskEnabled = true;

    TextData text;
    ShapeData shape;
    FillData fill;
    Adjustment adjustment;
    LayerStyle style;

    QVector<Layer> children;   // groupes (de bas en haut)
    bool expanded = true;

    bool isGroup() const { return type == LayerType::Group; }
    bool hasMask() const { return !mask.isNull(); }
    bool isVector() const { return type == LayerType::Text || type == LayerType::Shape || type == LayerType::Fill; }
};

struct Document
{
    QSize size{1920, 1080};
    double dpi = 72;
    QVector<Layer> layers;     // de bas en haut
    QImage selection;          // Grayscale8 ; nulle = pas de sélection (tout est actif)
    QString activeId;
    QString guideNote;         // réservé

    bool hasSelection() const { return !selection.isNull(); }
    QRect rect() const { return QRect(QPoint(0, 0), size); }

    Layer *find(const QString &id);
    const Layer *find(const QString &id) const;
    Layer *active() { return find(activeId); }
    const Layer *active() const { return find(activeId); }
    // Liste qui contient le calque, et sa position dans cette liste.
    QVector<Layer> *containerOf(const QString &id, int *index = nullptr, Layer **parent = nullptr);
    Layer *parentOf(const QString &id);
    // Tous les calques, à plat, de bas en haut (groupes avant leurs enfants).
    QVector<const Layer *> flatten() const;
    int layerCount() const;
    bool contains(const QString &id) const { return find(id) != nullptr; }
    QString uniqueName(const QString &base) const;
};

QString newLayerId();
QImage blankLayerImage(const QSize &size, const QColor &fill = Qt::transparent);
Layer makePixelLayer(const QString &name, const QSize &size, const QColor &fill = Qt::transparent);
Document makeDocument(const QSize &size, const QColor &background);
Document documentFromImage(const QImage &image, const QString &layerName);

// Contenu du calque rendu dans un image de la taille du canevas (ARGB32 prémultiplié).
// Calques de pixels : l'image placée à sa position ; texte/forme/remplissage : rendus.
QImage renderLayerContent(const Layer &layer, const QSize &canvas);
// Rectangle (canevas) couvert par le contenu du calque.
QRectF layerBounds(const Layer &layer, const QSize &canvas);
QPainterPath shapePath(const ShapeData &shape);
QRectF textBounds(const TextData &text);

// Traduit tout le contenu du calque (pixels, masque, position vectorielle).
void translateLayer(Layer &layer, const QPoint &delta, bool withMask = true);
// Agrandit l'image d'un calque de pixels pour couvrir au moins « area ».
void ensureCovers(Layer &layer, const QRect &area);
// Calque vectoriel → calque de pixels.
void rasterize(Layer &layer, const QSize &canvas);

} // namespace mt::photo
