#pragma once

#include <QGraphicsView>

namespace mt::schema {

class Scene;

// Vue du schéma : zoom à la molette (Ctrl) vers le curseur, déplacement au bouton du milieu ou
// avec Espace, lasso de sélection, dépôt des éléments glissés depuis la bibliothèque.
class View : public QGraphicsView
{
    Q_OBJECT
public:
    explicit View(Scene *scene, QWidget *parent = nullptr);

    double zoom() const;
    void setZoom(double z, const QPointF *anchorScene = nullptr);
    void zoomBy(double factor);
    void fitAll();
    QPointF centerScene() const;

signals:
    void zoomChanged(double zoom);

protected:
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    Scene *m_scene;
    bool m_panning = false;
    bool m_space = false;
    QPoint m_lastPan;
};

} // namespace mt::schema
