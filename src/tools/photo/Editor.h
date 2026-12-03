#pragma once

#include "tools/photo/Compositor.h"
#include "tools/photo/Document.h"
#include "tools/photo/Selection.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPolygonF>

#include <vector>

namespace mt::photo {

enum class ToolKind {
    Move, MarqueeRect, MarqueeEllipse, Lasso, PolyLasso, MagicWand, Crop, Eyedropper,
    Brush, Pencil, Eraser, CloneStamp, Healing, Dodge, Burn, Sponge, Blur, Sharpen, Smudge,
    Bucket, Gradient, Text, Shape, Hand, Zoom, Count
};

struct ToolInfo
{
    ToolKind kind;
    QString icon;
    QString name;
    QString shortcut;
};
QVector<ToolInfo> toolInfos();
ToolInfo toolInfo(ToolKind kind);

// Réglages des outils, partagés par tous les documents ouverts.
struct ToolSettings
{
    // Pinceaux
    int size = 40;
    int hardness = 80;     // %
    int opacity = 100;     // %
    int flow = 100;        // %
    int spacing = 12;      // % de la taille
    bool squareTip = false;
    int strength = 50;     // doigt, flou, netteté, densité, éponge
    int tonalRange = 1;    // 0 ombres, 1 tons moyens, 2 hautes lumières
    bool spongeSaturate = false;
    bool aligned = true;   // tampon / correcteur
    bool sampleMerged = false;
    // Sélection
    int feather = 0;
    bool antialias = true;
    int selectionMode = 0; // sel::Mode
    int marqueeStyle = 0;  // 0 normal, 1 proportions fixes, 2 taille fixe
    int fixedW = 16, fixedH = 9;
    int tolerance = 32;
    bool contiguous = true;
    // Dégradé
    int gradientKind = 0;  // GradientKind
    int gradientPreset = 0; // 0 PP→AP, 1 PP→transparent, 2 noir→blanc, 3 spectre, 4 AP→PP
    bool gradientReverse = false;
    bool gradientDither = true;
    // Texte
    QString fontFamily;
    int fontSize = 72;
    bool bold = false;
    bool italic = false;
    int textAlign = 0;
    // Formes
    int shapeKind = 0;     // ShapeKind
    bool shapeFill = true;
    bool shapeStroke = false;
    int strokeWidth = 4;
    int cornerRadius = 24;
    int sides = 5;
    // Recadrage
    int cropRatio = 0;     // 0 libre, 1 original, 2 1:1, 3 4:3, 4 3:2, 5 16:9, 6 9:16, 7 4:5
    // Déplacement
    bool autoSelect = false;
    // Pipette
    int sampleSize = 1;    // 1, 3, 5, 11

    void load();
    void save() const;
};

// État partagé entre les documents : outil courant, couleurs, réglages.
class Workspace : public QObject
{
    Q_OBJECT
public:
    explicit Workspace(QObject *parent = nullptr);
    ToolKind tool() const { return m_tool; }
    void setTool(ToolKind t);
    QColor foreground() const { return m_fg; }
    QColor background() const { return m_bg; }
    void setForeground(const QColor &c);
    void setBackground(const QColor &c);
    void swapColors();
    void resetColors();
    ToolSettings &settings() { return m_settings; }
    const ToolSettings &settings() const { return m_settings; }
    void settingsEdited();
    QVector<QColor> recentColors() const { return m_recent; }
    void addRecent(const QColor &c);

signals:
    void toolChanged(mt::photo::ToolKind tool);
    void colorsChanged();
    void settingsChanged();

private:
    ToolKind m_tool = ToolKind::Brush;
    QColor m_fg = Qt::black, m_bg = Qt::white;
    ToolSettings m_settings;
    QVector<QColor> m_recent;
};

// Superpositions dessinées par le canevas pendant l'utilisation d'un outil.
struct Overlay
{
    QRectF marquee;
    bool marqueeEllipse = false;
    QPolygonF lasso;
    bool lassoOpen = false;
    QPointF lassoCursor;
    QLineF gradient;
    bool gradientActive = false;
    QRectF crop;
    bool cropActive = false;
    // Transformation : boîte d'origine, centre, échelles et angle courants.
    bool transformActive = false;
    QPolygonF transformQuad;
    QPointF cloneSource;
    bool cloneSourceSet = false;
    QRectF shapePreview;
};

// Un document ouvert : modèle, historique, rendu et logique des outils.
class Editor : public QObject
{
    Q_OBJECT
public:
    Editor(const Document &doc, Workspace *workspace, QObject *parent = nullptr);
    ~Editor() override;

    Document &doc() { return m_doc; }
    const Document &doc() const { return m_doc; }
    Workspace *workspace() const { return m_ws; }
    QString filePath() const { return m_path; }
    void setFilePath(const QString &path);
    QString displayName() const;
    bool isModified() const { return m_savedIndex != m_index; }
    void markSaved() { m_savedIndex = m_index; emit historyChanged(); }

    // Rendu
    const QImage &composite() const { return m_composite; }
    void refresh(const QRect &dirty = {});
    QImage thumbnail(const Layer &layer, int size);
    const QVector<QLineF> &selectionOutline() const { return m_outline; }
    const Overlay &overlay() const { return m_overlay; }
    QImage mergedImage() { return m_compositor.render(m_doc); }

    // Historique
    struct State
    {
        QString name;
        Document doc;
    };
    const QVector<State> &history() const { return m_history; }
    int historyIndex() const { return m_index; }
    // Enregistre l'état courant. « coalesce » regroupe les réglages continus (curseurs).
    void commit(const QString &name, const QString &coalesce = {});
    void revert(); // annule les modifications non enregistrées
    bool canUndo() const { return m_index > 0; }
    bool canRedo() const { return m_index + 1 < m_history.size(); }
    void undo();
    void redo();
    void jumpTo(int index);

    // Calque actif
    Layer *active() { return m_doc.active(); }
    void setActive(const QString &id);
    bool editingMask() const { return m_editMask; }
    void setEditingMask(bool on);

    // Calques
    void newLayer();
    void newGroup();
    void groupActive();
    void ungroup();
    void duplicateLayer();
    void deleteLayer();
    void layerViaCopy(bool cut = false);
    void mergeDown();
    void mergeVisible();
    void flattenImage();
    void rasterizeActive();
    void arrange(int where); // 0 premier plan, 1 avancer, 2 reculer, 3 arrière-plan
    void moveLayer(const QString &id, const QString &parentId, int index);
    void setVisible(const QString &id, bool visible);
    void soloLayer(const QString &id);
    void setLocked(const QString &id, bool locked);
    void setLockAlpha(const QString &id, bool locked);
    void setOpacity(double v);
    void setFillOpacity(double v);
    void setBlend(BlendMode mode);
    void toggleClipping();
    void rename(const QString &id, const QString &name);
    void setTag(const QString &id, const QColor &c);
    void setStyle(const QString &id, const LayerStyle &style, bool commitNow = true);
    void copyStyle();
    void pasteStyle();
    void clearStyle();
    bool hasCopiedStyle() const { return m_styleClipboardValid; }
    void addAdjustmentLayer(const QString &kind);
    void addFillLayer(FillKind kind);
    void addTextLayer(const QPointF &pos, const QString &text = {});
    void addImageLayer(const QImage &image, const QString &name, const QPoint &pos = {QPoint(-1, -1)});
    void setText(const QString &id, const TextData &t, const QString &coalesce = {});
    void setShape(const QString &id, const ShapeData &s, const QString &coalesce = {});
    void setFill(const QString &id, const FillData &f, const QString &coalesce = {});
    void setAdjustment(const QString &id, const Adjustment &a, const QString &coalesce = {});

    // Masques
    void addMask(int mode); // 0 tout afficher, 1 tout masquer, 2 depuis la sélection
    void deleteMask();
    void applyMask();
    void toggleMaskEnabled();
    void invertMask();

    // Sélection
    void setSelection(const QImage &mask, const QString &name);
    void selectAll();
    void deselect();
    void reselect();
    void invertSelection();
    void modifySelection(int op, double amount); // 0 contour progressif, 1 dilater, 2 contracter, 3 cadre, 4 lisser
    void selectLayerAlpha(const QString &id, sel::Mode mode = sel::Mode::Replace);
    void colorRangeSelect(const QColor &color, int tolerance);

    // Édition
    void copy(bool merged = false);
    void cut();
    void paste(bool inPlace = true);
    void clearSelected();
    void fillSelected(const QColor &color, double opacity = 1.0, BlendMode mode = BlendMode::Normal);
    void strokeSelected(const QColor &color, double width, int position);

    // Image
    void resizeImage(const QSize &size, bool smooth = true);
    void resizeCanvas(const QSize &size, int anchor, const QColor &fill = Qt::transparent);
    void rotateCanvas(int degrees);
    void flipCanvas(bool horizontal);
    void crop(const QRect &rect);
    void cropToSelection();
    void trim();
    void flipLayer(bool horizontal);
    void rotateLayer(double degrees);
    // 0 gauche, 1 centre H, 2 droite, 3 haut, 4 centre V, 5 bas — par rapport à la sélection ou au canevas.
    void alignActive(int how);

    // Réglages et filtres destructifs sur le calque actif (avec aperçu réversible).
    bool canFilterActive(QString *why = nullptr) const;
    void previewAdjustment(const Adjustment &adj);
    void applyAdjustmentNow(const Adjustment &adj);
    void previewFilter(const QString &key, const QVariantMap &params);
    void applyFilterNow(const QString &key, const QVariantMap &params);
    void cancelPreview();

    // Transformation manuelle (Ctrl+T)
    bool beginTransform();
    void commitTransform();
    void cancelTransform();
    bool transforming() const { return m_tf.active; }

    // Recadrage interactif
    void commitCrop();
    void cancelCrop();

    // Souris / clavier (coordonnées du canevas ; « handle » = rayon de prise des poignées).
    void pointerPress(const QPointF &pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, double handle);
    void pointerMove(const QPointF &pos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double handle);
    void pointerRelease(const QPointF &pos, Qt::MouseButton button, Qt::KeyboardModifiers mods);
    void pointerDoubleClick(const QPointF &pos);
    bool keyPress(int key, Qt::KeyboardModifiers mods);
    void nudge(const QPoint &delta);
    void cancelInteraction();
    // Forme du curseur selon la position (poignées de transformation / recadrage).
    Qt::CursorShape cursorAt(const QPointF &pos, double handle) const;
    QColor sampleColor(const QPointF &pos, bool merged) const;

signals:
    void canvasChanged(const QRect &dirty);
    void layersChanged();
    void historyChanged();
    void selectionChanged();
    void activeChanged();
    void documentResized();
    void overlayChanged();
    void message(const QString &text);
    void textEditRequested();
    void pathChanged();

private:
    // Peinture
    struct Stroke
    {
        bool active = false;
        ToolKind tool = ToolKind::Brush;
        bool mask = false;          // peint dans le masque du calque
        QString layerId;
        QImage orig;                // image (ou masque) au début du tracé
        QImage source;              // tampon / correcteur : image échantillonnée
        QImage blurred, sharpened;  // flou / netteté / correcteur
        QImage blurredSource;
        QImage work;                // image de travail des masques (ARGB gris)
        std::vector<float> alpha;   // couverture accumulée du tracé
        QPoint origin;              // position de l'image dans le canevas
        QPointF last;
        double carry = 0;
        QPointF cloneOffset;
        QRect dirty;
        QColor color;
        bool eraseToBackground = false;
    };
    // Déplacement
    struct MoveState
    {
        bool active = false;
        QPointF start;
        QPoint applied;
        bool floating = false;     // pixels sélectionnés détachés
        QImage base, floatImg;     // calque sans la sélection / pixels flottants (coords calque)
        QImage selection;
        bool moved = false;
    };
    // Transformation
    struct TransformState
    {
        bool active = false;
        QString layerId;
        Layer original;
        QRectF box;                // boîte d'origine (canevas)
        QImage pixels;             // contenu d'origine recadré sur la boîte
        QPointF center;
        double sx = 1, sy = 1, angle = 0;
        int drag = -1;             // -1 aucun, 0..7 poignées, 8 déplacement, 9 rotation
        QPointF pressPos;
        QPointF startCenter;
        double startSx = 1, startSy = 1, startAngle = 0;
    };
    struct CropState
    {
        bool active = false;
        QRectF rect;
        int drag = -1;             // -1 nouveau, 0..7 poignées, 8 déplacement
        QPointF pressPos;
        QRectF startRect;
    };

    Document m_doc;
    Workspace *m_ws;
    QString m_path;
    Compositor m_compositor;
    QImage m_composite;
    QVector<QLineF> m_outline;
    QVector<State> m_history;
    int m_index = 0;
    int m_savedIndex = 0;
    QString m_lastCoalesce;
    QElapsedTimer m_coalesceTimer;
    bool m_editMask = false;
    QImage m_lastSelection;
    Overlay m_overlay;
    Stroke m_stroke;
    MoveState m_move;
    TransformState m_tf;
    CropState m_crop;
    QPointF m_press;
    bool m_pressed = false;
    Qt::KeyboardModifiers m_pressMods;
    ToolKind m_pressTool = ToolKind::Brush;
    QPointF m_cloneSource;
    bool m_cloneSourceSet = false;
    bool m_cloneOffsetSet = false;
    QPointF m_cloneOffset;
    QString m_shapeLayer;
    LayerStyle m_styleClipboard;
    bool m_styleClipboardValid = false;
    bool m_previewing = false;

    void afterStructureChange(const QString &name);
    void insertAboveActive(const Layer &layer);
    void updateOutline();
    QImage selectionOrFull() const;
    Layer *editableLayer(bool allowMask, QString *why = nullptr);
    sel::Mode selectionModeFor(Qt::KeyboardModifiers mods) const;
    void applySelectionShape(const QImage &shape, Qt::KeyboardModifiers mods, const QString &name);
    QImage sampleImage(bool merged) const;

    // Outils
    void beginStroke(const QPointF &pos, Qt::KeyboardModifiers mods);
    void strokeTo(const QPointF &pos);
    void endStroke();
    void dab(const QPointF &center);
    void renderStrokeRect(const QRect &layerRect);
    void smudgeDab(const QPointF &from, const QPointF &to);
    void gradientPreview(const QPointF &a, const QPointF &b);
    void bucketFill(const QPointF &pos);
    void beginMove(const QPointF &pos, Qt::KeyboardModifiers mods);
    void updateMove(const QPointF &pos, Qt::KeyboardModifiers mods);
    void endMove();
    QPolygonF transformQuad() const;
    QTransform currentTransform() const;
    void applyTransformPreview();
    int hitTransform(const QPointF &pos, double handle) const;
    int hitCrop(const QPointF &pos, double handle) const;
    QRectF constrainCrop(const QRectF &r, int handle) const;
    Gradient currentGradient() const;
    void selectLayerAt(const QPointF &pos);
};

} // namespace mt::photo
