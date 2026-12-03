#pragma once

#include "tools/photo/Params.h"

#include <QImage>
#include <QToolButton>
#include <QWidget>

#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QSlider;

// Petits composants d'interface de l'éditeur photo.
namespace mt::photo {

// Bouton nuancier : ouvre le sélecteur de couleur.
class ColorButton : public QToolButton
{
    Q_OBJECT
public:
    explicit ColorButton(const QColor &color = Qt::black, QWidget *parent = nullptr);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    void setAlphaEnabled(bool on) { m_alpha = on; }

signals:
    void colorChanged(const QColor &c);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    QColor m_color;
    bool m_alpha = true;
};

// Curseur + champ numérique synchronisés.
class SliderField : public QWidget
{
    Q_OBJECT
public:
    SliderField(double min, double max, double value, int decimals = 0, const QString &suffix = {}, QWidget *parent = nullptr);
    double value() const;
    void setValue(double v);
    void setBipolar(bool on);

signals:
    void valueChanged(double v);

private:
    QSlider *m_slider;
    QDoubleSpinBox *m_spin;
    double m_scale;
    bool m_block = false;
};

// Histogramme (luminance ou couche) dessiné en fond.
class HistogramView : public QWidget
{
    Q_OBJECT
public:
    explicit HistogramView(QWidget *parent = nullptr);
    void setHistogram(const std::vector<int> &h);
    void setChannel(int c);              // 0 luminance, 1 R, 2 G, 3 B
    void setMarkers(const QVector<double> &x); // positions 0..255
    QSize sizeHint() const override { return {256, 90}; }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    std::vector<int> m_hist;
    int m_channel = 0;
    QVector<double> m_markers;
};

// Éditeur de courbes par couche.
class CurvesEditor : public QWidget
{
    Q_OBJECT
public:
    explicit CurvesEditor(QWidget *parent = nullptr);
    void setValue(const QVariantMap &curves);
    QVariantMap value() const { return m_curves; }
    void setHistogram(const std::vector<int> &h) { m_hist = h; update(); }
    void setChannel(int c);
    QSize sizeHint() const override { return {260, 260}; }
    QSize minimumSizeHint() const override { return {200, 200}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return w; }

signals:
    void changed(const QVariantMap &curves);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QVariantMap m_curves;
    std::vector<int> m_hist;
    int m_channel = 0;
    int m_drag = -1;
    QString channelKey() const;
    QVector<QPointF> points() const;
    void setPoints(const QVector<QPointF> &pts);
    QRectF area() const;
    QPointF toWidget(const QPointF &p) const;
    QPointF fromWidget(const QPointF &p) const;
};

// Formulaire généré depuis une liste de ParamDef.
class ParamForm : public QWidget
{
    Q_OBJECT
public:
    explicit ParamForm(const ParamList &defs, const QVariantMap &values, QWidget *parent = nullptr);
    QVariantMap values() const { return m_values; }
    void setValues(const QVariantMap &values);
    // Image servant aux histogrammes (niveaux, courbes).
    void setHistogramSource(const QImage &image);

signals:
    void changed(const QVariantMap &values);

private:
    ParamList m_defs;
    QVariantMap m_values;
    QHash<QString, QWidget *> m_editors;
    std::vector<int> m_hist;
    QVector<HistogramView *> m_histViews;
    QVector<CurvesEditor *> m_curveViews;
    bool m_block = false;
    void build();
    QWidget *levelsEditor(const QString &key);
    QWidget *curvesEditor(const QString &key);
    void set(const QString &key, const QVariant &v);
};

} // namespace mt::photo
