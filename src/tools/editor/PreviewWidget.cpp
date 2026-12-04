#include "tools/editor/PreviewWidget.h"

#include "core/Theme.h"
#include "tools/editor/TextRenderer.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace mt::editor {

PreviewWidget::PreviewWidget(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PreviewWidget::setFrame(const QImage &frame)
{
    m_frame = frame;
    update();
}

void PreviewWidget::setProject(const EditProject *project, const QSize &frameSize)
{
    m_project = project;
    m_frameSize = frameSize;
    update();
}

void PreviewWidget::setPosition(double t)
{
    m_position = t;
}

void PreviewWidget::setSelectedText(const QString &id)
{
    if (id == m_selected)
        return;
    m_selected = id;
    update();
}

void PreviewWidget::setMessage(const QString &message)
{
    m_message = message;
    update();
}

void PreviewWidget::setBadge(const QString &badge)
{
    m_badge = badge;
    update();
}

QRectF PreviewWidget::imageRect() const
{
    const QSizeF frame = m_frameSize.isEmpty() ? QSizeF(16, 9) : QSizeF(m_frameSize);
    const QRectF area = QRectF(rect()).adjusted(10, 10, -10, -10);
    QSizeF s = frame.scaled(area.size(), Qt::KeepAspectRatio);
    return QRectF(area.center().x() - s.width() / 2, area.center().y() - s.height() / 2, s.width(), s.height());
}

QRectF PreviewWidget::textBox(const TextClip &t) const
{
    const QRectF img = imageRect();
    const QRectF b = text::bounds(t, m_frameSize);
    const double k = img.width() / m_frameSize.width();
    return QRectF(img.left() + b.left() * k, img.top() + b.top() * k, b.width() * k, b.height() * k);
}

QString PreviewWidget::textAt(const QPointF &pos) const
{
    if (!m_project)
        return {};
    // Le texte sélectionné d'abord, puis les autres (le dernier est dessiné au-dessus).
    for (int i = m_project->texts.size() - 1; i >= -1; --i) {
        const TextClip *t = nullptr;
        if (i == -1)
            break;
        t = &m_project->texts.at(i);
        if (m_position < t->start || m_position >= t->end())
            continue;
        if (textBox(*t).adjusted(-6, -6, 6, 6).contains(pos))
            return t->id;
    }
    return {};
}

void PreviewWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), theme::isDark() ? QColor(0x07, 0x08, 0x0C) : QColor(0x1B, 0x1E, 0x27));
    const QRectF img = imageRect();
    p.fillRect(img, Qt::black);
    if (!m_frame.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(img, m_frame);
    }
    if (!m_message.isEmpty()) {
        p.setPen(QColor(0xB8, 0xBC, 0xCC));
        p.drawText(img.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, m_message);
    }

    // Cadre de sélection du texte et repères de centrage.
    if (m_project && !m_selected.isEmpty()) {
        const int i = m_project->indexOfText(m_selected);
        if (i >= 0) {
            const TextClip &t = m_project->texts.at(i);
            if (m_position >= t.start && m_position < t.end()) {
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(QPen(QColor(255, 255, 255, 230), 1.5, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(textBox(t).adjusted(-4, -4, 4, 4), 4, 4);
            }
        }
    }
    if (!m_dragId.isEmpty()) {
        p.setPen(QPen(theme::accentAlt, 1));
        if (m_guideX)
            p.drawLine(QPointF(img.center().x(), img.top()), QPointF(img.center().x(), img.bottom()));
        if (m_guideY)
            p.drawLine(QPointF(img.left(), img.center().y()), QPointF(img.right(), img.center().y()));
    }
    if (m_pick) {
        const QString hint = tr("Cliquez sur le point à viser");
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        const double w = p.fontMetrics().horizontalAdvance(hint) + 24;
        const QRectF b(img.center().x() - w / 2, img.bottom() - 40, w, 28);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::accent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(img.adjusted(1, 1, -1, -1));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 190));
        p.drawRoundedRect(b, 8, 8);
        p.setPen(Qt::white);
        p.drawText(b, Qt::AlignCenter, hint);
    }
    if (!m_badge.isEmpty()) {
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        const QRectF b(img.left() + 10, img.top() + 10, p.fontMetrics().horizontalAdvance(m_badge) + 18, 24);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 170));
        p.drawRoundedRect(b, 8, 8);
        p.setPen(Qt::white);
        p.drawText(b, Qt::AlignCenter, m_badge);
    }
}

void PreviewWidget::setPickMode(bool on)
{
    m_pick = on;
    if (on)
        setCursor(Qt::CrossCursor);
    else
        unsetCursor();
    update();
}

void PreviewWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    if (m_pick) {
        const QRectF img = imageRect();
        if (img.contains(e->position())) {
            emit pointPicked(QPointF((e->position().x() - img.left()) / img.width(),
                                     (e->position().y() - img.top()) / img.height()));
        }
        return;
    }
    const QString id = textAt(e->position());
    if (id.isEmpty())
        return;
    emit textClicked(id);
    m_dragId = id;
    const TextClip &t = m_project->texts.at(m_project->indexOfText(id));
    const QRectF img = imageRect();
    const QPointF center(img.left() + t.position.x() * img.width(), img.top() + t.position.y() * img.height());
    m_dragOffset = center - e->position();
    setCursor(Qt::ClosedHandCursor);
}

void PreviewWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (m_pick)
        return;
    if (m_dragId.isEmpty()) {
        if (textAt(e->position()).isEmpty())
            unsetCursor();
        else
            setCursor(Qt::OpenHandCursor);
        return;
    }
    const QRectF img = imageRect();
    const QPointF c = e->position() + m_dragOffset;
    double x = std::clamp((c.x() - img.left()) / img.width(), 0.0, 1.0);
    double y = std::clamp((c.y() - img.top()) / img.height(), 0.0, 1.0);
    // Aimantation au centre de l'image.
    m_guideX = std::abs(x - 0.5) < 0.015;
    m_guideY = std::abs(y - 0.5) < 0.015;
    if (m_guideX)
        x = 0.5;
    if (m_guideY)
        y = 0.5;
    emit textMoved(m_dragId, QPointF(x, y));
    update();
}

void PreviewWidget::mouseReleaseEvent(QMouseEvent *)
{
    m_dragId.clear();
    m_guideX = m_guideY = false;
    unsetCursor();
    update();
}

void PreviewWidget::mouseDoubleClickEvent(QMouseEvent *e)
{
    const QString id = textAt(e->position());
    if (!id.isEmpty())
        emit textEditRequested(id);
}

} // namespace mt::editor
