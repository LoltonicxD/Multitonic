#include "tools/editor/ColorWidgets.h"

#include "core/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::editor {

// ---------------------------------------------------------------------------
// SliderRow
// ---------------------------------------------------------------------------

SliderRow::SliderRow(const QString &label, int min, int max, int defaultValue, const QString &suffix,
                     QWidget *parent)
    : QWidget(parent), m_label(new QLabel(label)), m_slider(new QSlider(Qt::Horizontal)), m_spin(new QSpinBox),
      m_default(defaultValue)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 2, 0, 2);
    v->setSpacing(2);
    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    m_label->setObjectName(QStringLiteral("Muted"));
    m_label->installEventFilter(this);
    m_label->setToolTip(tr("Double-cliquez pour réinitialiser"));
    top->addWidget(m_label, 1);
    m_spin->setRange(min, max);
    m_spin->setSuffix(suffix);
    m_spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_spin->setAlignment(Qt::AlignRight);
    m_spin->setFixedWidth(62);
    m_spin->setKeyboardTracking(false);
    top->addWidget(m_spin);
    v->addLayout(top);
    m_slider->setRange(min, max);
    m_slider->setPageStep(std::max(1, (max - min) / 20));
    m_slider->setProperty("bipolar", min < 0 && max > 0);
    v->addWidget(m_slider);
    m_slider->setValue(defaultValue);
    m_spin->setValue(defaultValue);

    connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
        const QSignalBlocker b(m_spin);
        m_spin->setValue(v);
        emit valueChanged(v);
    });
    connect(m_spin, &QSpinBox::valueChanged, this, [this](int v) {
        const QSignalBlocker b(m_slider);
        m_slider->setValue(v);
        emit valueChanged(v);
    });
}

int SliderRow::value() const
{
    return m_slider->value();
}

void SliderRow::setValue(int v)
{
    const QSignalBlocker b1(m_slider), b2(m_spin);
    m_slider->setValue(v);
    m_spin->setValue(v);
}

void SliderRow::setToolTips(const QString &tip)
{
    m_slider->setToolTip(tip);
}

bool SliderRow::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_label && e->type() == QEvent::MouseButtonDblClick) {
        m_slider->setValue(m_default);
        return true;
    }
    return QWidget::eventFilter(o, e);
}

// ---------------------------------------------------------------------------
// ColorWheelWidget
// ---------------------------------------------------------------------------

ColorWheelWidget::ColorWheelWidget(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setCursor(Qt::CrossCursor);
    setToolTip(tr("Glissez pour teinter. Double-clic : neutre."));
}

void ColorWheelWidget::setWheel(const ColorWheel &w)
{
    m_wheel = w;
    update();
}

QRectF ColorWheelWidget::wheelRect() const
{
    const double s = std::min(width(), height()) - 6;
    return QRectF((width() - s) / 2, (height() - s) / 2, s, s);
}

void ColorWheelWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = wheelRect();
    const int size = int(r.width());
    if (m_cache.width() != size && size > 0) {
        // Roue teinte/saturation, désaturée vers le centre.
        m_cache = QImage(size, size, QImage::Format_ARGB32_Premultiplied);
        m_cache.fill(Qt::transparent);
        const double c = size / 2.0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                const double dx = x + 0.5 - c, dy = c - (y + 0.5);
                const double d = std::hypot(dx, dy) / c;
                if (d > 1)
                    continue;
                double h = qRadiansToDegrees(std::atan2(dy, dx));
                if (h < 0)
                    h += 360;
                const QColor col = QColor::fromHsvF(h / 360.0, d * 0.75, theme::isDark() ? 0.85 : 0.95);
                m_cache.setPixelColor(x, y, col);
            }
    }
    p.drawImage(r.topLeft(), m_cache);
    p.setPen(QPen(theme::border, 1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(r);
    p.setPen(QPen(QColor(0, 0, 0, 60), 1));
    p.drawLine(QPointF(r.center().x() - 5, r.center().y()), QPointF(r.center().x() + 5, r.center().y()));
    p.drawLine(QPointF(r.center().x(), r.center().y() - 5), QPointF(r.center().x(), r.center().y() + 5));

    const double a = qDegreesToRadians(m_wheel.hue);
    const double rad = m_wheel.amount * r.width() / 2;
    const QPointF puck(r.center().x() + std::cos(a) * rad, r.center().y() - std::sin(a) * rad);
    p.setPen(QPen(Qt::white, 2));
    p.setBrush(QColor(0, 0, 0, 90));
    p.drawEllipse(puck, 6, 6);
}

void ColorWheelWidget::setFromPoint(const QPointF &pos)
{
    const QRectF r = wheelRect();
    const double dx = pos.x() - r.center().x(), dy = r.center().y() - pos.y();
    double amount = std::min(1.0, std::hypot(dx, dy) / (r.width() / 2));
    double hue = qRadiansToDegrees(std::atan2(dy, dx));
    if (hue < 0)
        hue += 360;
    if (amount < 0.04)
        amount = 0;
    m_wheel = {std::round(hue), std::round(amount * 100) / 100};
    update();
    emit wheelChanged(m_wheel);
}

void ColorWheelWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        setFromPoint(e->position());
}

void ColorWheelWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton)
        setFromPoint(e->position());
}

void ColorWheelWidget::mouseDoubleClickEvent(QMouseEvent *)
{
    m_wheel = {};
    update();
    emit wheelChanged(m_wheel);
}

// ---------------------------------------------------------------------------
// CurveEditor
// ---------------------------------------------------------------------------

CurveEditor::CurveEditor(QWidget *parent) : QWidget(parent), m_color(theme::text)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMinimumHeight(160);
    setToolTip(tr("Clic : ajouter un point · glisser : déplacer · double-clic sur un point : supprimer"));
    ensureEndpoints();
}

void CurveEditor::setPoints(const QVector<QPointF> &points)
{
    m_points = points;
    ensureEndpoints();
    update();
}

void CurveEditor::setCurveColor(const QColor &c)
{
    m_color = c;
    update();
}

void CurveEditor::ensureEndpoints()
{
    if (m_points.size() < 2)
        m_points = {{0, 0}, {1, 1}};
    std::sort(m_points.begin(), m_points.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
}

QRectF CurveEditor::area() const
{
    const double s = std::min(width() - 12.0, height() - 12.0);
    return QRectF((width() - s) / 2, 6, s, s);
}

QPointF CurveEditor::toWidget(const QPointF &v) const
{
    const QRectF a = area();
    return {a.left() + v.x() * a.width(), a.bottom() - v.y() * a.height()};
}

QPointF CurveEditor::toValue(const QPointF &w) const
{
    const QRectF a = area();
    return {std::clamp((w.x() - a.left()) / a.width(), 0.0, 1.0), std::clamp((a.bottom() - w.y()) / a.height(), 0.0, 1.0)};
}

int CurveEditor::pointAt(const QPointF &pos) const
{
    for (int i = 0; i < m_points.size(); ++i)
        if (QLineF(toWidget(m_points[i]), pos).length() <= 8)
            return i;
    return -1;
}

void CurveEditor::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF a = area();
    p.fillRect(a, theme::background);
    p.setPen(QPen(theme::border, 1));
    for (int i = 1; i < 4; ++i) {
        p.drawLine(QPointF(a.left() + a.width() * i / 4, a.top()), QPointF(a.left() + a.width() * i / 4, a.bottom()));
        p.drawLine(QPointF(a.left(), a.top() + a.height() * i / 4), QPointF(a.right(), a.top() + a.height() * i / 4));
    }
    p.drawRect(a);
    p.setPen(QPen(theme::border, 1, Qt::DashLine));
    p.drawLine(a.bottomLeft(), a.topRight());

    QPainterPath path;
    for (int i = 0; i <= 128; ++i) {
        const double x = i / 128.0;
        const QPointF w = toWidget({x, std::clamp(ToneCurve::evaluate(m_points, x), 0.0, 1.0)});
        if (i == 0)
            path.moveTo(w);
        else
            path.lineTo(w);
    }
    p.setPen(QPen(m_color, 2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    for (const QPointF &pt : m_points) {
        p.setPen(QPen(m_color, 2));
        p.setBrush(theme::surface);
        p.drawEllipse(toWidget(pt), 5, 5);
    }
}

void CurveEditor::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_drag = pointAt(e->position());
    if (m_drag < 0 && area().adjusted(-4, -4, 4, 4).contains(e->position())) {
        const QPointF v = toValue(e->position());
        if (v.x() <= 0.01 || v.x() >= 0.99)
            return;
        m_points.append(v);
        ensureEndpoints();
        m_drag = pointAt(e->position());
        update();
        emit pointsChanged(m_points);
    }
}

void CurveEditor::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag < 0) {
        setCursor(pointAt(e->position()) >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
        return;
    }
    QPointF v = toValue(e->position());
    const bool first = m_drag == 0, last = m_drag == m_points.size() - 1;
    if (first)
        v.setX(0);
    else if (last)
        v.setX(1);
    else {
        // Un point reste entre ses voisins.
        v.setX(std::clamp(v.x(), m_points[m_drag - 1].x() + 0.02, m_points[m_drag + 1].x() - 0.02));
    }
    m_points[m_drag] = v;
    update();
    emit pointsChanged(m_points);
}

void CurveEditor::mouseReleaseEvent(QMouseEvent *)
{
    m_drag = -1;
}

void CurveEditor::mouseDoubleClickEvent(QMouseEvent *e)
{
    const int i = pointAt(e->position());
    if (i > 0 && i < m_points.size() - 1) {
        m_points.removeAt(i);
        m_drag = -1;
        update();
        emit pointsChanged(m_points);
    }
}

} // namespace mt::editor
