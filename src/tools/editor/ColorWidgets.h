#pragma once

#include "tools/editor/ColorGrade.h"

#include <QWidget>

class QLabel;
class QSlider;
class QSpinBox;

namespace mt::editor {

// Curseur avec libellé et valeur, double-clic sur le libellé = remise à zéro.
class SliderRow : public QWidget
{
    Q_OBJECT
public:
    SliderRow(const QString &label, int min, int max, int defaultValue = 0, const QString &suffix = {},
              QWidget *parent = nullptr);
    int value() const;
    void setValue(int v); // sans émettre de signal
    void setToolTips(const QString &tip);

signals:
    void valueChanged(int value);

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    QLabel *m_label;
    QSlider *m_slider;
    QSpinBox *m_spin;
    int m_default;
};

// Roue chromatique : la direction donne la teinte, la distance au centre l'intensité.
class ColorWheelWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ColorWheelWidget(QWidget *parent = nullptr);
    ColorWheel wheel() const { return m_wheel; }
    void setWheel(const ColorWheel &w);
    QSize sizeHint() const override { return {110, 110}; }
    QSize minimumSizeHint() const override { return {80, 80}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return w; }

signals:
    void wheelChanged(const mt::editor::ColorWheel &w);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    QRectF wheelRect() const;
    void setFromPoint(const QPointF &p);
    ColorWheel m_wheel;
    QImage m_cache;
};

// Éditeur de courbe : clic = ajouter un point, glisser = déplacer, double-clic = supprimer.
class CurveEditor : public QWidget
{
    Q_OBJECT
public:
    explicit CurveEditor(QWidget *parent = nullptr);
    void setPoints(const QVector<QPointF> &points);
    QVector<QPointF> points() const { return m_points; }
    void setCurveColor(const QColor &c);
    QSize sizeHint() const override { return {240, 200}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return std::min(w, 260); }

signals:
    void pointsChanged(const QVector<QPointF> &points);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    QRectF area() const;
    QPointF toWidget(const QPointF &v) const;
    QPointF toValue(const QPointF &w) const;
    int pointAt(const QPointF &pos) const;
    void ensureEndpoints();

    QVector<QPointF> m_points;
    QColor m_color;
    int m_drag = -1;
};

} // namespace mt::editor
