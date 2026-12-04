#pragma once

#include <QImage>
#include <QWidget>

namespace mt {

// Aperçu du détourage : damier de transparence, zoom, comparaison avant / après
// et pinceau de retouche (garder / effacer).
class MaskCanvas : public QWidget
{
    Q_OBJECT
public:
    enum class Tool { None, Keep, Erase };

    explicit MaskCanvas(QWidget *parent = nullptr);

    void setOriginal(const QImage &image);
    void setResult(const QImage &image);
    void setPlaceholder(const QString &text);
    void setCompare(bool on);
    void setTool(Tool t);
    void setBrushSize(int pixels) { m_brush = pixels; update(); }
    int brushSize() const { return m_brush; }
    void fit();

signals:
    void strokeStarted();
    // Segment de pinceau en coordonnées de l'image d'aperçu.
    void stroke(const QPointF &from, const QPointF &to, double radius, bool keep);
    void strokeFinished();
    void filesDropped(const QStringList &files);

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QRectF imageRect() const;
    QPointF toImage(const QPointF &widgetPos) const;

    QImage m_original;
    QImage m_result;
    QString m_placeholder;
    bool m_compare = false;
    double m_split = 0.5;
    bool m_draggingSplit = false;
    Tool m_tool = Tool::None;
    int m_brush = 40;          // diamètre à l'écran (px)
    double m_zoom = 1.0;       // 1 = ajusté à la fenêtre
    QPointF m_pan;
    bool m_panning = false;
    bool m_painting = false;
    QPointF m_lastPos;
    QPointF m_cursor{-1, -1};
};

} // namespace mt
