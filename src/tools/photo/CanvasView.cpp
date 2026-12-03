#include "tools/photo/CanvasView.h"

#include "core/Theme.h"
#include "tools/photo/Editor.h"
#include "tools/photo/ProjectFile.h"

#include <QDragEnterEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::photo {

namespace {

const double kZoomSteps[] = {0.02, 0.03, 0.05, 0.0833, 0.125, 0.1667, 0.25, 0.3333, 0.5, 0.6667, 1, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};

bool isBrushTool(ToolKind t)
{
    switch (t) {
    case ToolKind::Brush: case ToolKind::Pencil: case ToolKind::Eraser: case ToolKind::CloneStamp: case ToolKind::Healing:
    case ToolKind::Dodge: case ToolKind::Burn: case ToolKind::Sponge: case ToolKind::Blur: case ToolKind::Sharpen:
    case ToolKind::Smudge:
        return true;
    default:
        return false;
    }
}

} // namespace

CanvasView::CanvasView(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(200, 200);
    m_checker = QPixmap(16, 16);
    {
        QPainter p(&m_checker);
        p.fillRect(0, 0, 16, 16, QColor(0xFF, 0xFF, 0xFF));
        p.fillRect(0, 0, 8, 8, QColor(0xD9, 0xD9, 0xD9));
        p.fillRect(8, 8, 8, 8, QColor(0xD9, 0xD9, 0xD9));
    }
    m_ants.setInterval(140);
    connect(&m_ants, &QTimer::timeout, this, [this] {
        m_antsPhase = (m_antsPhase + 1) % 8;
        if (m_editor && !m_editor->selectionOutline().isEmpty())
            update();
    });
    m_ants.start();
}

void CanvasView::setEditor(Editor *editor)
{
    if (m_editor == editor)
        return;
    if (m_editor)
        disconnect(m_editor, nullptr, this, nullptr);
    if (m_editor && m_editor->workspace())
        disconnect(m_editor->workspace(), nullptr, this, nullptr);
    m_editor = editor;
    if (editor) {
        connect(editor, &Editor::canvasChanged, this, [this](const QRect &r) {
            const QRectF w(toWidget(r.topLeft()), toWidget(r.bottomRight() + QPoint(1, 1)));
            update(w.toAlignedRect().adjusted(-2, -2, 2, 2));
        });
        connect(editor, &Editor::overlayChanged, this, qOverload<>(&QWidget::update));
        connect(editor, &Editor::selectionChanged, this, qOverload<>(&QWidget::update));
        connect(editor, &Editor::activeChanged, this, qOverload<>(&QWidget::update));
        connect(editor, &Editor::layersChanged, this, qOverload<>(&QWidget::update));
        connect(editor, &Editor::documentResized, this, [this] { fitToView(); });
        connect(editor->workspace(), &Workspace::toolChanged, this, [this] {
            updateCursor();
            update();
        });
        connect(editor->workspace(), &Workspace::settingsChanged, this, qOverload<>(&QWidget::update));
        const QVariant z = editor->property("viewZoom");
        if (z.isValid()) {
            m_zoom = z.toDouble();
            m_offset = editor->property("viewOffset").toPointF();
            m_fitPending = false;
        } else {
            m_fitPending = true;
            if (width() > 0)
                fitToView();
        }
    }
    updateCursor();
    update();
}

QPointF CanvasView::toCanvas(const QPointF &p) const
{
    return (p - m_offset) / m_zoom;
}

QPointF CanvasView::toWidget(const QPointF &p) const
{
    return p * m_zoom + m_offset;
}

void CanvasView::setZoom(double zoom, const QPointF &anchorIn)
{
    zoom = std::clamp(zoom, 0.01, 64.0);
    const QPointF anchor = anchorIn.x() < 0 ? QPointF(width() / 2.0, height() / 2.0) : anchorIn;
    const QPointF c = toCanvas(anchor);
    m_zoom = zoom;
    m_offset = anchor - c * m_zoom;
    clampOffset();
    if (m_editor) {
        m_editor->setProperty("viewZoom", m_zoom);
        m_editor->setProperty("viewOffset", m_offset);
    }
    emit zoomChanged(m_zoom);
    update();
}

void CanvasView::zoomIn()
{
    for (double s : kZoomSteps)
        if (s > m_zoom * 1.01) {
            setZoom(s);
            return;
        }
}

void CanvasView::zoomOut()
{
    for (int i = int(std::size(kZoomSteps)) - 1; i >= 0; --i)
        if (kZoomSteps[i] < m_zoom * 0.99) {
            setZoom(kZoomSteps[i]);
            return;
        }
}

void CanvasView::fitToView()
{
    if (!m_editor || width() < 10 || height() < 10) {
        m_fitPending = true;
        return;
    }
    m_fitPending = false;
    const QSize s = m_editor->doc().size;
    const double z = std::min({(width() - 40.0) / s.width(), (height() - 40.0) / s.height(), 1.0});
    m_zoom = std::max(0.01, z);
    m_offset = QPointF((width() - s.width() * m_zoom) / 2, (height() - s.height() * m_zoom) / 2);
    m_editor->setProperty("viewZoom", m_zoom);
    m_editor->setProperty("viewOffset", m_offset);
    emit zoomChanged(m_zoom);
    update();
}

void CanvasView::actualSize()
{
    setZoom(1.0);
    if (m_editor) {
        const QSize s = m_editor->doc().size;
        m_offset = QPointF((width() - s.width()) / 2.0, (height() - s.height()) / 2.0);
        clampOffset();
        update();
    }
}

void CanvasView::setShowGrid(bool on)
{
    m_grid = on;
    update();
}

void CanvasView::setShowPixelGrid(bool on)
{
    m_pixelGrid = on;
    update();
}

void CanvasView::clampOffset()
{
    if (!m_editor)
        return;
    const QSizeF s = QSizeF(m_editor->doc().size) * m_zoom;
    const double margin = 60;
    // Le document ne peut pas sortir complètement de la vue.
    m_offset.setX(std::clamp(m_offset.x(), margin - s.width(), width() - margin));
    m_offset.setY(std::clamp(m_offset.y(), margin - s.height(), height() - margin));
}

void CanvasView::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    if (m_fitPending)
        fitToView();
    else
        clampOffset();
}

bool CanvasView::isPanTool() const
{
    return m_spaceDown || (m_editor && m_editor->workspace()->tool() == ToolKind::Hand);
}

void CanvasView::updateCursor()
{
    if (!m_editor) {
        unsetCursor();
        return;
    }
    if (m_panning) {
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (isPanTool()) {
        setCursor(Qt::OpenHandCursor);
        return;
    }
    const Qt::CursorShape special = m_editor->cursorAt(toCanvas(m_mouse), handleRadius());
    if (special != Qt::BitmapCursor) {
        setCursor(special);
        return;
    }
    const ToolKind t = m_editor->workspace()->tool();
    if (isBrushTool(t)) {
        const double r = m_editor->workspace()->settings().size * m_zoom / 2;
        setCursor(r >= 3 ? Qt::BlankCursor : Qt::CrossCursor);
        return;
    }
    switch (t) {
    case ToolKind::Move: setCursor(Qt::SizeAllCursor); break;
    case ToolKind::Text: setCursor(Qt::IBeamCursor); break;
    case ToolKind::Zoom: setCursor(Qt::PointingHandCursor); break;
    case ToolKind::Eyedropper: setCursor(Qt::CrossCursor); break;
    default: setCursor(Qt::CrossCursor); break;
    }
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

void CanvasView::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    QColor bg = theme::background;
    bg = theme::isDark() ? bg.darker(115) : bg.darker(108);
    p.fillRect(e->rect(), bg);
    if (!m_editor)
        return;
    const QImage &img = m_editor->composite();
    const QSize s = m_editor->doc().size;
    const QRectF canvasRect(m_offset, QSizeF(s) * m_zoom);
    // Ombre portée du document.
    p.fillRect(canvasRect.translated(0, 3).adjusted(-1, -1, 1, 1), QColor(0, 0, 0, 60));
    p.save();
    p.setClipRect(canvasRect.intersected(QRectF(e->rect())));
    p.setBrushOrigin(m_offset);
    p.fillRect(canvasRect, QBrush(m_checker));
    // Partie visible uniquement.
    const QRectF visible = canvasRect.intersected(QRectF(e->rect()).adjusted(-2, -2, 2, 2));
    if (!visible.isEmpty()) {
        const QRectF src(toCanvas(visible.topLeft()), toCanvas(visible.bottomRight()));
        const QRect srcAligned = src.toAlignedRect().intersected(QRect(QPoint(0, 0), s));
        const QRectF dst(toWidget(srcAligned.topLeft()), toWidget(srcAligned.bottomRight() + QPoint(1, 1)));
        p.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 1.0);
        p.drawImage(dst, img, srcAligned);
    }
    // Grille de pixels aux forts grossissements.
    if (m_pixelGrid && m_zoom >= 8) {
        p.setPen(QPen(QColor(128, 128, 128, 70), 0));
        const QPointF a = toCanvas(visible.topLeft()), b = toCanvas(visible.bottomRight());
        for (int x = int(std::floor(a.x())); x <= int(std::ceil(b.x())); ++x)
            p.drawLine(toWidget(QPointF(x, a.y())), toWidget(QPointF(x, b.y())));
        for (int y = int(std::floor(a.y())); y <= int(std::ceil(b.y())); ++y)
            p.drawLine(toWidget(QPointF(a.x(), y)), toWidget(QPointF(b.x(), y)));
    }
    // Grille de composition (tiers + quadrillage).
    if (m_grid) {
        p.setPen(QPen(QColor(0x22, 0xD3, 0xEE, 120), 0));
        const int step = std::max(8, int(std::max(s.width(), s.height()) / 16));
        for (int x = step; x < s.width(); x += step)
            p.drawLine(toWidget(QPointF(x, 0)), toWidget(QPointF(x, s.height())));
        for (int y = step; y < s.height(); y += step)
            p.drawLine(toWidget(QPointF(0, y)), toWidget(QPointF(s.width(), y)));
    }
    p.restore();
    p.setPen(QPen(QColor(0, 0, 0, 90), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(canvasRect.adjusted(-0.5, -0.5, 0.5, 0.5));
    drawOverlay(p);
}

void CanvasView::drawHandles(QPainter &p, const QPolygonF &quad, bool rotate)
{
    if (quad.size() < 4)
        return;
    QPolygonF w;
    for (const QPointF &pt : quad)
        w << toWidget(pt);
    p.setPen(QPen(QColor(255, 255, 255, 230), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(w);
    p.setPen(QPen(QColor(0, 0, 0, 200), 1, Qt::DashLine));
    p.drawPolygon(w);
    const QPointF pts[8] = {w[0], (w[0] + w[1]) / 2, w[1], (w[1] + w[2]) / 2, w[2], (w[2] + w[3]) / 2, w[3], (w[3] + w[0]) / 2};
    p.setPen(QPen(QColor(0, 0, 0, 220), 1));
    p.setBrush(Qt::white);
    for (const QPointF &h : pts)
        p.drawRect(QRectF(h - QPointF(4, 4), QSizeF(8, 8)));
    if (rotate) {
        const QPointF c = (w[0] + w[2]) / 2;
        p.setBrush(theme::accent);
        p.drawEllipse(c, 3.5, 3.5);
    }
}

void CanvasView::drawOverlay(QPainter &p)
{
    p.setRenderHint(QPainter::Antialiasing);
    const Overlay &o = m_editor->overlay();
    const ToolKind tool = m_editor->workspace()->tool();

    // Sélection : fourmis.
    const auto &lines = m_editor->selectionOutline();
    if (!lines.isEmpty()) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, false);
        QVector<QLineF> wl;
        wl.reserve(lines.size());
        for (const QLineF &l : lines)
            wl << QLineF(toWidget(l.p1()), toWidget(l.p2()));
        p.setPen(QPen(Qt::white, 1));
        p.drawLines(wl);
        QPen dash(Qt::black, 1, Qt::CustomDashLine);
        dash.setDashPattern({4, 4});
        dash.setDashOffset(m_antsPhase);
        p.setPen(dash);
        p.drawLines(wl);
        p.restore();
    }

    // Boîte du calque actif avec l'outil Déplacement.
    if (tool == ToolKind::Move && !o.transformActive) {
        if (const Layer *l = m_editor->doc().active()) {
            if (l->type != LayerType::Adjustment && l->type != LayerType::Fill) {
                const QRectF b = layerBounds(*l, m_editor->doc().size);
                if (!b.isEmpty()) {
                    p.setPen(QPen(QColor(theme::accent.red(), theme::accent.green(), theme::accent.blue(), 180), 1, Qt::DashLine));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(QRectF(toWidget(b.topLeft()), toWidget(b.bottomRight())));
                }
            }
        }
    }

    auto dashed = [&](const QColor &c = Qt::white) {
        QPen pen(c, 1, Qt::DashLine);
        return pen;
    };

    if (!o.marquee.isEmpty()) {
        const QRectF r(toWidget(o.marquee.topLeft()), toWidget(o.marquee.bottomRight()));
        p.setBrush(QColor(255, 255, 255, 25));
        p.setPen(QPen(Qt::black, 1));
        o.marqueeEllipse ? p.drawEllipse(r) : p.drawRect(r);
        p.setPen(dashed());
        p.setBrush(Qt::NoBrush);
        o.marqueeEllipse ? p.drawEllipse(r) : p.drawRect(r);
    }
    if (!o.lasso.isEmpty()) {
        QPolygonF w;
        for (const QPointF &pt : o.lasso)
            w << toWidget(pt);
        if (o.lassoOpen)
            w << toWidget(o.lassoCursor);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, 1.5));
        p.drawPolyline(w);
        p.setPen(dashed());
        p.drawPolyline(w);
        if (o.lassoOpen) {
            p.setBrush(Qt::white);
            p.setPen(QPen(Qt::black, 1));
            p.drawEllipse(toWidget(o.lasso.first()), 4, 4);
        }
    }
    if (o.gradientActive) {
        const QLineF l(toWidget(o.gradient.p1()), toWidget(o.gradient.p2()));
        p.setPen(QPen(Qt::black, 3));
        p.drawLine(l);
        p.setPen(QPen(Qt::white, 1.5));
        p.drawLine(l);
        p.setBrush(Qt::white);
        p.drawEllipse(l.p1(), 4, 4);
        p.drawEllipse(l.p2(), 4, 4);
    }
    if (o.cropActive) {
        const QRectF r = QRectF(toWidget(o.crop.topLeft()), toWidget(o.crop.bottomRight())).normalized();
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        QPainterPath inside;
        inside.addRect(r);
        p.fillPath(outside.subtracted(inside), QColor(0, 0, 0, 140));
        p.setPen(QPen(QColor(255, 255, 255, 120), 1));
        for (int i = 1; i < 3; ++i) {
            p.drawLine(QPointF(r.left() + r.width() * i / 3, r.top()), QPointF(r.left() + r.width() * i / 3, r.bottom()));
            p.drawLine(QPointF(r.left(), r.top() + r.height() * i / 3), QPointF(r.right(), r.top() + r.height() * i / 3));
        }
        QPolygonF q{o.crop.normalized().topLeft(), o.crop.normalized().topRight(), o.crop.normalized().bottomRight(),
                    o.crop.normalized().bottomLeft()};
        drawHandles(p, q, false);
        const QRect ir = o.crop.normalized().toRect();
        const QString dims = QStringLiteral("%1 × %2 px").arg(ir.width()).arg(ir.height());
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        const QRectF tag(r.left(), r.top() - 24, p.fontMetrics().horizontalAdvance(dims) + 16, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 170));
        p.drawRoundedRect(tag, 5, 5);
        p.setPen(Qt::white);
        p.drawText(tag, Qt::AlignCenter, dims);
    }
    if (o.transformActive)
        drawHandles(p, o.transformQuad, true);
    if (o.cloneSourceSet && (tool == ToolKind::CloneStamp || tool == ToolKind::Healing)) {
        const QPointF c = toWidget(o.cloneSource);
        p.setPen(QPen(Qt::black, 3));
        p.drawLine(c - QPointF(8, 0), c + QPointF(8, 0));
        p.drawLine(c - QPointF(0, 8), c + QPointF(0, 8));
        p.setPen(QPen(Qt::white, 1.5));
        p.drawLine(c - QPointF(8, 0), c + QPointF(8, 0));
        p.drawLine(c - QPointF(0, 8), c + QPointF(0, 8));
    }
    // Curseur de pinceau.
    if (m_mouseInside && isBrushTool(tool) && !isPanTool()) {
        const ToolSettings &s = m_editor->workspace()->settings();
        const double r = s.size * m_zoom / 2;
        if (r >= 3) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0, 0, 0, 160), 1.5));
            if (s.squareTip)
                p.drawRect(QRectF(m_mouse - QPointF(r, r), QSizeF(2 * r, 2 * r)));
            else
                p.drawEllipse(m_mouse, r, r);
            p.setPen(QPen(QColor(255, 255, 255, 220), 1));
            if (s.squareTip)
                p.drawRect(QRectF(m_mouse - QPointF(r - 1, r - 1), QSizeF(2 * r - 2, 2 * r - 2)));
            else
                p.drawEllipse(m_mouse, r - 1, r - 1);
            if (s.hardness < 100 && tool != ToolKind::Pencil && r > 8) {
                p.setPen(QPen(QColor(255, 255, 255, 90), 1, Qt::DotLine));
                p.drawEllipse(m_mouse, r * s.hardness / 100.0, r * s.hardness / 100.0);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Souris et clavier
// ---------------------------------------------------------------------------

void CanvasView::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    if (!m_editor)
        return;
    m_mouse = e->position();
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && isPanTool())) {
        m_panning = true;
        m_panStart = e->position();
        m_offsetStart = m_offset;
        updateCursor();
        return;
    }
    if (e->button() == Qt::LeftButton && m_editor->workspace()->tool() == ToolKind::Zoom) {
        if (e->modifiers() & Qt::AltModifier)
            setZoom(m_zoom / 1.6, e->position());
        else
            setZoom(m_zoom * 1.6, e->position());
        return;
    }
    m_editor->pointerPress(toCanvas(e->position()), e->button(), e->modifiers(), handleRadius());
}

void CanvasView::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF old = m_mouse;
    m_mouse = e->position();
    if (m_panning) {
        m_offset = m_offsetStart + (e->position() - m_panStart);
        clampOffset();
        if (m_editor)
            m_editor->setProperty("viewOffset", m_offset);
        update();
        return;
    }
    if (!m_editor)
        return;
    const QPointF c = toCanvas(e->position());
    emit cursorMoved(c, QRectF(QPointF(0, 0), QSizeF(m_editor->doc().size)).contains(c));
    m_editor->pointerMove(c, e->buttons(), e->modifiers(), handleRadius());
    if (!(e->buttons() & Qt::LeftButton))
        updateCursor();
    if (isBrushTool(m_editor->workspace()->tool())) {
        const double r = m_editor->workspace()->settings().size * m_zoom / 2 + 4;
        update(QRectF(old - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect());
        update(QRectF(m_mouse - QPointF(r, r), QSizeF(2 * r, 2 * r)).toAlignedRect());
    }
}

void CanvasView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_panning) {
        m_panning = false;
        updateCursor();
        return;
    }
    if (m_editor)
        m_editor->pointerRelease(toCanvas(e->position()), e->button(), e->modifiers());
    updateCursor();
}

void CanvasView::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_editor && e->button() == Qt::LeftButton) {
        if (m_editor->workspace()->tool() == ToolKind::Hand) {
            fitToView();
            return;
        }
        if (m_editor->workspace()->tool() == ToolKind::Zoom) {
            actualSize();
            return;
        }
        m_editor->pointerDoubleClick(toCanvas(e->position()));
    }
}

void CanvasView::wheelEvent(QWheelEvent *e)
{
    if (!m_editor)
        return;
    const QPoint delta = e->angleDelta();
    if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        const double factor = std::pow(1.0015, delta.y());
        setZoom(m_zoom * factor, e->position());
    } else {
        QPointF d(delta.x(), delta.y());
        if (e->modifiers() & Qt::ShiftModifier)
            d = QPointF(d.y(), d.x());
        m_offset += d * 0.6;
        clampOffset();
        m_editor->setProperty("viewOffset", m_offset);
        update();
    }
    e->accept();
}

void CanvasView::keyPressEvent(QKeyEvent *e)
{
    if (!m_editor) {
        QWidget::keyPressEvent(e);
        return;
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceDown = true;
        updateCursor();
        return;
    }
    if (m_editor->keyPress(e->key(), e->modifiers())) {
        e->accept();
        return;
    }
    const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    if (m_editor->workspace()->tool() == ToolKind::Move) {
        QPoint d;
        switch (e->key()) {
        case Qt::Key_Left: d = {-step, 0}; break;
        case Qt::Key_Right: d = {step, 0}; break;
        case Qt::Key_Up: d = {0, -step}; break;
        case Qt::Key_Down: d = {0, step}; break;
        default: break;
        }
        if (!d.isNull()) {
            m_editor->nudge(d);
            return;
        }
    }
    QWidget::keyPressEvent(e);
}

void CanvasView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_spaceDown = false;
        updateCursor();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void CanvasView::leaveEvent(QEvent *e)
{
    m_mouseInside = false;
    update();
    QWidget::leaveEvent(e);
}

void CanvasView::enterEvent(QEnterEvent *e)
{
    m_mouseInside = true;
    updateCursor();
    QWidget::enterEvent(e);
}

void CanvasView::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void CanvasView::dropEvent(QDropEvent *e)
{
    QStringList files;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty()) {
        emit filesDropped(files);
        e->acceptProposedAction();
    }
}

} // namespace mt::photo
