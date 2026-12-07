#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QStringList>
#include <QVector>
#include <QWidget>

namespace mt::temptaff {

// Histogramme empilé (heures normales + heures supp/nuit), dessiné sans dépendance.
class BarChart : public QWidget
{
    Q_OBJECT
public:
    explicit BarChart(QWidget *parent = nullptr);
    void setData(const QStringList &labels, const QVector<double> &normal, const QVector<double> &overtime);
    QSize minimumSizeHint() const override { return {320, 220}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;

private:
    QRectF plotRect() const;
    int barAt(const QPointF &p) const;

    QStringList m_labels;
    QVector<double> m_normal, m_over;
    int m_hover = -1;
};

// Anneau de répartition (catégorie -> valeur).
class DonutChart : public QWidget
{
    Q_OBJECT
public:
    explicit DonutChart(QWidget *parent = nullptr);
    void setData(const QList<QPair<QString, int>> &slices);
    QSize minimumSizeHint() const override { return {180, 180}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QList<QPair<QString, int>> m_slices;
};

} // namespace mt::temptaff
