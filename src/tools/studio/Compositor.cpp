#include "tools/studio/Compositor.h"

#include "tools/studio/VideoFilters.h"

#include <QPainter>

#include <chrono>
#include <thread>
#include <cmath>

namespace mt::studio {

qint64 nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

QPainter::CompositionMode blendMode(const QString &b)
{
    if (b == QLatin1String("additive"))
        return QPainter::CompositionMode_Plus;
    if (b == QLatin1String("multiply"))
        return QPainter::CompositionMode_Multiply;
    if (b == QLatin1String("screen"))
        return QPainter::CompositionMode_Screen;
    if (b == QLatin1String("overlay"))
        return QPainter::CompositionMode_Overlay;
    if (b == QLatin1String("darken"))
        return QPainter::CompositionMode_Darken;
    if (b == QLatin1String("lighten"))
        return QPainter::CompositionMode_Lighten;
    return QPainter::CompositionMode_SourceOver;
}

namespace {

// Cache des images filtrées : évite de recalculer une incrustation sur une image inchangée.
struct FilterCacheEntry
{
    qint64 frameKey = 0;
    QString signature;
    QImage result;
};
QMutex g_filterCacheMutex;
QHash<QString, FilterCacheEntry> g_filterCache;

QString filterSignature(const QList<FilterInstance> &filters, bool *animated)
{
    QString sig;
    *animated = false;
    for (const FilterInstance &f : filters) {
        if (!f.enabled)
            continue;
        if (f.type == QLatin1String("scroll"))
            *animated = true;
        sig += f.id + QLatin1Char(':') + f.type + QLatin1Char(':') + QVariant(f.settings).toString();
        for (auto it = f.settings.cbegin(); it != f.settings.cend(); ++it)
            sig += it.key() + QLatin1Char('=') + it.value().toString() + QLatin1Char(';');
    }
    return sig;
}

QImage filtered(const RenderItem &item, const QImage &frame, double timeSec)
{
    bool hasEnabled = false;
    for (const FilterInstance &f : item.filters)
        hasEnabled |= f.enabled;
    if (!hasEnabled)
        return frame;
    bool animated = false;
    const QString sig = filterSignature(item.filters, &animated);
    if (!animated) {
        QMutexLocker lock(&g_filterCacheMutex);
        auto it = g_filterCache.constFind(item.itemId);
        if (it != g_filterCache.cend() && it->frameKey == frame.cacheKey() && it->signature == sig)
            return it->result;
    }
    const QImage out = applyVideoFilters(frame, item.filters, timeSec);
    if (!animated) {
        QMutexLocker lock(&g_filterCacheMutex);
        if (g_filterCache.size() > 256)
            g_filterCache.clear();
        g_filterCache.insert(item.itemId, {frame.cacheKey(), sig, out});
    }
    return out;
}

} // namespace

QImage renderScene(const RenderState &state, const QString &sceneId, const QSize &out, double timeSec, int depth)
{
    QImage img(out, QImage::Format_ARGB32_Premultiplied);
    img.fill(depth == 0 ? QColor(Qt::black) : QColor(Qt::transparent));
    const auto sit = state.scenes.constFind(sceneId);
    if (sit == state.scenes.cend() || !state.canvas.isValid())
        return img;
    QPainter p(&img);
    const double sx = double(out.width()) / state.canvas.width();
    const double sy = double(out.height()) / state.canvas.height();
    for (const RenderItem &item : sit->items) {
        QImage frame;
        if (!item.nestedScene.isEmpty()) {
            if (depth >= 4 || item.nestedScene == sceneId)
                continue;
            // La scène imbriquée est rendue à la taille du canevas (comme une source plein cadre).
            frame = renderScene(state, item.nestedScene, state.canvas, timeSec, depth + 1);
        } else if (item.source) {
            frame = item.source->frame();
        }
        if (frame.isNull())
            continue;
        frame = filtered(item, frame, timeSec);
        if (frame.isNull())
            continue;
        const ItemGeometry g = computeGeometry(item.transform, frame.size());
        QTransform m = g.toCanvas * QTransform::fromScale(sx, sy);
        p.save();
        p.setTransform(m);
        p.setRenderHint(QPainter::SmoothPixmapTransform, item.smooth);
        p.setRenderHint(QPainter::Antialiasing, std::fmod(std::fabs(item.transform.rotation), 90.0) > 0.01);
        p.setCompositionMode(blendMode(item.blend));
        if (g.clip)
            p.setClipRect(QRectF(QPointF(0, 0), g.box));
        QRectF target = g.drawRect;
        if (item.transform.flipH || item.transform.flipV) {
            p.translate(target.center());
            p.scale(item.transform.flipH ? -1 : 1, item.transform.flipV ? -1 : 1);
            p.translate(-target.center());
        }
        p.drawImage(target, frame, g.sourceRect);
        p.restore();
    }
    return img;
}

QImage renderProgram(const RenderState &state, const QSize &out, double timeSec, double *progress)
{
    if (progress)
        *progress = -1;
    if (!state.transitioning)
        return renderScene(state, state.program, out, timeSec);
    double pr = state.manualProgress;
    if (pr < 0) {
        const double dur = qMax(1, state.spec.durationMs) * 1e6;
        pr = state.spec.type == QLatin1String("cut") ? 1.0 : double(nowNs() - state.transitionStartNs) / dur;
    }
    pr = qBound(0.0, pr, 1.0);
    if (progress)
        *progress = pr;
    if (pr >= 1.0)
        return renderScene(state, state.to, out, timeSec);
    const QImage a = renderScene(state, state.from, out, timeSec);
    const QImage b = renderScene(state, state.to, out, timeSec);
    return blendTransition(a, b, state.spec, pr).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// ---------------------------------------------------------------------------

RenderThread::RenderThread(QObject *parent) : QThread(parent)
{
    setObjectName(QStringLiteral("StudioRender"));
    m_state = std::make_shared<RenderState>();
}

RenderThread::~RenderThread()
{
    stopRendering();
}

void RenderThread::setState(std::shared_ptr<const RenderState> state)
{
    QMutexLocker lock(&m_mutex);
    m_state = std::move(state);
}

std::shared_ptr<const RenderState> RenderThread::state() const
{
    QMutexLocker lock(&m_mutex);
    return m_state;
}

void RenderThread::setFrameRate(int num, int den)
{
    m_fpsNum = qMax(1, num);
    m_fpsDen = qMax(1, den);
    m_rateChanged = true;
}

void RenderThread::setPreviewFps(int fps)
{
    m_previewFps = qBound(1, fps, 120);
}

void RenderThread::stopRendering()
{
    m_stop = true;
    wait();
}

void RenderThread::run()
{
    using clock = std::chrono::steady_clock;
    m_stop = false;
    auto start = clock::now();
    qint64 index = 0;
    const qint64 t0 = nowNs();
    auto lastDisplay = clock::now() - std::chrono::seconds(1);
    auto fpsWindow = clock::now();
    int fpsCount = 0;
    qint64 notifiedTransition = 0;

    while (!m_stop) {
        if (m_rateChanged.exchange(false)) {
            start = clock::now();
            index = 0;
        }
        const double period = double(m_fpsDen) / m_fpsNum;
        const auto periodDur = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(period));
        const auto target = start + periodDur * index;
        // Attente par petites tranches pour rester réactif à l'arrêt.
        while (!m_stop && clock::now() < target)
            std::this_thread::sleep_for(std::min<clock::duration>(target - clock::now(), std::chrono::milliseconds(4)));
        if (m_stop)
            break;

        const auto state = this->state();
        const auto renderStart = clock::now();
        const double timeSec = (nowNs() - t0) / 1e9;
        double progress = -1;
        const QImage program = renderProgram(*state, state->canvas, timeSec, &progress);
        const double ms = std::chrono::duration<double, std::milli>(clock::now() - renderStart).count();
        m_avgRenderMs.store(m_avgRenderMs.load() * 0.95 + ms * 0.05);
        emit programFrame(program, index++);
        ++m_rendered;
        ++fpsCount;

        if (state->transitioning && progress >= 1.0 && notifiedTransition != state->transitionStartNs) {
            notifiedTransition = state->transitionStartNs;
            emit transitionReached(state->to);
        }

        // Retard : les images manquées sont dupliquées pour garder une cadence constante.
        const auto now = clock::now();
        while (start + periodDur * (index + 1) < now && !m_stop) {
            emit programFrame(program, index++);
            ++m_lagged;
            ++fpsCount;
        }

        if (now - lastDisplay >= std::chrono::milliseconds(1000 / qMax(1, m_previewFps.load()))) {
            lastDisplay = now;
            QImage preview;
            if (state->studioMode) {
                const int w = qMin(state->canvas.width(), m_previewWidth.load());
                const QSize ps(w, qMax(1, int(std::lround(double(w) * state->canvas.height() / state->canvas.width()))));
                preview = renderScene(*state, state->preview, ps, timeSec);
            }
            emit displayFrames(program, preview);
        }
        if (now - fpsWindow >= std::chrono::seconds(1)) {
            m_actualFps = fpsCount / std::chrono::duration<double>(now - fpsWindow).count();
            fpsCount = 0;
            fpsWindow = now;
        }
    }
}

} // namespace mt::studio
