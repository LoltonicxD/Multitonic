#include "tools/removebg/MaskCanvas.h"

#include "core/Theme.h"

#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>

namespace mt {

MaskCanvas::MaskCanvas(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setAcceptDrops(true);
    setMinimumSize(320, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void MaskCanvas::setOriginal(const QImage &image)
{
    const bool sizeChanged = image.size() != m_original.size();
    m_original = image;
    if (sizeChanged)
        fit();
    update();
}

void MaskCanvas::setResult(const QImage &image)
{
    m_result = image;
    update();
}

void MaskCanvas::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    update();
}

void MaskCanvas::setCompare(bool on)
{
    m_compare = on;
    update();
}

void MaskCanvas::setTool(Tool t)
{
    m_tool = t;
    setCursor(t == Tool::None ? Qt::ArrowCursor : Qt::BlankCursor);
    update();
}

void MaskCanvas::fit()
{
    m_zoom = 1.0;
    m_pan = {};
    update();
}

QRectF MaskCanvas::imageRect() const
{
    if (m_original.isNull())
        return {};
    const QRectF area = QRectF(rect()).adjusted(12, 12, -12, -12);
    const QSizeF fitted = QSizeF(m_original.size()).scaled(area.size(), Qt::KeepAspectRatio);
    const QSizeF size = fitted * m_zoom;
    const QPointF center = area.center() + m_pan;
    return QRectF(center.x() - size.width() / 2, center.y() - size.height() / 2, size.width(), size.height());
}

QPointF MaskCanvas::toImage(const QPointF &p) const
{
    const QRectF r = imageRect();
    if (r.isEmpty())
        return {};
    return QPointF((p.x() - r.left()) / r.width() * m_original.width(),
                   (p.y() - r.top()) / r.height() * m_original.height());
}

void MaskCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), theme::background);
    const QRectF r = imageRect();
    if (r.isEmpty()) {
        p.setPen(theme::textMuted);
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
        return;
    }
    // Damier de transparence.
    p.save();
    p.setClipRect(r);
    const int cell = 10;
    const QColor c1 = theme::isDark() ? QColor(0x3a, 0x3f, 0x4e) : QColor(0xE4, 0xE6, 0xEE);
    const QColor c2 = theme::isDark() ? QColor(0x2a, 0x2e, 0x3a) : QColor(0xFF, 0xFF, 0xFF);
    for (int y = int(r.top()); y < r.bottom(); y += cell)
        for (int x = int(r.left()); x < r.right(); x += cell)
            p.fillRect(x, y, cell, cell, (((x - int(r.left())) / cell + (y - int(r.top())) / cell) % 2) ? c1 : c2);
    p.restore();

    const QImage &shown = m_result.isNull() ? m_original : m_result;
    p.drawImage(r, shown);
    if (m_compare && !m_result.isNull()) {
        const double sx = r.left() + r.width() * m_split;
        p.save();
        p.setClipRect(QRectF(r.left(), r.top(), sx - r.left(), r.height()));
        p.drawImage(r, m_original);
        p.restore();
        p.setPen(QPen(Qt::white, 2));
        p.drawLine(QPointF(sx, r.top()), QPointF(sx, r.bottom()));
        const QRectF knob(sx - 14, r.center().y() - 14, 28, 28);
        p.setBrush(theme::accent);
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(knob);
        p.setPen(QPen(Qt::white, 2));
        p.drawLine(QPointF(sx - 5, knob.center().y()), QPointF(sx - 9, knob.center().y()));
        p.drawLine(QPointF(sx + 5, knob.center().y()), QPointF(sx + 9, knob.center().y()));
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRectF(r.left() + 8, r.top() + 8, 120, 22), tr("AVANT"));
        p.drawText(QRectF(r.right() - 128, r.top() + 8, 120, 22), Qt::AlignRight, tr("APRÈS"));
    }
    if (m_tool != MaskCanvas::Tool::None && m_cursor.x() >= 0) {
        const QColor c = m_tool == Tool::Keep ? theme::success : theme::danger;
        p.setBrush(QColor(c.red(), c.green(), c.blue(), 50));
        p.setPen(QPen(c, 1.5));
        p.drawEllipse(m_cursor, m_brush / 2.0, m_brush / 2.0);
    }
}

void MaskCanvas::wheelEvent(QWheelEvent *event)
{
    if (m_original.isNull())
        return;
    const double factor = event->angleDelta().y() > 0 ? 1.2 : 1 / 1.2;
    const double newZoom = std::clamp(m_zoom * factor, 1.0, 16.0);
    // Zoom centré sur le curseur.
    const QRectF area = QRectF(rect()).adjusted(12, 12, -12, -12);
    const QPointF pos = event->position();
    const QPointF rel = pos - (area.center() + m_pan);
    m_pan += rel - rel * (newZoom / m_zoom);
    m_zoom = newZoom;
    if (m_zoom <= 1.0)
        m_pan = {};
    update();
}

void MaskCanvas::mousePressEvent(QMouseEvent *event)
{
    const QRectF r = imageRect();
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton
        || (event->button() == Qt::LeftButton && m_tool == Tool::None && !m_compare && m_zoom > 1.0)) {
        m_panning = true;
        m_lastPos = event->position();
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() != Qt::LeftButton || r.isEmpty())
        return;
    if (m_compare && m_tool == Tool::None) {
        m_draggingSplit = true;
        m_split = std::clamp((event->position().x() - r.left()) / r.width(), 0.0, 1.0);
        update();
        return;
    }
    if (m_tool != Tool::None) {
        m_painting = true;
        m_lastPos = event->position();
        emit strokeStarted();
        const double radius = m_brush / 2.0 / r.width() * m_original.width();
        emit stroke(toImage(m_lastPos), toImage(m_lastPos), radius, m_tool == Tool::Keep);
    }
}

void MaskCanvas::mouseMoveEvent(QMouseEvent *event)
{
    m_cursor = event->position();
    const QRectF r = imageRect();
    if (m_panning) {
        m_pan += event->position() - m_lastPos;
        m_lastPos = event->position();
    } else if (m_draggingSplit && !r.isEmpty()) {
        m_split = std::clamp((event->position().x() - r.left()) / r.width(), 0.0, 1.0);
    } else if (m_painting && !r.isEmpty()) {
        const double radius = m_brush / 2.0 / r.width() * m_original.width();
        emit stroke(toImage(m_lastPos), toImage(event->position()), radius, m_tool == Tool::Keep);
        m_lastPos = event->position();
    }
    update();
}

void MaskCanvas::mouseReleaseEvent(QMouseEvent *)
{
    if (m_panning)
        setCursor(m_tool == Tool::None ? Qt::ArrowCursor : Qt::BlankCursor);
    if (m_painting)
        emit strokeFinished();
    m_panning = m_painting = m_draggingSplit = false;
}

void MaskCanvas::mouseDoubleClickEvent(QMouseEvent *)
{
    fit();
}

void MaskCanvas::resizeEvent(QResizeEvent *)
{
    update();
}

void MaskCanvas::leaveEvent(QEvent *)
{
    m_cursor = {-1, -1};
    update();
}

void MaskCanvas::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MaskCanvas::dropEvent(QDropEvent *event)
{
    QStringList files;
    for (const QUrl &u : event->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty())
        emit filesDropped(files);
}

} // namespace mt
