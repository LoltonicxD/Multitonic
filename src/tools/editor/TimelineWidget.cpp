#include "tools/editor/TimelineWidget.h"

#include "core/Format.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "tools/editor/MediaPool.h"

#include <QContextMenuEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSet>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace mt::editor {

namespace {

constexpr int kGutter = 46;
constexpr int kRulerH = 26;
constexpr int kGap = 6;
constexpr int kTextH = 30;
constexpr int kSubH = 24;
constexpr int kVideoH = 66;
constexpr int kAudioH = 42;
constexpr int kEdge = 7;
constexpr double kMinPps = 4;
constexpr double kMaxPps = 400;

QString rulerLabel(double t, double step)
{
    if (step < 1) {
        const int m = int(t) / 60;
        const double s = t - m * 60;
        return QStringLiteral("%1:%2").arg(m).arg(s, 4, 'f', 1, QChar('0'));
    }
    return fmt::duration(t <= 0 ? 0.001 : t).replace(QStringLiteral("--:--"), QStringLiteral("0:00"));
}

QColor videoColor()
{
    return theme::isDark() ? QColor(0x2A, 0x31, 0x45) : QColor(0xC9, 0xD1, 0xE4);
}

QColor audioColor()
{
    return QColor(0x14, 0xB8, 0xA6);
}

QColor textColor()
{
    return QColor(0xA7, 0x8B, 0xFA);
}

QColor selectionColor()
{
    return theme::isDark() ? QColor(Qt::white) : theme::accent;
}

} // namespace

TimelineWidget::TimelineWidget(MediaPool *media, QWidget *parent)
    : QWidget(parent), m_media(media), m_scroll(new QScrollBar(Qt::Horizontal, this))
{
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::ClickFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(m_scroll, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    if (m_media)
        connect(m_media, &MediaPool::entryChanged, this, qOverload<>(&QWidget::update));
}

void TimelineWidget::setProject(const EditProject *project)
{
    m_project = project;
    if (!m_dragging)
        m_mode = m_mode == Mode::Scrub ? Mode::Scrub : Mode::Idle;
    updateScrollRange();
    update();
}

const EditProject &TimelineWidget::shown() const
{
    static const EditProject empty;
    if (m_dragging)
        return m_dragProject;
    return m_project ? *m_project : empty;
}

void TimelineWidget::setPosition(double t, bool follow)
{
    if (std::abs(t - m_position) < 1e-9)
        return;
    m_position = t;
    if (follow)
        ensureVisible(t);
    update();
}

void TimelineWidget::ensureVisible(double t)
{
    const int x = xOf(t);
    const int right = width() - 30;
    if (x > right || x < kGutter)
        m_scroll->setValue(int(t * m_pps - (width() - kGutter) * 0.15));
}

void TimelineWidget::setSelection(const Selection &s)
{
    if (s == m_selection)
        return;
    m_selection = s;
    update();
}

void TimelineWidget::setPixelsPerSecond(double pps, double anchorTime)
{
    pps = std::clamp(pps, kMinPps, kMaxPps);
    if (std::abs(pps - m_pps) < 1e-9)
        return;
    const double anchor = anchorTime >= 0 ? anchorTime : m_position;
    const int anchorX = std::clamp(xOf(anchor), kGutter, width());
    m_pps = pps;
    updateScrollRange();
    m_scroll->setValue(int(anchor * m_pps - (anchorX - kGutter)));
    emit zoomChanged(m_pps);
    update();
}

void TimelineWidget::zoomIn()
{
    setPixelsPerSecond(m_pps * 1.4);
}

void TimelineWidget::zoomOut()
{
    setPixelsPerSecond(m_pps / 1.4);
}

void TimelineWidget::zoomToFit()
{
    const double d = std::max(5.0, m_project ? m_project->duration() : 0.0);
    setPixelsPerSecond((width() - kGutter - 60) / d, 0);
    m_scroll->setValue(0);
}

QRect TimelineWidget::trackRect(Track t) const
{
    const int y0 = kRulerH + kGap;
    switch (t) {
    case TextTrack: return {0, y0, width(), kTextH};
    case SubtitleTrack: return {0, y0 + kTextH + kGap, width(), kSubH};
    case VideoTrack: return {0, y0 + kTextH + kSubH + 2 * kGap, width(), kVideoH};
    case AudioTrack: return {0, y0 + kTextH + kSubH + kVideoH + 3 * kGap, width(), kAudioH};
    }
    return {};
}

int TimelineWidget::xOf(double t) const
{
    return kGutter + int(std::lround(t * m_pps)) - m_scroll->value();
}

double TimelineWidget::timeAt(int x) const
{
    return (x - kGutter + m_scroll->value()) / m_pps;
}

QRectF TimelineWidget::videoRect(const EditProject &p, int i) const
{
    const double dPrev = i > 0 ? p.transitionAfter(i - 1) : 0;
    const double dNext = p.transitionAfter(i);
    const double left = p.clipStart(i) + dPrev / 2, right = p.clipEnd(i) - dNext / 2;
    const QRect tr = trackRect(VideoTrack);
    return QRectF(kGutter + left * m_pps - m_scroll->value() + 1, tr.top() + 1, (right - left) * m_pps - 2,
                  tr.height() - 2);
}

QRectF TimelineWidget::textRect(const TextClip &t, Track track) const
{
    const QRect tr = trackRect(track);
    return QRectF(kGutter + t.start * m_pps - m_scroll->value() + 1, tr.top() + 1,
                  std::max(4.0, t.duration * m_pps - 2), tr.height() - 2);
}

QRectF TimelineWidget::audioRect(const AudioClip &a) const
{
    const QRect tr = trackRect(AudioTrack);
    return QRectF(kGutter + a.start * m_pps - m_scroll->value() + 1, tr.top() + 1,
                  std::max(4.0, a.length() * m_pps - 2), tr.height() - 2);
}

QRectF TimelineWidget::transitionBadge(const EditProject &p, int i) const
{
    const double t = p.clipEnd(i) - p.transitionAfter(i) / 2;
    const QRect tr = trackRect(VideoTrack);
    const double x = kGutter + t * m_pps - m_scroll->value();
    return QRectF(x - 10, tr.center().y() - 10, 20, 20);
}

TimelineWidget::Hit TimelineWidget::hitTest(const QPoint &pos) const
{
    Hit h;
    if (!m_project || pos.x() < kGutter)
        return h;
    const EditProject &p = *m_project;
    auto edgeOf = [&pos](const QRectF &r) {
        if (r.width() >= 3 * kEdge) {
            if (pos.x() - r.left() <= kEdge)
                return Edge::Left;
            if (r.right() - pos.x() <= kEdge)
                return Edge::Right;
        }
        return Edge::None;
    };
    if (trackRect(VideoTrack).contains(pos)) {
        for (int i = 0; i + 1 < p.video.size(); ++i)
            if (transitionBadge(p, i).adjusted(-2, -2, 2, 2).contains(pos))
                return {{Selection::Transition, p.video.at(i).id}, Edge::None};
        for (int i = 0; i < p.video.size(); ++i) {
            const QRectF r = videoRect(p, i);
            if (r.contains(pos))
                return {{Selection::Video, p.video.at(i).id}, edgeOf(r)};
        }
    } else if (trackRect(TextTrack).contains(pos)) {
        for (int i = p.texts.size() - 1; i >= 0; --i) {
            const QRectF r = textRect(p.texts.at(i));
            if (r.contains(pos))
                return {{Selection::Text, p.texts.at(i).id}, edgeOf(r)};
        }
    } else if (trackRect(SubtitleTrack).contains(pos)) {
        for (int i = p.subtitles.size() - 1; i >= 0; --i) {
            const QRectF r = textRect(p.subtitles.at(i), SubtitleTrack);
            if (r.contains(pos))
                return {{Selection::Subtitle, p.subtitles.at(i).id}, edgeOf(r)};
        }
    } else if (trackRect(AudioTrack).contains(pos)) {
        for (int i = p.audio.size() - 1; i >= 0; --i) {
            const QRectF r = audioRect(p.audio.at(i));
            if (r.contains(pos))
                return {{Selection::Audio, p.audio.at(i).id}, edgeOf(r)};
        }
    }
    return h;
}

double TimelineWidget::snap(double t, const QSet<QString> &ignore, bool *snapped) const
{
    if (snapped)
        *snapped = false;
    if (!m_project)
        return t;
    QVector<double> pts{0, m_position};
    const EditProject &p = *m_project;
    for (int i = 0; i < p.video.size(); ++i) {
        if (ignore.contains(p.video.at(i).id))
            continue;
        pts << p.clipStart(i) << p.clipEnd(i);
    }
    for (const TextClip &c : p.texts)
        if (!ignore.contains(c.id))
            pts << c.start << c.end();
    for (const AudioClip &c : p.audio)
        if (!ignore.contains(c.id))
            pts << c.start << c.end();
    for (const TextClip &c : p.subtitles)
        if (!ignore.contains(c.id))
            pts << c.start << c.end();
    const double threshold = 8 / m_pps;
    double best = t, bestDist = threshold;
    for (double v : pts) {
        const double d = std::abs(v - t);
        if (d < bestDist) {
            bestDist = d;
            best = v;
        }
    }
    if (snapped)
        *snapped = best != t;
    return best;
}

int TimelineWidget::videoInsertIndex(double t, const QString &ignoreId) const
{
    if (!m_project)
        return 0;
    int idx = 0;
    for (int i = 0; i < m_project->video.size(); ++i) {
        if (m_project->video.at(i).id == ignoreId)
            continue;
        const double center = (m_project->clipStart(i) + m_project->clipEnd(i)) / 2;
        if (center < t)
            ++idx;
    }
    return idx;
}

void TimelineWidget::updateScrollRange()
{
    const double duration = m_project ? std::max(m_project->duration(), shown().duration()) : 0;
    const int content = int((duration + 8) * m_pps);
    const int view = std::max(1, width() - kGutter);
    m_scroll->setRange(0, std::max(0, content - view));
    m_scroll->setPageStep(view);
    m_scroll->setSingleStep(40);
}

void TimelineWidget::resizeEvent(QResizeEvent *)
{
    m_scroll->setGeometry(kGutter, height() - 12, width() - kGutter, 12);
    updateScrollRange();
}

// ---------------------------------------------------------------------------
// Souris
// ---------------------------------------------------------------------------

void TimelineWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !m_project)
        return;
    const QPoint pos = e->position().toPoint();
    m_pressPos = pos;
    m_pressTime = timeAt(pos.x());
    if (pos.y() < kRulerH || pos.x() < kGutter) {
        m_mode = Mode::Scrub;
        emit seekRequested(std::max(0.0, m_pressTime));
        return;
    }
    const Hit hit = hitTest(pos);
    m_pressHit = hit;
    if (hit.sel.isNone()) {
        if (!m_selection.isNone()) {
            m_selection = {};
            emit selectionChanged(m_selection);
        }
        m_mode = Mode::Scrub;
        emit seekRequested(std::max(0.0, m_pressTime));
        update();
        return;
    }
    if (hit.sel != m_selection) {
        m_selection = hit.sel;
        emit selectionChanged(m_selection);
    }
    if (hit.sel.type == Selection::Transition) {
        m_mode = Mode::Idle;
    } else if (hit.edge != Edge::None) {
        m_mode = hit.edge == Edge::Left ? Mode::TrimLeft : Mode::TrimRight;
        m_dragProject = *m_project;
        m_dragging = true;
    } else {
        m_mode = Mode::Press;
    }
    update();
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    switch (m_mode) {
    case Mode::Scrub:
        emit seekRequested(std::max(0.0, timeAt(pos.x())));
        return;
    case Mode::Press:
        if ((pos - m_pressPos).manhattanLength() > 4) {
            m_mode = Mode::Move;
            m_dragProject = *m_project;
            m_dragging = true;
            updateDrag(pos);
        }
        return;
    case Mode::Move:
    case Mode::TrimLeft:
    case Mode::TrimRight:
        updateDrag(pos);
        return;
    case Mode::Idle:
        break;
    }
    const Hit h = hitTest(pos);
    if (h.sel != m_hover.sel || h.edge != m_hover.edge) {
        m_hover = h;
        update();
    }
    if (pos.y() < kRulerH)
        setCursor(Qt::PointingHandCursor);
    else if (h.edge != Edge::None)
        setCursor(Qt::SizeHorCursor);
    else if (!h.sel.isNone())
        setCursor(Qt::PointingHandCursor);
    else
        unsetCursor();
}

void TimelineWidget::updateDrag(const QPoint &pos)
{
    if (!m_project)
        return;
    const EditProject &orig = *m_project;
    m_dragProject = orig;
    m_snapLine = -1;
    const double delta = timeAt(pos.x()) - m_pressTime;
    const Selection &sel = m_pressHit.sel;
    const QSet<QString> self{sel.id};
    bool snapped = false;

    if (sel.type == Selection::Video) {
        const int i = orig.indexOfVideo(sel.id);
        if (i < 0)
            return;
        const VideoClip &c = orig.video.at(i);
        VideoClip &d = m_dragProject.video[i];
        if (m_mode == Mode::Move) {
            m_moveInsert = videoInsertIndex(timeAt(pos.x()), sel.id);
        } else if (m_mode == Mode::TrimLeft) {
            if (c.kind == MediaKind::Image) {
                d.out = std::clamp(c.out - delta, EditProject::kMinClip, 3600.0);
            } else {
                d.in = std::clamp(c.in + delta * c.speed, 0.0, c.out - EditProject::kMinClip * c.speed);
            }
        } else if (m_mode == Mode::TrimRight) {
            const double edge = snap(orig.clipEnd(i) + delta, self, &snapped);
            const double dt = edge - orig.clipEnd(i);
            if (snapped)
                m_snapLine = edge;
            if (c.kind == MediaKind::Image)
                d.out = std::clamp(c.out + dt, EditProject::kMinClip, 3600.0);
            else
                d.out = std::clamp(c.out + dt * c.speed, c.in + EditProject::kMinClip * c.speed, c.maxOut());
        }
    } else if (sel.type == Selection::Text || sel.type == Selection::Subtitle) {
        const bool sub = sel.type == Selection::Subtitle;
        const int i = sub ? orig.indexOfSubtitle(sel.id) : orig.indexOfText(sel.id);
        if (i < 0)
            return;
        const TextClip &c = sub ? orig.subtitles.at(i) : orig.texts.at(i);
        TextClip &d = sub ? m_dragProject.subtitles[i] : m_dragProject.texts[i];
        if (m_mode == Mode::Move) {
            double start = snap(c.start + delta, self, &snapped);
            if (snapped) {
                m_snapLine = start;
            } else {
                const double end = snap(c.end() + delta, self, &snapped);
                start = end - c.duration;
                if (snapped)
                    m_snapLine = end;
            }
            d.start = std::max(0.0, start);
        } else if (m_mode == Mode::TrimLeft) {
            const double start = std::clamp(snap(c.start + delta, self, &snapped), 0.0, c.end() - EditProject::kMinClip);
            if (snapped)
                m_snapLine = start;
            d.start = start;
            d.duration = c.end() - start;
        } else if (m_mode == Mode::TrimRight) {
            const double end = std::max(snap(c.end() + delta, self, &snapped), c.start + EditProject::kMinClip);
            if (snapped)
                m_snapLine = end;
            d.duration = end - c.start;
        }
    } else if (sel.type == Selection::Audio) {
        const int i = orig.indexOfAudio(sel.id);
        if (i < 0)
            return;
        const AudioClip &c = orig.audio.at(i);
        AudioClip &d = m_dragProject.audio[i];
        if (m_mode == Mode::Move) {
            double start = snap(c.start + delta, self, &snapped);
            if (snapped) {
                m_snapLine = start;
            } else {
                const double end = snap(c.end() + delta, self, &snapped);
                start = end - c.length();
                if (snapped)
                    m_snapLine = end;
            }
            d.start = std::max(0.0, start);
        } else if (m_mode == Mode::TrimLeft) {
            double start = snap(c.start + delta, self, &snapped);
            double dt = start - c.start;
            dt = std::clamp(dt, std::max(-c.in, -c.start), c.length() - EditProject::kMinClip);
            if (snapped)
                m_snapLine = c.start + dt;
            d.start = c.start + dt;
            d.in = c.in + dt;
        } else if (m_mode == Mode::TrimRight) {
            const double end = snap(c.end() + delta, self, &snapped);
            if (snapped)
                m_snapLine = end;
            const double maxOut = c.sourceDuration > 0 ? c.sourceDuration : c.out;
            d.out = std::clamp(c.out + (end - c.end()), c.in + EditProject::kMinClip, maxOut);
        }
    }
    updateScrollRange();
    update();
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    if (m_dragging)
        finishDrag();
    m_mode = Mode::Idle;
    m_dragging = false;
    m_moveInsert = -1;
    m_snapLine = -1;
    updateScrollRange();
    update();
}

void TimelineWidget::finishDrag()
{
    if (!m_project)
        return;
    const Selection sel = m_pressHit.sel;
    const EditProject &orig = *m_project;
    const EditProject result = m_dragProject;
    const Mode mode = m_mode;
    const int insert = m_moveInsert;
    m_dragging = false;
    if (sel.type == Selection::Video) {
        const int i = orig.indexOfVideo(sel.id);
        if (i < 0)
            return;
        if (mode == Mode::Move) {
            if (insert >= 0 && insert != i)
                emit videoMoved(sel.id, insert);
        } else {
            const VideoClip &d = result.video.at(i);
            if (d.in != orig.video.at(i).in || d.out != orig.video.at(i).out)
                emit videoTrimmed(sel.id, d.in, d.out);
        }
    } else if (sel.type == Selection::Text) {
        const int i = orig.indexOfText(sel.id);
        if (i >= 0) {
            const TextClip &d = result.texts.at(i);
            if (d.start != orig.texts.at(i).start || d.duration != orig.texts.at(i).duration)
                emit textTimingChanged(sel.id, d.start, d.duration);
        }
    } else if (sel.type == Selection::Subtitle) {
        const int i = orig.indexOfSubtitle(sel.id);
        if (i >= 0) {
            const TextClip &d = result.subtitles.at(i);
            if (d.start != orig.subtitles.at(i).start || d.duration != orig.subtitles.at(i).duration)
                emit subtitleTimingChanged(sel.id, d.start, d.duration);
        }
    } else if (sel.type == Selection::Audio) {
        const int i = orig.indexOfAudio(sel.id);
        if (i >= 0) {
            const AudioClip &d = result.audio.at(i);
            const AudioClip &o = orig.audio.at(i);
            if (d.start != o.start || d.in != o.in || d.out != o.out)
                emit audioTimingChanged(sel.id, d.start, d.in, d.out);
        }
    }
}

void TimelineWidget::mouseDoubleClickEvent(QMouseEvent *e)
{
    // Double-clic sur le vide : place la tête de lecture.
    if (hitTest(e->position().toPoint()).sel.isNone())
        emit seekRequested(std::max(0.0, timeAt(e->position().toPoint().x())));
}

void TimelineWidget::wheelEvent(QWheelEvent *e)
{
    const QPoint angle = e->angleDelta();
    if (e->modifiers() & Qt::ControlModifier) {
        const double steps = angle.y() / 120.0;
        setPixelsPerSecond(m_pps * std::pow(1.18, steps), timeAt(int(e->position().x())));
    } else {
        const QPoint px = e->pixelDelta();
        int dx = 0;
        if (!px.isNull())
            dx = std::abs(px.x()) > std::abs(px.y()) ? -px.x() : -px.y();
        else
            dx = std::abs(angle.x()) > std::abs(angle.y()) ? -angle.x() : -angle.y();
        m_scroll->setValue(m_scroll->value() + dx);
    }
    e->accept();
}

void TimelineWidget::contextMenuEvent(QContextMenuEvent *e)
{
    const Hit h = hitTest(e->pos());
    if (!h.sel.isNone() && h.sel != m_selection) {
        m_selection = h.sel;
        emit selectionChanged(m_selection);
        update();
    }
    emit contextMenuRequested(h.sel, e->globalPos(), std::max(0.0, timeAt(e->pos().x())));
}

void TimelineWidget::leaveEvent(QEvent *)
{
    m_hover = {};
    update();
}

// ---------------------------------------------------------------------------
// Glisser-déposer de fichiers
// ---------------------------------------------------------------------------

void TimelineWidget::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls()) {
        e->acceptProposedAction();
        dragMoveEvent(static_cast<QDragMoveEvent *>(e));
    }
}

void TimelineWidget::dragMoveEvent(QDragMoveEvent *e)
{
    if (!e->mimeData()->hasUrls())
        return;
    const QPoint pos = e->position().toPoint();
    m_dropTime = std::max(0.0, timeAt(pos.x()));
    m_dropTrack = pos.y() >= trackRect(AudioTrack).top() - kGap / 2 ? AudioTrack : VideoTrack;
    m_dropIndex = videoInsertIndex(m_dropTime, {});
    e->acceptProposedAction();
    update();
}

void TimelineWidget::dragLeaveEvent(QDragLeaveEvent *)
{
    m_dropTrack = -1;
    update();
}

void TimelineWidget::dropEvent(QDropEvent *e)
{
    QStringList paths;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    const int track = m_dropTrack;
    m_dropTrack = -1;
    update();
    if (paths.isEmpty())
        return;
    e->acceptProposedAction();
    emit filesDropped(paths, track, m_dropTime, m_dropIndex);
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

void TimelineWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), theme::surface);
    const EditProject &proj = shown();

    // Pistes
    const struct
    {
        Track track;
        const char *icon;
        QString tip;
    } tracks[] = {{TextTrack, "type", tr("Textes")},
                  {SubtitleTrack, "captions", tr("Sous-titres")},
                  {VideoTrack, "film", tr("Vidéo")},
                  {AudioTrack, "music", tr("Audio")}};
    for (const auto &t : tracks) {
        const QRect r = trackRect(t.track);
        p.fillRect(QRect(kGutter, r.top(), width() - kGutter, r.height()), theme::background);
        const int icon = t.track == SubtitleTrack ? 16 : 18;
        p.drawPixmap(QPoint((kGutter - icon) / 2, r.center().y() - icon / 2), icons::pixmap(t.icon, theme::textMuted, icon));
    }

    p.save();
    p.setClipRect(QRect(kGutter, 0, width() - kGutter, height()));

    if (proj.video.isEmpty()) {
        p.setPen(theme::textMuted);
        p.drawText(trackRect(VideoTrack).adjusted(kGutter + 12, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   tr("Glissez des vidéos ou des images ici, ou double-cliquez un média à gauche."));
    }

    // Clips vidéo
    const bool movingVideo = m_dragging && m_mode == Mode::Move && m_pressHit.sel.type == Selection::Video;
    for (int i = 0; i < proj.video.size(); ++i) {
        const bool sel = m_selection.type == Selection::Video && m_selection.id == proj.video.at(i).id;
        const bool dimmed = movingVideo && proj.video.at(i).id == m_pressHit.sel.id;
        p.setOpacity(dimmed ? 0.35 : 1.0);
        paintVideoClip(p, proj, i, sel);
    }
    p.setOpacity(1);
    // Pastilles de transition entre les clips
    for (int i = 0; i + 1 < proj.video.size(); ++i) {
        const QRectF b = transitionBadge(proj, i);
        const bool has = proj.transitionAfter(i) > 0;
        const bool sel = m_selection.type == Selection::Transition && m_selection.id == proj.video.at(i).id;
        const bool hover = m_hover.sel.type == Selection::Transition && m_hover.sel.id == proj.video.at(i).id;
        p.setPen(QPen(sel ? selectionColor() : theme::border, sel ? 2 : 1));
        p.setBrush(has ? theme::accent : (hover ? theme::surfaceRaised : theme::surface));
        p.drawRoundedRect(b, 5, 5);
        p.drawPixmap(b.toRect().adjusted(3, 3, -3, -3), icons::pixmap("blend", has ? QColor(Qt::white) : theme::textMuted, 14));
    }

    // Textes et audio
    for (const TextClip &t : proj.texts)
        paintTextClip(p, t, m_selection.type == Selection::Text && m_selection.id == t.id);
    for (const TextClip &t : proj.subtitles)
        paintTextClip(p, t, m_selection.type == Selection::Subtitle && m_selection.id == t.id, true);
    if (proj.subtitles.isEmpty() && !proj.video.isEmpty()) {
        p.setPen(theme::textMuted);
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 0.85);
        p.setFont(f);
        p.drawText(trackRect(SubtitleTrack).adjusted(kGutter + 12, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   tr("Cliquez sur « Sous-titres auto » pour sous-titrer la vidéo d'après le son."));
        p.setFont(font());
    }
    for (const AudioClip &a : proj.audio)
        paintAudioClip(p, a, m_selection.type == Selection::Audio && m_selection.id == a.id);

    // Déplacement d'un clip vidéo : fantôme sous la souris et point d'insertion.
    if (movingVideo) {
        const int i = proj.indexOfVideo(m_pressHit.sel.id);
        if (i >= 0) {
            const QRectF r = videoRect(proj, i);
            const QPoint cursor = mapFromGlobal(QCursor::pos());
            const double dx = cursor.x() - m_pressPos.x();
            p.save();
            p.translate(dx, -6);
            p.setOpacity(0.85);
            paintVideoClip(p, proj, i, true, true);
            p.restore();
            Q_UNUSED(r)
            // Position d'insertion : début du clip qui suivra, ou fin du dernier.
            QVector<int> others;
            for (int k = 0; k < proj.video.size(); ++k)
                if (k != i)
                    others << k;
            double x = kGutter;
            if (m_moveInsert < others.size())
                x = videoRect(proj, others[m_moveInsert]).left() - 2;
            else if (!others.isEmpty())
                x = videoRect(proj, others.last()).right() + 2;
            const QRect tr = trackRect(VideoTrack);
            p.fillRect(QRectF(x - 2, tr.top() - 3, 4, tr.height() + 6), theme::accentAlt);
        }
    }

    // Dépôt de fichiers
    if (m_dropTrack >= 0) {
        const QRect tr = trackRect(Track(m_dropTrack));
        double x = xOf(m_dropTime);
        if (m_dropTrack == VideoTrack && m_project) {
            if (m_dropIndex < m_project->video.size())
                x = videoRect(*m_project, m_dropIndex).left() - 2;
            else if (!m_project->video.isEmpty())
                x = videoRect(*m_project, m_project->video.size() - 1).right() + 2;
            else
                x = kGutter;
        }
        p.fillRect(QRectF(x - 2, tr.top() - 3, 4, tr.height() + 6), theme::accentAlt);
    }

    if (m_snapLine >= 0) {
        p.setPen(QPen(theme::warning, 1, Qt::DashLine));
        p.drawLine(QPointF(xOf(m_snapLine), kRulerH), QPointF(xOf(m_snapLine), trackRect(AudioTrack).bottom()));
    }
    p.restore();

    paintRuler(p);

    // Tête de lecture
    const int x = xOf(m_position);
    if (x >= kGutter - 1) {
        const QColor c = theme::isDark() ? QColor(Qt::white) : theme::text;
        p.setPen(QPen(c, 2));
        p.drawLine(x, kRulerH - 4, x, trackRect(AudioTrack).bottom() + 2);
        QPainterPath head;
        head.moveTo(x - 6, 2);
        head.lineTo(x + 6, 2);
        head.lineTo(x + 6, kRulerH - 10);
        head.lineTo(x, kRulerH - 4);
        head.lineTo(x - 6, kRulerH - 10);
        head.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPath(head);
    }
}

void TimelineWidget::paintRuler(QPainter &p)
{
    const QRect r(kGutter, 0, width() - kGutter, kRulerH);
    p.fillRect(r, theme::surface);
    static const double steps[] = {0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600};
    double step = steps[std::size(steps) - 1];
    for (double s : steps)
        if (s * m_pps >= 70) {
            step = s;
            break;
        }
    const double t0 = std::floor(timeAt(kGutter) / step) * step;
    const double t1 = timeAt(width());
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.8);
    p.setFont(f);
    for (double t = std::max(0.0, t0); t <= t1; t += step) {
        const int x = xOf(t);
        p.setPen(theme::border);
        p.drawLine(x, kRulerH - 9, x, kRulerH - 1);
        for (int k = 1; k < 5; ++k) {
            const int xs = xOf(t + step * k / 5);
            p.drawLine(xs, kRulerH - 4, xs, kRulerH - 1);
        }
        p.setPen(theme::textMuted);
        p.drawText(QRect(x + 4, 2, 80, kRulerH - 10), Qt::AlignLeft | Qt::AlignVCenter, rulerLabel(t, step));
    }
    p.setPen(theme::border);
    p.drawLine(kGutter, kRulerH - 1, width(), kRulerH - 1);
}

void TimelineWidget::paintVideoClip(QPainter &p, const EditProject &proj, int i, bool selected, bool ghost)
{
    const VideoClip &c = proj.video.at(i);
    const QRectF r = videoRect(proj, i);
    if (r.right() < kGutter || r.left() > width())
        return;
    QPainterPath shape;
    shape.addRoundedRect(r, 7, 7);
    p.save();
    p.setClipPath(shape, Qt::IntersectClip);
    p.fillRect(r, videoColor());

    // Pellicule
    const MediaEntry *media = m_media ? m_media->entry(c.path) : nullptr;
    if (media && !media->strip.isEmpty()) {
        const double tileW = r.height() * 16.0 / 9.0;
        const double start = proj.clipStart(i);
        const double firstVisible = std::max(r.left(), double(kGutter) - tileW);
        int k = std::max(0, int((firstVisible - r.left()) / tileW));
        for (double x = r.left() + k * tileW; x < r.right() && x < width(); x += tileW, ++k) {
            const double tl = (x + tileW / 2 - kGutter + m_scroll->value()) / m_pps; // instant timeline
            const double src = std::clamp(c.in + (tl - start) * c.speed, c.in, c.out);
            const QImage img = m_media->stripFrame(c.path, src);
            if (!img.isNull())
                p.drawImage(QRectF(x, r.top(), tileW, r.height()), img);
        }
    }
    // Bandeau d'informations
    QLinearGradient g(r.topLeft(), QPointF(r.left(), r.top() + 26));
    g.setColorAt(0, QColor(0, 0, 0, 170));
    g.setColorAt(1, QColor(0, 0, 0, 0));
    p.fillRect(QRectF(r.left(), r.top(), r.width(), 26), g);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.82);
    f.setBold(true);
    p.setFont(f);
    QStringList badges;
    if (std::abs(c.speed - 1) > 1e-3)
        badges << QStringLiteral("%1×").arg(QLocale().toString(c.speed, 'g', 3));
    if (!c.color.isIdentity())
        badges << QStringLiteral("◐");
    if (!c.effects.isEmpty())
        badges << QStringLiteral("FX %1").arg(c.effects.size());
    if (zoom::isActive(c.zoomKeys))
        badges << QStringLiteral("ZOOM");
    const bool silent = c.muted || (c.kind != MediaKind::Image && !c.hasAudio);
    const QString name = QFileInfo(c.path).completeBaseName();
    const QString label = fmt::duration(c.length()) + QStringLiteral("  ") + name;
    p.setPen(Qt::white);
    const QRectF tr(r.left() + 7, r.top() + 3, r.width() - 14, 16);
    const QString badgeText = badges.join(QStringLiteral("  "));
    p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
               p.fontMetrics().elidedText(label, Qt::ElideRight,
                                          int(tr.width() - p.fontMetrics().horizontalAdvance(badgeText) - (silent ? 26 : 8))));
    QRectF badgeArea = tr;
    if (silent && tr.width() > 40) {
        p.drawPixmap(QRectF(tr.right() - 14, tr.top() + 1, 14, 14).toRect(), icons::pixmap("volume-x", Qt::white, 14));
        badgeArea.setRight(tr.right() - 18);
    }
    if (!badgeText.isEmpty())
        p.drawText(badgeArea, Qt::AlignRight | Qt::AlignVCenter, badgeText);
    // Images clés de zoom : losanges en bas du clip.
    if (zoom::isActive(c.zoomKeys)) {
        const double x0 = kGutter + proj.clipStart(i) * m_pps - m_scroll->value();
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(QColor(0xFA, 0xCC, 0x15));
        for (const ZoomKey &k : c.zoomKeys) {
            const QPointF pt(x0 + k.time * m_pps, r.bottom() - 7);
            QPolygonF d;
            d << QPointF(pt.x(), pt.y() - 4) << QPointF(pt.x() + 4, pt.y()) << QPointF(pt.x(), pt.y() + 4)
              << QPointF(pt.x() - 4, pt.y());
            p.drawPolygon(d);
        }
    }
    if (media && media->failed) {
        p.fillRect(r, QColor(248, 113, 113, 90));
        p.drawText(r.adjusted(8, 18, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, media->error);
    }
    p.restore();

    if (selected || ghost) {
        p.setPen(QPen(selectionColor(), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 7, 7);
        // Poignées de rognage
        p.setPen(Qt::NoPen);
        p.setBrush(selectionColor());
        p.drawRoundedRect(QRectF(r.left() + 1, r.top() + r.height() / 2 - 10, 5, 20), 2, 2);
        p.drawRoundedRect(QRectF(r.right() - 6, r.top() + r.height() / 2 - 10, 5, 20), 2, 2);
    } else {
        p.setPen(QPen(QColor(0, 0, 0, 90), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 7, 7);
    }
}

void TimelineWidget::paintTextClip(QPainter &p, const TextClip &t, bool selected, bool subtitle)
{
    const QRectF r = textRect(t, subtitle ? SubtitleTrack : TextTrack);
    if (r.right() < kGutter || r.left() > width())
        return;
    QColor fill = subtitle ? QColor(0xF5, 0x9E, 0x0B) : textColor();
    fill.setAlpha(selected ? 230 : 170);
    p.setPen(selected ? QPen(selectionColor(), 2) : Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(r, 6, 6);
    p.setPen(Qt::white);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.85);
    f.setBold(true);
    p.setFont(f);
    const QRectF area = r.adjusted(8, 0, -8, 0);
    QString s = t.text.simplified();
    if (s.isEmpty())
        s = tr("(texte vide)");
    p.drawText(area, Qt::AlignVCenter | Qt::AlignLeft,
               p.fontMetrics().elidedText(subtitle ? s : QStringLiteral("T  ") + s, Qt::ElideRight, int(area.width())));
}

void TimelineWidget::paintAudioClip(QPainter &p, const AudioClip &a, bool selected)
{
    const QRectF r = audioRect(a);
    if (r.right() < kGutter || r.left() > width())
        return;
    QPainterPath shape;
    shape.addRoundedRect(r, 6, 6);
    p.save();
    p.setClipPath(shape, Qt::IntersectClip);
    QColor fill = audioColor();
    fill.setAlpha(70);
    p.fillRect(r, fill);
    // Forme d'onde
    const MediaEntry *media = m_media ? m_media->entry(a.path) : nullptr;
    if (media && !media->peaks.isEmpty()) {
        QColor wave = audioColor().lighter(130);
        wave.setAlpha(220);
        p.setPen(QPen(wave, 1));
        const double mid = r.center().y() + 5;
        const double amp = (r.height() - 16) / 2 * std::min(1.0, a.volume);
        const int x0 = std::max(int(r.left()), kGutter), x1 = std::min(int(r.right()), width());
        for (int x = x0; x < x1; x += 2) {
            const double src = a.in + (timeAt(x) - a.start);
            const int idx = int(src * MediaPool::kPeaksPerSecond);
            if (idx < 0 || idx >= media->peaks.size())
                continue;
            // Les fondus sont visibles sur la forme d'onde.
            double gain = 1;
            const double local = timeAt(x) - a.start;
            if (a.fadeIn > 0 && local < a.fadeIn)
                gain = local / a.fadeIn;
            if (a.fadeOut > 0 && local > a.length() - a.fadeOut)
                gain = std::min(gain, (a.length() - local) / a.fadeOut);
            const double h = std::max(0.5, media->peaks[idx] * amp * std::max(0.0, gain));
            p.drawLine(QPointF(x, mid - h), QPointF(x, mid + h));
        }
    }
    p.setPen(Qt::white);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.8);
    f.setBold(true);
    p.setFont(f);
    const QRectF tr(r.left() + 7, r.top() + 2, r.width() - 14, 14);
    p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
               p.fontMetrics().elidedText(QStringLiteral("♪  ") + QFileInfo(a.path).completeBaseName(),
                                          Qt::ElideRight, int(tr.width())));
    p.restore();
    p.setPen(selected ? QPen(selectionColor(), 2) : QPen(audioColor(), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
}

} // namespace mt::editor
