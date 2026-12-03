#pragma once

#include "tools/editor/ColorGrade.h"

#include <QHash>
#include <QImage>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QPushButton;
class QToolButton;

namespace mt::editor {

class SliderRow;
class ColorWheelWidget;
class CurveEditor;

// Panneau « Couleur » d'un clip : filtres, réglages de lumière et de couleur,
// roues chromatiques, courbes et LUT. Chaque modification est appliquée en direct.
class ColorPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ColorPanel(QWidget *parent = nullptr);

    void setGrade(const ColorGrade &grade);
    ColorGrade grade() const { return m_grade; }
    // Image brute du clip, pour les vignettes des filtres.
    void setSourceImage(const QImage &image);

signals:
    // « key » identifie le réglage modifié (pour regrouper les annulations d'un même geste).
    void gradeChanged(const mt::editor::ColorGrade &grade, const QString &key);
    void applyToAllRequested();

private:
    QWidget *buildFilters();
    QWidget *buildAdjustments();
    QWidget *buildWheels();
    QWidget *buildCurves();
    QWidget *buildLut();
    void emitChange(const QString &key);
    void refreshControls();
    void refreshThumbnails();
    QVector<QPointF> &curve(int channel);

    ColorGrade m_grade;
    QImage m_source;
    QHash<QString, SliderRow *> m_sliders;
    QButtonGroup *m_filterGroup;
    QHash<QString, QToolButton *> m_filterTiles;
    SliderRow *m_filterIntensity;
    ColorWheelWidget *m_lift, *m_gamma, *m_gain;
    CurveEditor *m_curve;
    QButtonGroup *m_channelGroup;
    int m_channel = 0;
    QLabel *m_lutName;
    SliderRow *m_lutIntensity;
    QPushButton *m_lutRemove;
    QPushButton *m_paste;
    static ColorGrade s_clipboard;
    static bool s_hasClipboard;
};

} // namespace mt::editor
