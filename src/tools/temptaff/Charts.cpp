#include "tools/temptaff/Charts.h"

#include "core/Theme.h"
#include "tools/temptaff/TimeCalc.h"

#include <QMouseEvent>
#include <algorithm>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <cmath>

namespace mt::temptaff {

namespace {
const QColor kNormal(0x63, 0x66, 0xF1);
const QColor kOver(0xF5, 0x9E, 0x0B);

double niceStep(double max)
{
    if (max <= 0)
        return 1;
    const double raw = max / 4.0;
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (raw <= m * mag)
            return m * mag;
    return 10 * mag;
}
} // namespace

BarChart::BarChart(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumHeight(220);
}

void BarChart::setData(const QStringList &labels, const QVector<double> &normal, const QVector<double> &overtime)
{
    m_labels = labels;
    m_normal = normal;
    m_over = overtime;
    m_hover = -1;
    update();
}

QRectF BarChart::plotRect() const
{
    return QRectF(44, 30, width() - 56, height() - 30 - 40);
}

int BarChart::barAt(const QPointF &p) const
{
    const QRectF r = plotRect();
    if (m_labels.isEmpty() || !r.adjusted(0, 0, 0, 30).contains(p))
        return -1;
    const int i = int((p.x() - r.left()) / (r.width() / m_labels.size()));
    return i >= 0 && i < m_labels.size() ? i : -1;
}

void BarChart::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = plotRect();
    double max = 0;
    for (int i = 0; i < m_labels.size(); ++i)
        max = std::max(max, m_normal.value(i) + m_over.value(i));
    const double step = niceStep(std::max(max, 1.0));
    const double top = std::ceil(std::max(max, 1.0) / step) * step;

    QFont small = font();
    small.setPointSizeF(small.pointSizeF() * 0.85);
    p.setFont(small);
    // Légende
    int lx = int(r.left());
    for (const auto &[c, t] : {std::pair{kNormal, tr("Heures normales")}, std::pair{kOver, tr("Heures supp/nuit")}}) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(lx, 8, 12, 12), 3, 3);
        p.setPen(theme::textMuted);
        p.drawText(QPointF(lx + 18, 19), t);
        lx += 30 + p.fontMetrics().horizontalAdvance(t);
    }
    // Grille
    for (double v = 0; v <= top + 1e-9; v += step) {
        const double y = r.bottom() - v / top * r.height();
        p.setPen(QPen(theme::border, 1));
        p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        p.setPen(theme::textMuted);
        p.drawText(QRectF(0, y - 8, r.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(v, 'g', 4) + QStringLiteral("h"));
    }
    if (m_labels.isEmpty())
        return;
    const double slot = r.width() / m_labels.size();
    const double bw = std::max(2.0, std::min(42.0, slot * 0.66));
    const int labelEvery = std::max(1, int(std::ceil(p.fontMetrics().horizontalAdvance(QStringLiteral("00/00 ")) / slot)));
    for (int i = 0; i < m_labels.size(); ++i) {
        const double x = r.left() + slot * i + (slot - bw) / 2;
        const double hn = m_normal.value(i) / top * r.height();
        const double ho = m_over.value(i) / top * r.height();
        if (i == m_hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(theme::text.red(), theme::text.green(), theme::text.blue(), 18));
            p.drawRect(QRectF(r.left() + slot * i, r.top(), slot, r.height()));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(kNormal);
        p.drawRect(QRectF(x, r.bottom() - hn, bw, hn));
        p.setBrush(kOver);
        p.drawRect(QRectF(x, r.bottom() - hn - ho, bw, ho));
        if (i % labelEvery == 0) {
            p.setPen(theme::textMuted);
            p.drawText(QRectF(r.left() + slot * i - 20, r.bottom() + 4, slot + 40, 18), Qt::AlignHCenter | Qt::AlignTop,
                       m_labels.at(i));
        }
    }
}

void BarChart::mouseMoveEvent(QMouseEvent *e)
{
    const int i = barAt(e->position());
    if (i != m_hover) {
        m_hover = i;
        update();
    }
    if (i >= 0)
        QToolTip::showText(e->globalPosition().toPoint(),
                           tr("%1\nNormales : %2\nSupp/nuit : %3")
                               .arg(m_labels.at(i), formatMinutes(m_normal.value(i) * 60),
                                    formatMinutes(m_over.value(i) * 60)),
                           this);
    else
        QToolTip::hideText();
}

void BarChart::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

DonutChart::DonutChart(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(160, 160);
}

void DonutChart::setData(const QList<QPair<QString, int>> &slices)
{
    m_slices = slices;
    update();
}

void DonutChart::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double side = std::min(width(), height()) - 8;
    const QRectF outer((width() - side) / 2, (height() - side) / 2, side, side);
    double total = 0;
    for (const auto &s : m_slices)
        total += s.second;
    if (total <= 0) {
        p.setPen(theme::textMuted);
        p.drawText(rect(), Qt::AlignCenter, tr("Aucune donnée."));
        return;
    }
    double angle = 90 * 16;
    for (const auto &s : m_slices) {
        const double span = -s.second / total * 360 * 16;
        QPainterPath path;
        path.moveTo(outer.center());
        path.arcTo(outer, angle / 16.0, span / 16.0);
        path.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(categoryColor(s.first));
        p.drawPath(path);
        angle += span;
    }
    // Trou central (65 %)
    const double hole = side * 0.65;
    p.setBrush(theme::surface);
    p.drawEllipse(QRectF(outer.center().x() - hole / 2, outer.center().y() - hole / 2, hole, hole));
    p.setPen(theme::text);
    QFont f = font();
    f.setBold(true);
    p.setFont(f);
    p.drawText(outer, Qt::AlignCenter, formatMinutes(total));
}

} // namespace mt::temptaff
