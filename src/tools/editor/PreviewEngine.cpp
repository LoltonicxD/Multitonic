#include "tools/editor/PreviewEngine.h"

#include "core/FFmpeg.h"
#include "tools/editor/AudioPlayer.h"
#include "tools/editor/ColorLut.h"
#include "tools/editor/RenderGraph.h"
#include "tools/editor/TextRenderer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

constexpr int kMaxStills = 64;
constexpr int kMaxQueuedFrames = 120;
constexpr double kPrestart = 0.9; // secondes d'avance pour lancer le clip suivant

QImage fromRaw(const char *data, const QSize &size)
{
    return QImage(reinterpret_cast<const uchar *>(data), size.width(), size.height(), size.width() * 4,
                  QImage::Format_RGBA8888)
        .copy();
}

} // namespace

// ---------------------------------------------------------------------------
// ClipStream
// ---------------------------------------------------------------------------

ClipStream::ClipStream(const VideoClip &clip, const QSize &frame, double fps, double origin, double sourceTime,
                       double maxSeconds, QObject *parent)
    : QObject(parent), m_clipId(clip.id), m_frame(frame), m_fps(fps), m_origin(origin)
{
    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty()) {
        m_failed = true;
        return;
    }
    m_process = new QProcess(this);
    m_process->setReadChannel(QProcess::StandardOutput);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &ClipStream::read);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            m_failed = true;
    });
    m_process->start(program, render::clipFrameArguments(clip, frame, fps, sourceTime, false, maxSeconds));
}

ClipStream::~ClipStream()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(300);
    }
}

void ClipStream::read()
{
    if (!m_process)
        return;
    m_buffer += m_process->readAllStandardOutput();
    const qsizetype frameBytes = qsizetype(m_frame.width()) * m_frame.height() * 4;
    qsizetype offset = 0;
    while (m_buffer.size() - offset >= frameBytes) {
        m_queue.emplace_back(m_origin + double(m_index) / m_fps, fromRaw(m_buffer.constData() + offset, m_frame));
        ++m_index;
        offset += frameBytes;
    }
    if (offset > 0)
        m_buffer.remove(0, offset);
    while (m_queue.size() > size_t(kMaxQueuedFrames))
        m_queue.pop_front();
}

QImage ClipStream::frameAt(double t)
{
    const double half = 0.5 / m_fps;
    while (!m_queue.empty() && m_queue.front().first <= t + half) {
        m_current = std::move(m_queue.front().second);
        m_queue.pop_front();
        ++m_serial;
    }
    return m_current;
}

// ---------------------------------------------------------------------------
// PreviewEngine
// ---------------------------------------------------------------------------

PreviewEngine::PreviewEngine(QObject *parent) : QObject(parent), m_audio(std::make_unique<AudioPlayer>())
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(8);
    connect(&m_timer, &QTimer::timeout, this, &PreviewEngine::tick);
}

PreviewEngine::~PreviewEngine()
{
    m_timer.stop();
    stopStreams();
    for (Grab &g : m_grabs)
        if (g.process) {
            g.process->disconnect(this);
            g.process->kill();
            g.process->waitForFinished(300);
        }
}

bool PreviewEngine::hasAudioOutput() const
{
    return AudioPlayer::isSupported();
}

QSize PreviewEngine::frameSize() const
{
    return m_project.frameSize(m_quality);
}

void PreviewEngine::setQuality(int shortSide)
{
    if (shortSide == m_quality)
        return;
    m_quality = shortSide;
    m_stills.clear();
    m_stillOrder.clear();
    m_raw.clear();
    if (m_playing)
        startPlayback();
    else
        requestStill();
}

QString PreviewEngine::videoSignature() const
{
    // Tout ce qui change les images brutes des clips (la couleur est appliquée à part).
    QJsonArray clips;
    for (const VideoClip &c : m_project.video) {
        QJsonObject o = c.toJson();
        o.remove("color");
        o.remove("volume");
        o.remove("muted");
        clips.append(o);
    }
    return QString::fromUtf8(QJsonDocument(clips).toJson(QJsonDocument::Compact)) + m_project.aspect
         + QString::number(m_project.fps);
}

QString PreviewEngine::audioSignature() const
{
    QJsonArray clips, audio;
    for (const VideoClip &c : m_project.video) {
        QJsonObject o = c.toJson();
        o.remove("color");
        o.remove("fit");
        o.remove("zoom");
        clips.append(o);
    }
    for (const AudioClip &a : m_project.audio)
        audio.append(a.toJson());
    return QString::fromUtf8(QJsonDocument(QJsonArray{clips, audio}).toJson(QJsonDocument::Compact));
}

void PreviewEngine::setProject(const EditProject &project)
{
    m_project = project;
    const QString vSig = videoSignature(), aSig = audioSignature();
    const bool videoChanged = vSig != m_videoSig, audioChanged = aSig != m_audioSig;
    m_videoSig = vSig;
    m_audioSig = aSig;
    const double end = m_project.duration();
    if (m_position > end)
        m_position = end;

    if (m_playing) {
        if (videoChanged || audioChanged) {
            m_position = std::min(m_position, m_project.videoDuration());
            startPlayback();
        }
        // Sinon (couleur, textes) : la prochaine image composée en tient compte.
        return;
    }
    requestStill();
}

void PreviewEngine::setCompareOriginal(bool original)
{
    if (original == m_compare)
        return;
    m_compare = original;
    if (!m_playing)
        requestStill();
}

void PreviewEngine::setHiddenText(const QString &id)
{
    if (id == m_hiddenText)
        return;
    m_hiddenText = id;
    if (!m_playing)
        requestStill();
}

void PreviewEngine::seek(double t)
{
    t = std::clamp(t, 0.0, std::max(0.0, m_project.duration()));
    m_position = t;
    emit positionChanged(t);
    if (m_playing)
        startPlayback();
    else
        requestStill();
}

void PreviewEngine::play()
{
    if (m_playing || m_project.video.isEmpty())
        return;
    if (m_position >= m_project.videoDuration() - 0.05)
        m_position = 0;
    m_playing = true;
    emit playingChanged(true);
    startPlayback();
}

void PreviewEngine::pause()
{
    if (!m_playing)
        return;
    m_playing = false;
    m_timer.stop();
    stopStreams();
    m_audio->stop();
    emit playingChanged(false);
    emit positionChanged(m_position);
    requestStill();
}

void PreviewEngine::togglePlay()
{
    if (m_playing)
        pause();
    else
        play();
}

void PreviewEngine::stopStreams()
{
    qDeleteAll(m_streams);
    m_streams.clear();
    m_shownSerial.clear();
}

void PreviewEngine::startPlayback()
{
    stopStreams();
    m_playOrigin = m_position;
    m_clock.start();
    m_audio->start(m_project, m_position, m_clock);
    m_lastTextCompose = -1;
    m_timer.start();
    tick();
}

void PreviewEngine::tick()
{
    if (!m_playing)
        return;
    const double now = m_playOrigin + m_clock.elapsed() / 1000.0;
    const double end = m_project.videoDuration();
    if (now >= end) {
        m_position = end;
        pause();
        return;
    }
    m_position = now;
    // Le son est produit par tranches : on relance la suivante à temps.
    if (now - m_playOrigin > AudioPlayer::kChunkSeconds - 1) {
        startPlayback();
        return;
    }

    const QVector<int> visible = m_project.clipsAt(now);
    QSet<QString> wanted;
    auto ensure = [&](int i, double origin) {
        const VideoClip &c = m_project.video.at(i);
        wanted.insert(c.id);
        if (m_streams.contains(c.id))
            return;
        const double src = m_project.sourceTime(i, origin);
        const double remaining = m_project.clipEnd(i) - origin + 0.5;
        m_streams.insert(c.id, new ClipStream(c, frameSize(), m_project.fps, origin, src, remaining, this));
    };
    for (int i : visible)
        ensure(i, std::max(now, m_project.clipStart(i)));
    if (!visible.isEmpty()) {
        const int next = visible.last() + 1;
        if (next < m_project.video.size() && now >= m_project.clipStart(next) - kPrestart)
            ensure(next, m_project.clipStart(next));
    }
    for (auto it = m_streams.begin(); it != m_streams.end();) {
        if (!wanted.contains(it.key())) {
            m_shownSerial.remove(it.key());
            delete it.value();
            it = m_streams.erase(it);
        } else {
            ++it;
        }
    }

    // Nouvelles images disponibles ?
    QHash<QString, QImage> frames;
    bool changed = false, missing = false;
    for (int i : visible) {
        const QString id = m_project.video.at(i).id;
        ClipStream *s = m_streams.value(id);
        QImage img = s ? s->frameAt(now) : QImage();
        if (img.isNull())
            img = m_raw.value(id);
        if (img.isNull()) {
            missing = true;
            continue;
        }
        if (s && m_shownSerial.value(id, -1) != s->serial()) {
            m_shownSerial.insert(id, s->serial());
            changed = true;
        }
        frames.insert(id, img);
    }
    // Textes animés ou apparaissant : recomposer régulièrement même si l'image n'a pas changé.
    bool textsActive = false;
    for (const TextClip &t : m_project.texts)
        textsActive |= now >= t.start - 0.05 && now < t.end() + 0.05;
    if (textsActive && now - m_lastTextCompose >= 1.0 / m_project.fps)
        changed = true;

    if (changed && !missing) {
        compose(now, frames);
        m_lastTextCompose = now;
    }
    emit positionChanged(now);
}

QString PreviewEngine::stillKey(const VideoClip &clip, double sourceTime) const
{
    const QSize f = frameSize();
    const double t = clip.kind == MediaKind::Image ? 0 : std::round(sourceTime * 100) / 100;
    return QStringLiteral("%1|%2|%3|%4x%5|%6")
        .arg(clip.path)
        .arg(clip.fit == FitMode::Fill ? 1 : 0)
        .arg(clip.zoom, 0, 'f', 3)
        .arg(f.width())
        .arg(f.height())
        .arg(t, 0, 'f', 2);
}

void PreviewEngine::requestStill()
{
    if (m_playing)
        return;
    const double t = m_position;
    const QVector<int> visible = m_project.clipsAt(t);
    QHash<QString, QImage> frames;
    bool missing = false;
    for (int i : visible) {
        const VideoClip &c = m_project.video.at(i);
        // Un instant juste avant la fin du clip, pour obtenir une image valide.
        const double src = std::min(m_project.sourceTime(i, t), std::max(c.in, c.out - 0.5 / m_project.fps));
        const QString key = stillKey(c, src);
        const QImage img = m_stills.value(key);
        if (!img.isNull()) {
            frames.insert(c.id, img);
            continue;
        }
        missing = true;
        startGrab(i, key);
        // En attendant, l'image précédente du même clip évite un écran noir.
        if (const QImage prev = m_raw.value(c.id); !prev.isNull() && prev.size() == frameSize())
            frames.insert(c.id, prev);
    }
    if (!missing || frames.size() == visible.size())
        compose(t, frames);
}

void PreviewEngine::startGrab(int clipIndex, const QString &key)
{
    const VideoClip clip = m_project.video.at(clipIndex);
    Grab &g = m_grabs[clip.id];
    if (g.process)
        return; // une extraction est déjà en cours pour ce clip : on relancera à sa fin
    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty()) {
        emit problem(tr("FFmpeg est introuvable : l'aperçu est indisponible."));
        return;
    }
    const double src = key.section('|', -1).toDouble();
    const QSize size = frameSize();
    auto *process = new QProcess(this);
    g.process = process;
    g.key = key;
    connect(process, &QProcess::finished, this, [this, process, key, size, id = clip.id](int code) {
        const QByteArray out = process->readAllStandardOutput();
        process->deleteLater();
        m_grabs.remove(id);
        const qsizetype bytes = qsizetype(size.width()) * size.height() * 4;
        if (code == 0 && out.size() >= bytes) {
            m_stills.insert(key, fromRaw(out.constData(), size));
            m_stillOrder.removeAll(key);
            m_stillOrder.append(key);
            while (m_stillOrder.size() > kMaxStills)
                m_stills.remove(m_stillOrder.takeFirst());
        } else if (code != 0) {
            emit problem(tr("Impossible de lire une image de ce clip."));
            // Image noire pour ne pas réessayer en boucle.
            QImage black(size, QImage::Format_RGBA8888);
            black.fill(Qt::black);
            m_stills.insert(key, black);
            m_stillOrder.append(key);
        }
        requestStill();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, id = clip.id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        process->deleteLater();
        m_grabs.remove(id);
        emit problem(tr("Impossible de lancer FFmpeg pour l'aperçu."));
    });
    process->start(program, render::clipFrameArguments(clip, size, m_project.fps, src, true));
}

void PreviewEngine::applyGrade(QImage &image, const ColorGrade &grade)
{
    if (grade.isIdentity())
        return;
    static QHash<QString, std::shared_ptr<const CubeLut>> cache;
    static QStringList order;
    const QString key = QString::fromUtf8(QJsonDocument(grade.toJson()).toJson(QJsonDocument::Compact));
    std::shared_ptr<const CubeLut> lut = cache.value(key);
    if (!lut) {
        lut = bakeGrade(grade, 33);
        if (!lut)
            return;
        cache.insert(key, lut);
        order.append(key);
        while (order.size() > 48)
            cache.remove(order.takeFirst());
    }
    lut->applyTo(image);
}

void PreviewEngine::compose(double t, const QHash<QString, QImage> &frames)
{
    const QSize size = frameSize();
    QImage canvas(size, QImage::Format_RGB32);
    canvas.fill(Qt::black);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const QVector<int> visible = m_project.clipsAt(t);
    QVector<QImage> graded;
    for (int i : visible) {
        const VideoClip &c = m_project.video.at(i);
        QImage img = frames.value(c.id);
        if (img.isNull()) {
            img = QImage(size, QImage::Format_RGBA8888);
            img.fill(Qt::black);
        } else {
            m_raw.insert(c.id, img);
            if (img.size() != size)
                img = img.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        if (!m_compare) {
            img = img.convertToFormat(QImage::Format_RGBX8888);
            applyGrade(img, c.color);
        }
        graded.append(img);
    }
    if (graded.size() == 1) {
        p.drawImage(0, 0, graded.first());
    } else if (graded.size() == 2) {
        const int a = visible.first();
        const double d = m_project.transitionAfter(a);
        const double progress = d > 0 ? std::clamp((t - m_project.clipStart(a + 1)) / d, 0.0, 1.0) : 1.0;
        drawTransition(p, graded[0], graded[1], progress, m_project.video.at(a).transition);
    }

    if (t <= m_project.videoDuration() + 1e-6) {
        for (const TextClip &txt : m_project.texts)
            if (txt.id != m_hiddenText && t >= txt.start && t < txt.end())
                text::paint(p, txt, size, t - txt.start);
    }
    p.end();
    m_frame = canvas;
    emit frameReady(canvas);
}

void PreviewEngine::drawTransition(QPainter &p, const QImage &a, const QImage &b, double x,
                                   const QString &type) const
{
    const int w = a.width(), h = a.height();
    auto smooth = [](double v) { return v * v * (3 - 2 * v); };
    if (type == QLatin1String("fadeblack") || type == QLatin1String("fadewhite")) {
        const QColor c = type == QLatin1String("fadeblack") ? Qt::black : Qt::white;
        if (x < 0.5) {
            p.drawImage(0, 0, a);
            p.setOpacity(smooth(x * 2));
        } else {
            p.drawImage(0, 0, b);
            p.setOpacity(smooth((1 - x) * 2));
        }
        p.fillRect(0, 0, w, h, c);
        p.setOpacity(1);
    } else if (type == QLatin1String("wipeleft")) {
        p.drawImage(0, 0, a);
        const int edge = int(w * (1 - x));
        p.drawImage(QRect(edge, 0, w - edge, h), b, QRect(edge, 0, w - edge, h));
    } else if (type == QLatin1String("wiperight")) {
        p.drawImage(0, 0, a);
        const int edge = int(w * x);
        p.drawImage(QRect(0, 0, edge, h), b, QRect(0, 0, edge, h));
    } else if (type == QLatin1String("slideleft")) {
        p.drawImage(int(-w * x), 0, a);
        p.drawImage(int(w * (1 - x)), 0, b);
    } else if (type == QLatin1String("slideright")) {
        p.drawImage(int(w * x), 0, a);
        p.drawImage(int(-w * (1 - x)), 0, b);
    } else if (type == QLatin1String("slideup")) {
        p.drawImage(0, int(-h * x), a);
        p.drawImage(0, int(h * (1 - x)), b);
    } else if (type == QLatin1String("circleopen")) {
        p.drawImage(0, 0, a);
        QPainterPath circle;
        const double r = std::hypot(w / 2.0, h / 2.0) * x;
        circle.addEllipse(QPointF(w / 2.0, h / 2.0), r, r);
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setClipPath(circle);
        p.drawImage(0, 0, b);
        p.restore();
    } else if (type == QLatin1String("zoomin")) {
        p.save();
        const double z = 1 + x;
        p.translate(w / 2.0, h / 2.0);
        p.scale(z, z);
        p.translate(-w / 2.0, -h / 2.0);
        p.drawImage(0, 0, a);
        p.restore();
        p.setOpacity(smooth(x));
        p.drawImage(0, 0, b);
        p.setOpacity(1);
    } else { // fondu enchaîné
        p.drawImage(0, 0, a);
        p.setOpacity(x);
        p.drawImage(0, 0, b);
        p.setOpacity(1);
    }
}

} // namespace mt::editor
