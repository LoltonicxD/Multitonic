#pragma once

#include "tools/editor/EditProject.h"

#include <QPointer>
#include <QWidget>

class QScrollBar;

namespace mt::editor {

class MediaPool;

struct Selection
{
    enum Type { None, Video, Text, Audio, Transition, Subtitle };
    Type type = None;
    QString id; // pour une transition : identifiant du clip qui la précède

    bool isNone() const { return type == None || id.isEmpty(); }
    bool operator==(const Selection &o) const { return type == o.type && id == o.id; }
    bool operator!=(const Selection &o) const { return !(*this == o); }
};

// Timeline à quatre pistes (textes, sous-titres, vidéo principale magnétique, audio), façon éditeur mobile :
// cliquer pour sélectionner, glisser pour déplacer, tirer les bords pour raccourcir.
class TimelineWidget : public QWidget
{
    Q_OBJECT
public:
    enum Track { TextTrack, VideoTrack, AudioTrack, SubtitleTrack };

    explicit TimelineWidget(MediaPool *media, QWidget *parent = nullptr);

    void setProject(const EditProject *project);
    void setPosition(double t, bool follow = false);
    double position() const { return m_position; }
    void setSelection(const Selection &s);
    Selection selection() const { return m_selection; }

    double pixelsPerSecond() const { return m_pps; }
    void setPixelsPerSecond(double pps, double anchorTime = -1);
    void zoomIn();
    void zoomOut();
    void zoomToFit();

    QSize sizeHint() const override { return {900, 262}; }
    QSize minimumSizeHint() const override { return {400, 250}; }

signals:
    void seekRequested(double t);
    void selectionChanged(const mt::editor::Selection &s);
    void videoMoved(const QString &id, int newIndex);
    void videoTrimmed(const QString &id, double in, double out);
    void textTimingChanged(const QString &id, double start, double duration);
    void subtitleTimingChanged(const QString &id, double start, double duration);
    void audioTimingChanged(const QString &id, double start, double in, double out);
    void filesDropped(const QStringList &paths, int track, double time, int insertIndex);
    void contextMenuRequested(const mt::editor::Selection &s, const QPoint &globalPos, double time);
    void zoomChanged(double pixelsPerSecond);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void leaveEvent(QEvent *) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *e) override;

private:
    enum class Edge { None, Left, Right };
    enum class Mode { Idle, Scrub, Press, Move, TrimLeft, TrimRight };
    struct Hit
    {
        Selection sel;
        Edge edge = Edge::None;
    };

    const EditProject &shown() const; // projet affiché (avec l'opération en cours)
    QRect trackRect(Track t) const;
    int xOf(double t) const;
    double timeAt(int x) const;
    // Rectangle d'affichage d'un clip vidéo (le recouvrement d'une transition est partagé au milieu).
    QRectF videoRect(const EditProject &p, int i) const;
    QRectF textRect(const TextClip &t, Track track = TextTrack) const;
    QRectF audioRect(const AudioClip &a) const;
    QRectF transitionBadge(const EditProject &p, int i) const;
    Hit hitTest(const QPoint &pos) const;
    double snap(double t, const QSet<QString> &ignoreIds, bool *snapped = nullptr) const;
    int videoInsertIndex(double t, const QString &ignoreId) const;
    void updateScrollRange();
    void updateDrag(const QPoint &pos);
    void finishDrag();
    void ensureVisible(double t);

    void paintRuler(QPainter &p);
    void paintVideoClip(QPainter &p, const EditProject &proj, int i, bool selected, bool ghost = false);
    void paintTextClip(QPainter &p, const TextClip &t, bool selected, bool subtitle = false);
    void paintAudioClip(QPainter &p, const AudioClip &a, bool selected);

    QPointer<MediaPool> m_media;
    const EditProject *m_project = nullptr;
    EditProject m_dragProject;
    bool m_dragging = false;
    QScrollBar *m_scroll;
    double m_pps = 60;
    double m_position = 0;
    Selection m_selection;
    Hit m_hover;

    Mode m_mode = Mode::Idle;
    Hit m_pressHit;
    QPoint m_pressPos;
    double m_pressTime = 0;
    int m_moveInsert = -1;
    double m_snapLine = -1;

    // Glisser-déposer de fichiers
    int m_dropTrack = -1;
    double m_dropTime = 0;
    int m_dropIndex = -1;
};

} // namespace mt::editor
