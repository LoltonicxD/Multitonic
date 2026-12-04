#pragma once

#include "tools/editor/ZoomMotion.h"

#include <QWidget>

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace mt::editor {

class SliderRow;

// Onglet « Zoom » d'un clip : préréglages en un clic, point visé choisi sur l'aperçu
// et liste d'images clés modifiables (instant, zoom, courbe).
class ZoomPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ZoomPanel(QWidget *parent = nullptr);
    // « length » = durée du clip sur la timeline.
    void setClip(const QString &clipId, const QVector<ZoomKey> &keys, double length);
    // Instant de la tête de lecture dans le clip (−1 si hors du clip).
    void setPlayhead(double local);
    void setPoint(const QPointF &p);
    QPointF point() const { return m_point; }
    void setPicking(bool on);

signals:
    void keysEdited(const QVector<mt::editor::ZoomKey> &keys, const QString &key);
    void pickPointRequested(bool on);
    void seekRequested(double local);

private:
    void rebuildList();
    void emitEdit(const QString &key);
    void updatePointLabel();

    QString m_clipId;
    QVector<ZoomKey> m_keys;
    double m_length = 0;
    double m_playhead = -1;
    QPointF m_point{0.5, 0.5};
    SliderRow *m_intensity;
    QLabel *m_pointLabel, *m_empty;
    QPushButton *m_pick, *m_addKey, *m_clear;
    QWidget *m_listBox;
    QVBoxLayout *m_list;
};

} // namespace mt::editor
