#pragma once

#include "tools/audio/AudioProject.h"

#include <QElapsedTimer>
#include <QFrame>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class QLineEdit;
class QLabel;
class QScrollBar;
class QSlider;
class QToolButton;

namespace mt::audio {

// En-tête d'une piste : nom, muet / solo, volume, panoramique, menu.
class TrackHeader : public QFrame
{
    Q_OBJECT
public:
    explicit TrackHeader(QWidget *parent = nullptr);
    void setTrack(const Track &t, int rate, bool selected);

signals:
    void renamed(const QString &name);
    void muteToggled(bool on);
    void soloToggled(bool on);
    void gainChanged(double db, bool final);
    void panChanged(double pan, bool final);
    void menuRequested(const QPoint &global);
    void closeRequested();
    void clicked(Qt::KeyboardModifiers modifiers);

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    QLineEdit *m_name;
    QLabel *m_info;
    QToolButton *m_mute;
    QToolButton *m_solo;
    QSlider *m_gain;
    QSlider *m_pan;
    QLabel *m_gainLabel;
    QLabel *m_panLabel;
    QColor m_color;
    bool m_selected = false;
};

// Vue multipiste : règle temporelle, formes d'onde (ou spectrogrammes), sélection,
// tête de lecture, marqueurs. Le projet appartient à la page : cette vue le lit et
// signale les modifications faites à la souris.
class TrackArea : public QWidget
{
    Q_OBJECT
public:
    enum class Tool { Select, Move };
    static constexpr int kHeaderWidth = 236;

    explicit TrackArea(QWidget *parent = nullptr);

    void setProject(Project *project);
    void refresh();                       // structure des pistes modifiée
    void setTool(Tool tool);
    Tool tool() const { return m_tool; }

    // Vue
    double samplesPerPixel() const { return m_spp; }
    void setSamplesPerPixel(double spp, int anchorX = -1);
    void zoomIn();
    void zoomOut();
    void zoomToSelection();
    void zoomToFit();
    void scrollToSample(qint64 sample);
    qint64 sampleAtX(int x) const;
    int xForSample(qint64 sample) const;
    int laneWidth() const;

    // Sélection (temps projet, en échantillons)
    qint64 selectionStart() const { return std::min(m_selA, m_selB); }
    qint64 selectionEnd() const { return std::max(m_selA, m_selB); }
    bool hasSelection() const { return selectionEnd() > selectionStart(); }
    void setSelection(qint64 a, qint64 b);
    void setPlayhead(qint64 pos, bool follow);
    void clearPlayhead();
    void setRecording(const QString &trackId) { m_recordingTrack = trackId; update(); }

signals:
    void selectionChanged();
    void seekRequested(qint64 sample);
    void trackEdited(const QString &description); // modification à mettre dans l'historique
    void trackMenuRequested(int index, const QPoint &global);
    void trackRemoveRequested(int index);
    void viewChanged();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;

private:
    enum class Drag { None, Select, Edge, Ruler, Move, Resize };

    int topHeight() const;
    int contentHeight() const;
    int trackY(int index) const;
    int trackAt(int y, bool *onBottomEdge = nullptr) const;
    void updateScrollBars();
    void layoutHeaders();
    void selectTrackRange(int a, int b);
    void paintRuler(QPainter &p);
    void paintTrack(QPainter &p, const Track &t, const QRect &lane, int index);
    void paintChannel(QPainter &p, const Track &t, int channel, const QRect &r);
    void autoScroll();

    Project *m_project = nullptr;
    std::vector<QPointer<TrackHeader>> m_headers;
    QScrollBar *m_hbar;
    QScrollBar *m_vbar;
    Tool m_tool = Tool::Select;

    double m_spp = 441;          // échantillons par pixel
    double m_scroll = 0;         // premier échantillon visible
    int m_vscroll = 0;
    qint64 m_selA = 0, m_selB = 0;
    qint64 m_playhead = -1;
    QString m_recordingTrack;

    Drag m_drag = Drag::None;
    int m_dragTrack = -1;
    int m_anchorTrack = -1;
    QPoint m_pressPos;
    qint64 m_pressSample = 0;
    std::vector<qint64> m_moveOrigins;
    int m_resizeOrigin = 0;
    QTimer m_autoScroll;
    QPoint m_lastMouse;

    struct SpecCache
    {
        const void *data = nullptr;
        size_t size = 0;
        double first = 0, spp = 0;
        QSize size2;
        QImage image;
    };
    QHash<QString, SpecCache> m_spec;
};

// Vumètre horizontal stéréo, en dB, avec mémoire de crête et voyant d'écrêtage.
class LevelMeter : public QWidget
{
    Q_OBJECT
public:
    explicit LevelMeter(QWidget *parent = nullptr);
    void setLevels(float left, float right);
    void reset();
    QSize sizeHint() const override { return {220, 26}; }

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;

private:
    float m_level[2] = {0, 0};
    float m_peak[2] = {0, 0};
    qint64 m_peakTime[2] = {0, 0};
    bool m_clip = false;
    QElapsedTimer m_clock;
};

} // namespace mt::audio
