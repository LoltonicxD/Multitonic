#pragma once

#include "tools/studio/Scene.h"

#include <QImage>
#include <QPointer>
#include <QWidget>

namespace mt::studio {

class StudioModel;

// Affiche une image du canevas (aperçu ou programme). En mode édition, montre les cadres des
// éléments et permet de les sélectionner, déplacer, redimensionner, comme dans OBS.
class CanvasView : public QWidget
{
    Q_OBJECT
public:
    explicit CanvasView(QWidget *parent = nullptr);

    void setImage(const QImage &image);
    void setCanvasSize(const QSize &size);
    // Édition des éléments de la scène renvoyée par sceneProvider (vide = pas d'édition).
    void setEditable(StudioModel *model, bool editable);
    void setLabel(const QString &label, const QColor &color = {});
    void setSnapping(bool on, int distance);
    void setSafeAreas(bool on);
    void setPlaceholder(const QString &text);

    QSize sizeHint() const override { return {640, 360}; }
    QSize minimumSizeHint() const override { return {200, 112}; }

signals:
    void itemDoubleClicked(const QString &itemId);
    void contextMenuRequested(const QString &itemId, const QPoint &globalPos);
    void filesDropped(const QStringList &files);
    void deleteRequested(const QString &itemId);
    void clicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    QRectF imageRect() const;
    double scale() const;
    QPointF toCanvas(const QPointF &widgetPos) const;
    QPointF toWidget(const QPointF &canvasPos) const;
    QString itemAt(const QPointF &widgetPos) const;
    int handleAt(const QPointF &widgetPos) const; // -1 aucun ; 0..7 sens horaire depuis le coin haut-gauche
    QPolygonF handlePoints(const ItemGeometry &g) const;
    bool selectedGeometry(ItemGeometry *g, SceneItem *item) const;
    QPointF snap(const QPointF &pos, const QSizeF &box, bool *snappedX, bool *snappedY) const;

    QImage m_image;
    QSize m_canvas{1920, 1080};
    QPointer<StudioModel> m_model;
    bool m_editable = false;
    QString m_label;
    QColor m_labelColor;
    QString m_placeholder;
    bool m_snapping = true;
    int m_snapDistance = 10;
    bool m_safeAreas = false;

    enum class Drag { None, Move, Resize };
    Drag m_drag = Drag::None;
    int m_handle = -1;
    QPointF m_pressCanvas;
    ItemTransform m_startTransform;
    ItemGeometry m_startGeometry;
    QSize m_startSourceSize;
    QString m_dragItem;
    QString m_hoverItem;
    QLineF m_guideX, m_guideY;
};

} // namespace mt::studio
