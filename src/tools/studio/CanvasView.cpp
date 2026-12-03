#include "tools/studio/CanvasView.h"

#include "core/Theme.h"
#include "tools/studio/StudioModel.h"

#include <QGuiApplication>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QUrl>

#include <cmath>

namespace mt::studio {

namespace {

QPointF handleLocal(int i, const QSizeF &b)
{
    switch (i) {
    case 0: return {0, 0};
    case 1: return {b.width() / 2, 0};
    case 2: return {b.width(), 0};
    case 3: return {b.width(), b.height() / 2};
    case 4: return {b.width(), b.height()};
    case 5: return {b.width() / 2, b.height()};
    case 6: return {0, b.height()};
    default: return {0, b.height() / 2};
    }
}

bool affectsX(int h)
{
    return h != 1 && h != 5;
}

bool affectsY(int h)
{
    return h != 3 && h != 7;
}

} // namespace

CanvasView::CanvasView(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    setAcceptDrops(false);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void CanvasView::setImage(const QImage &image)
{
    m_image = image;
    update();
}

void CanvasView::setCanvasSize(const QSize &size)
{
    m_canvas = size;
    update();
}

void CanvasView::setEditable(StudioModel *model, bool editable)
{
    m_model = model;
    m_editable = editable;
    setAcceptDrops(editable);
    setCursor(Qt::ArrowCursor);
    update();
}

void CanvasView::setLabel(const QString &label, const QColor &color)
{
    m_label = label;
    m_labelColor = color;
    update();
}

void CanvasView::setSnapping(bool on, int distance)
{
    m_snapping = on;
    m_snapDistance = distance;
}

void CanvasView::setSafeAreas(bool on)
{
    m_safeAreas = on;
    update();
}

void CanvasView::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    update();
}

QRectF CanvasView::imageRect() const
{
    const QSizeF avail = QSizeF(size()) - QSizeF(16, 16);
    QSizeF s = QSizeF(m_canvas).scaled(avail, Qt::KeepAspectRatio);
    if (s.isEmpty())
        s = QSizeF(1, 1);
    return QRectF(QPointF((width() - s.width()) / 2, (height() - s.height()) / 2), s);
}

double CanvasView::scale() const
{
    return imageRect().width() / qMax(1, m_canvas.width());
}

QPointF CanvasView::toCanvas(const QPointF &p) const
{
    const QRectF r = imageRect();
    return (p - r.topLeft()) / scale();
}

QPointF CanvasView::toWidget(const QPointF &p) const
{
    return imageRect().topLeft() + p * scale();
}

bool CanvasView::selectedGeometry(ItemGeometry *g, SceneItem *out) const
{
    if (!m_model || !m_editable)
        return false;
    const SceneItem *it = m_model->item(m_model->editingScene(), m_model->selectedItem());
    if (!it || !it->visible)
        return false;
    const QSize s = m_model->itemSourceSize(*it);
    if (!s.isValid())
        return false;
    *g = computeGeometry(it->transform, s);
    if (out)
        *out = *it;
    return true;
}

QPolygonF CanvasView::handlePoints(const ItemGeometry &g) const
{
    QPolygonF pts;
    for (int i = 0; i < 8; ++i)
        pts << toWidget(g.toCanvas.map(handleLocal(i, g.box)));
    return pts;
}

int CanvasView::handleAt(const QPointF &pos) const
{
    ItemGeometry g;
    SceneItem it;
    if (!selectedGeometry(&g, &it) || it.locked)
        return -1;
    const QPolygonF pts = handlePoints(g);
    for (int i = 0; i < pts.size(); ++i)
        if (QLineF(pts.at(i), pos).length() <= 8)
            return i;
    return -1;
}

QString CanvasView::itemAt(const QPointF &pos) const
{
    if (!m_model)
        return {};
    const Scene *sc = m_model->scene(m_model->editingScene());
    if (!sc)
        return {};
    const QPointF c = toCanvas(pos);
    for (int i = sc->items.size() - 1; i >= 0; --i) {
        const SceneItem &it = sc->items.at(i);
        if (!it.visible)
            continue;
        const QSize s = m_model->itemSourceSize(it);
        if (!s.isValid())
            continue;
        const ItemGeometry g = computeGeometry(it.transform, s);
        if (g.canvasPolygon().containsPoint(c, Qt::OddEvenFill))
            return it.id;
    }
    return {};
}

QPointF CanvasView::snap(const QPointF &pos, const QSizeF &box, bool *sx, bool *sy) const
{
    *sx = *sy = false;
    if (!m_snapping || (QGuiApplication::keyboardModifiers() & Qt::ControlModifier))
        return pos;
    const double d = m_snapDistance / qMax(0.01, scale());
    QPointF out = pos;
    const double xs[] = {0, m_canvas.width() - box.width(), (m_canvas.width() - box.width()) / 2};
    const double ys[] = {0, m_canvas.height() - box.height(), (m_canvas.height() - box.height()) / 2};
    for (double x : xs)
        if (!*sx && std::fabs(pos.x() - x) < d) {
            out.setX(x);
            *sx = true;
        }
    for (double y : ys)
        if (!*sy && std::fabs(pos.y() - y) < d) {
            out.setY(y);
            *sy = true;
        }
    return out;
}

void CanvasView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x0b, 0x0c, 0x11));
    const QRectF r = imageRect();
    if (!m_image.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(r, m_image);
    } else {
        p.fillRect(r, Qt::black);
    }
    if (!m_placeholder.isEmpty()) {
        p.setPen(QColor(255, 255, 255, 120));
        p.drawText(r.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
    }
    if (m_safeAreas) {
        p.setPen(QPen(QColor(255, 255, 255, 70), 1, Qt::DashLine));
        auto inset = [&](double k) {
            return QRectF(r.x() + r.width() * k, r.y() + r.height() * k, r.width() * (1 - 2 * k), r.height() * (1 - 2 * k));
        };
        p.drawRect(inset(0.05)); // zone d'action
        p.drawRect(inset(0.1));  // zone de titre
        p.drawLine(QPointF(r.center().x() - 10, r.center().y()), QPointF(r.center().x() + 10, r.center().y()));
        p.drawLine(QPointF(r.center().x(), r.center().y() - 10), QPointF(r.center().x(), r.center().y() + 10));
    }

    if (m_editable && m_model) {
        p.setRenderHint(QPainter::Antialiasing);
        const Scene *sc = m_model->scene(m_model->editingScene());
        if (sc) {
            for (const SceneItem &it : sc->items) {
                if (!it.visible || (it.id != m_hoverItem && it.id != m_model->selectedItem()))
                    continue;
                const QSize s = m_model->itemSourceSize(it);
                if (!s.isValid())
                    continue;
                const ItemGeometry g = computeGeometry(it.transform, s);
                QPolygonF poly;
                for (const QPointF &pt : g.canvasPolygon())
                    poly << toWidget(pt);
                const bool selected = it.id == m_model->selectedItem();
                QPen pen(selected ? theme::accent : QColor(255, 255, 255, 140), selected ? 2 : 1,
                         it.locked ? Qt::DashLine : Qt::SolidLine);
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawPolygon(poly);
                if (selected && !it.locked) {
                    p.setBrush(Qt::white);
                    p.setPen(QPen(theme::accent, 1.5));
                    for (const QPointF &h : handlePoints(g))
                        p.drawRect(QRectF(h - QPointF(4, 4), QSizeF(8, 8)));
                }
            }
        }
        p.setPen(QPen(theme::accentAlt, 1, Qt::DashLine));
        if (!m_guideX.isNull())
            p.drawLine(m_guideX);
        if (!m_guideY.isNull())
            p.drawLine(m_guideY);
    }

    if (!m_label.isEmpty()) {
        QFont f = font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 0.9);
        p.setFont(f);
        const QFontMetrics fm(f);
        const QRect lr(int(r.x()) + 8, int(r.y()) + 8, fm.horizontalAdvance(m_label) + 16, fm.height() + 6);
        p.setPen(Qt::NoPen);
        p.setBrush(m_labelColor.isValid() ? m_labelColor : QColor(0, 0, 0, 150));
        p.setRenderHint(QPainter::Antialiasing);
        p.drawRoundedRect(lr, 6, 6);
        p.setPen(Qt::white);
        p.drawText(lr, Qt::AlignCenter, m_label);
    }
}

void CanvasView::mousePressEvent(QMouseEvent *e)
{
    emit clicked();
    if (!m_editable || !m_model || e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    setFocus();
    const QPointF pos = e->position();
    m_pressCanvas = toCanvas(pos);
    const int h = handleAt(pos);
    const QString scene = m_model->editingScene();
    if (h >= 0) {
        ItemGeometry g;
        SceneItem it;
        selectedGeometry(&g, &it);
        m_drag = Drag::Resize;
        m_handle = h;
        m_dragItem = it.id;
        m_startTransform = it.transform;
        m_startGeometry = g;
        m_startSourceSize = m_model->itemSourceSize(it);
        return;
    }
    // Clic sur l'élément déjà sélectionné : on le garde même s'il est sous un autre.
    QString id = itemAt(pos);
    ItemGeometry sg;
    if (selectedGeometry(&sg, nullptr) && sg.canvasPolygon().containsPoint(m_pressCanvas, Qt::OddEvenFill))
        id = m_model->selectedItem();
    m_model->setSelectedItem(id);
    const SceneItem *it = m_model->item(scene, id);
    if (it && !it->locked) {
        m_drag = Drag::Move;
        m_dragItem = id;
        m_startTransform = it->transform;
        m_startSourceSize = m_model->itemSourceSize(*it);
        m_startGeometry = computeGeometry(it->transform, m_startSourceSize);
    }
    update();
}

void CanvasView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_editable || !m_model)
        return;
    const QPointF pos = e->position();
    if (m_drag == Drag::None) {
        const int h = handleAt(pos);
        if (h >= 0) {
            static const Qt::CursorShape shapes[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
                                                     Qt::SizeHorCursor,   Qt::SizeFDiagCursor, Qt::SizeVerCursor,
                                                     Qt::SizeBDiagCursor, Qt::SizeHorCursor};
            setCursor(shapes[h]);
        } else {
            const QString hover = itemAt(pos);
            setCursor(hover.isEmpty() ? Qt::ArrowCursor : Qt::SizeAllCursor);
            if (hover != m_hoverItem) {
                m_hoverItem = hover;
                update();
            }
        }
        return;
    }
    const QString scene = m_model->editingScene();
    const QPointF c = toCanvas(pos);
    ItemTransform t = m_startTransform;
    m_guideX = m_guideY = QLineF();

    if (m_drag == Drag::Move) {
        QPointF np = m_startTransform.pos + (c - m_pressCanvas);
        bool sx = false, sy = false;
        if (std::fmod(std::fabs(t.rotation), 360.0) < 0.01)
            np = snap(np, m_startGeometry.box, &sx, &sy);
        t.pos = np;
        const QRectF r = imageRect();
        if (sx) {
            const double x = (np.x() == 0) ? 0 : (np.x() + m_startGeometry.box.width() >= m_canvas.width() - 0.5
                                                      ? m_canvas.width()
                                                      : m_canvas.width() / 2.0);
            m_guideX = QLineF(toWidget({x, 0}), QPointF(toWidget({x, 0}).x(), r.bottom()));
        }
        if (sy) {
            const double y = (np.y() == 0) ? 0 : (np.y() + m_startGeometry.box.height() >= m_canvas.height() - 0.5
                                                      ? m_canvas.height()
                                                      : m_canvas.height() / 2.0);
            m_guideY = QLineF(toWidget({0, y}), QPointF(r.right(), toWidget({0, y}).y()));
        }
    } else if (m_drag == Drag::Resize) {
        const ItemGeometry &g0 = m_startGeometry;
        const QPointF local = g0.toCanvas.inverted().map(c);
        const int anchor = (m_handle + 4) % 8;
        const QPointF anchorLocal = handleLocal(anchor, g0.box);
        const QPointF anchorCanvas = g0.toCanvas.map(anchorLocal);
        double w = g0.box.width(), h = g0.box.height();
        if (affectsX(m_handle))
            w = (m_handle >= 2 && m_handle <= 4) ? local.x() : g0.box.width() - local.x();
        if (affectsY(m_handle))
            h = (m_handle >= 4 && m_handle <= 6) ? local.y() : g0.box.height() - local.y();
        w = std::max(2.0, w);
        h = std::max(2.0, h);
        const bool corner = m_handle % 2 == 0;
        // Coins : proportions conservées (Maj pour les libérer), comme dans OBS.
        if (corner && !(e->modifiers() & Qt::ShiftModifier) && g0.box.width() > 0 && g0.box.height() > 0) {
            const double k = std::max(w / g0.box.width(), h / g0.box.height());
            w = g0.box.width() * k;
            h = g0.box.height() * k;
        }
        if (t.boundsType == BoundsType::None) {
            const double cw = std::max(1, g0.sourceRect.width());
            const double ch = std::max(1, g0.sourceRect.height());
            t.scale = QSizeF(w / cw, h / ch);
        } else {
            t.bounds = QSizeF(w, h);
        }
        const ItemGeometry g1 = computeGeometry(t, m_startSourceSize);
        const QPointF c1(g1.box.width() / 2, g1.box.height() / 2);
        QTransform rot;
        rot.rotate(t.rotation);
        const QPointF v = rot.map(handleLocal(anchor, g1.box) - c1);
        t.pos = anchorCanvas - c1 - v;
    }
    m_model->setItemTransform(scene, m_dragItem, t);
    update();
}

void CanvasView::mouseReleaseEvent(QMouseEvent *e)
{
    m_drag = Drag::None;
    m_handle = -1;
    m_guideX = m_guideY = QLineF();
    update();
    QWidget::mouseReleaseEvent(e);
}

void CanvasView::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!m_editable)
        return;
    const QString id = itemAt(e->position());
    if (!id.isEmpty())
        emit itemDoubleClicked(id);
}

void CanvasView::keyPressEvent(QKeyEvent *e)
{
    if (!m_editable || !m_model || m_model->selectedItem().isEmpty()) {
        QWidget::keyPressEvent(e);
        return;
    }
    const QString scene = m_model->editingScene();
    const SceneItem *it = m_model->item(scene, m_model->selectedItem());
    if (!it) {
        QWidget::keyPressEvent(e);
        return;
    }
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    ItemTransform t = it->transform;
    switch (e->key()) {
    case Qt::Key_Left: t.pos.rx() -= step; break;
    case Qt::Key_Right: t.pos.rx() += step; break;
    case Qt::Key_Up: t.pos.ry() -= step; break;
    case Qt::Key_Down: t.pos.ry() += step; break;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        emit deleteRequested(it->id);
        return;
    default:
        QWidget::keyPressEvent(e);
        return;
    }
    if (!it->locked)
        m_model->setItemTransform(scene, it->id, t);
    update();
}

void CanvasView::contextMenuEvent(QContextMenuEvent *e)
{
    if (!m_editable || !m_model)
        return;
    QString id = itemAt(e->pos());
    if (!id.isEmpty())
        m_model->setSelectedItem(id);
    emit contextMenuRequested(id, e->globalPos());
}

void CanvasView::dragEnterEvent(QDragEnterEvent *e)
{
    if (m_editable && e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void CanvasView::dropEvent(QDropEvent *e)
{
    QStringList files;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty())
        emit filesDropped(files);
}

} // namespace mt::studio
