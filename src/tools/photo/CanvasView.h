#pragma once

#include <QPointer>
#include <QTimer>
#include <QWidget>

namespace mt::photo {

class Editor;

// Zone de travail : affiche le document (zoom, défilement, damier de transparence),
// la sélection animée et les repères des outils, et transmet la souris à l'éditeur.
class CanvasView : public QWidget
{
    Q_OBJECT
public:
    explicit CanvasView(QWidget *parent = nullptr);
    void setEditor(Editor *editor);
    Editor *editor() const { return m_editor; }

    double zoom() const { return m_zoom; }
    void setZoom(double zoom, const QPointF &anchor = QPointF(-1, -1));
    void zoomIn();
    void zoomOut();
    void fitToView();
    void actualSize();
    void setShowGrid(bool on);
    bool showGrid() const { return m_grid; }
    void setShowPixelGrid(bool on);
    QPointF toCanvas(const QPointF &widgetPos) const;
    QPointF toWidget(const QPointF &canvasPos) const;

signals:
    void zoomChanged(double zoom);
    void cursorMoved(const QPointF &canvasPos, bool inside);
    void filesDropped(const QStringList &files);

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void enterEvent(QEnterEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    bool focusNextPrevChild(bool) override { return false; }

private:
    QPointer<Editor> m_editor;
    double m_zoom = 1.0;
    QPointF m_offset;          // position du coin du document dans le widget
    bool m_fitPending = true;
    bool m_panning = false;
    bool m_spaceDown = false;
    QPointF m_panStart, m_offsetStart;
    QPointF m_mouse;
    bool m_mouseInside = false;
    int m_antsPhase = 0;
    QTimer m_ants;
    bool m_grid = false;
    bool m_pixelGrid = true;
    QPixmap m_checker;

    double handleRadius() const { return 6.0 / m_zoom; }
    void clampOffset();
    void updateCursor();
    bool isPanTool() const;
    void drawOverlay(QPainter &p);
    void drawHandles(QPainter &p, const QPolygonF &quad, bool rotate);
};

} // namespace mt::photo
