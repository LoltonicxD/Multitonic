#include "tools/schema/View.h"

#include "tools/schema/Scene.h"

#include <QDragEnterEvent>
#include <QMimeData>
#include <QScrollBar>
#include <QWheelEvent>

#include <cmath>

namespace mt::schema {

View::View(Scene *scene, QWidget *parent) : QGraphicsView(scene, parent), m_scene(scene)
{
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    setDragMode(QGraphicsView::RubberBandDrag);
    setRubberBandSelectionMode(Qt::IntersectsItemShape);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setTransformationAnchor(QGraphicsView::NoAnchor);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setAcceptDrops(true);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    // Grand canevas : on peut toujours déborder du dessin.
    setSceneRect(-20000, -20000, 40000, 40000);
}

double View::zoom() const
{
    return transform().m11();
}

void View::setZoom(double z, const QPointF *anchorScene)
{
    z = qBound(0.08, z, 6.0);
    const QPointF anchor = anchorScene ? *anchorScene : centerScene();
    const QPoint viewAnchor = mapFromScene(anchor);
    setTransform(QTransform::fromScale(z, z));
    // Garde le point d'ancrage sous le curseur.
    const QPointF after = mapToScene(viewAnchor);
    const QPointF d = (after - anchor) * z;
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() - int(std::round(d.x())));
    verticalScrollBar()->setValue(verticalScrollBar()->value() - int(std::round(d.y())));
    emit zoomChanged(z);
}

void View::zoomBy(double factor)
{
    setZoom(zoom() * factor);
}

QPointF View::centerScene() const
{
    return mapToScene(viewport()->rect().center());
}

void View::fitAll()
{
    QRectF r = m_scene->contentRect();
    if (!r.isValid() || r.isEmpty())
        r = QRectF(-400, -300, 800, 600);
    r.adjust(-40, -40, 40, 40);
    const double z = qMin(viewport()->width() / r.width(), viewport()->height() / r.height());
    setTransform(QTransform::fromScale(qBound(0.08, z, 2.0), qBound(0.08, z, 2.0)));
    centerOn(r.center());
    emit zoomChanged(zoom());
}

void View::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        const QPointF anchor = mapToScene(e->position().toPoint());
        const double steps = e->angleDelta().y() / 120.0;
        setZoom(zoom() * std::pow(1.15, steps), &anchor);
        e->accept();
        return;
    }
    QGraphicsView::wheelEvent(e);
}

void View::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton || (m_space && e->button() == Qt::LeftButton)) {
        m_panning = true;
        m_lastPan = e->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        e->accept();
        return;
    }
    QGraphicsView::mousePressEvent(e);
}

void View::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        const QPoint d = e->pos() - m_lastPan;
        m_lastPan = e->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        e->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(e);
}

void View::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_panning && (e->button() == Qt::MiddleButton || e->button() == Qt::LeftButton)) {
        m_panning = false;
        viewport()->setCursor(m_space ? Qt::OpenHandCursor : Qt::ArrowCursor);
        e->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(e);
}

void View::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_space = true;
        viewport()->setCursor(Qt::OpenHandCursor);
        return;
    }
    QGraphicsView::keyPressEvent(e);
}

void View::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_space = false;
        viewport()->setCursor(Qt::ArrowCursor);
        return;
    }
    QGraphicsView::keyReleaseEvent(e);
}

void View::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(QString::fromLatin1(Scene::kTemplateMime)))
        e->acceptProposedAction();
    else
        QGraphicsView::dragEnterEvent(e);
}

void View::dragMoveEvent(QDragMoveEvent *e)
{
    if (e->mimeData()->hasFormat(QString::fromLatin1(Scene::kTemplateMime)))
        e->acceptProposedAction();
    else
        QGraphicsView::dragMoveEvent(e);
}

void View::dropEvent(QDropEvent *e)
{
    if (e->mimeData()->hasFormat(QString::fromLatin1(Scene::kTemplateMime))) {
        const QString id = QString::fromUtf8(e->mimeData()->data(QString::fromLatin1(Scene::kTemplateMime)));
        m_scene->addFromTemplate(id, mapToScene(e->position().toPoint()));
        e->acceptProposedAction();
        setFocus();
        return;
    }
    QGraphicsView::dropEvent(e);
}

} // namespace mt::schema
