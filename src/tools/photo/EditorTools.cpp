// Logique interactive des outils de l'éditeur photo (souris et clavier).
#include "tools/photo/Editor.h"

#include "tools/photo/Filters.h"
#include "tools/photo/ImageOps.h"

#include <QCoreApplication>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::photo {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

bool isPaintTool(ToolKind t)
{
    switch (t) {
    case ToolKind::Brush:
    case ToolKind::Pencil:
    case ToolKind::Eraser:
    case ToolKind::CloneStamp:
    case ToolKind::Healing:
    case ToolKind::Dodge:
    case ToolKind::Burn:
    case ToolKind::Sponge:
    case ToolKind::Blur:
    case ToolKind::Sharpen:
    case ToolKind::Smudge:
        return true;
    default:
        return false;
    }
}

inline float falloff(double d, double hardness)
{
    if (d >= 1)
        return 0;
    if (d <= hardness)
        return 1;
    const double t = (d - hardness) / std::max(1e-6, 1 - hardness);
    return float(1 - t * t * (3 - 2 * t));
}

QImage maskToArgb(const QImage &mask)
{
    QImage out(mask.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < mask.height(); ++y) {
        const uchar *s = mask.constScanLine(y);
        auto *d = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < mask.width(); ++x)
            d[x] = qRgba(s[x], s[x], s[x], 255);
    }
    return out;
}

QRgb lerpPremul(QRgb a, QRgb b, float k)
{
    auto l = [k](int p, int q) { return int(p + (q - p) * k + 0.5f); };
    return qRgba(l(qRed(a), qRed(b)), l(qGreen(a), qGreen(b)), l(qBlue(a), qBlue(b)), l(qAlpha(a), qAlpha(b)));
}

// Change la couleur en gardant l'alpha d'origine (transparence verrouillée).
QRgb recolorKeepAlpha(QRgb orig, QRgb colorUnpremul, float k)
{
    const QRgb u = qUnpremultiply(orig);
    auto l = [k](int p, int q) { return int(p + (q - p) * k + 0.5f); };
    return qPremultiply(qRgba(l(qRed(u), qRed(colorUnpremul)), l(qGreen(u), qGreen(colorUnpremul)), l(qBlue(u), qBlue(colorUnpremul)), qAlpha(orig)));
}

QRgb pixelAt(const QImage &img, int x, int y)
{
    if (x < 0 || y < 0 || x >= img.width() || y >= img.height())
        return 0;
    return reinterpret_cast<const QRgb *>(img.constScanLine(y))[x];
}

} // namespace

// ---------------------------------------------------------------------------
// Sélection
// ---------------------------------------------------------------------------

sel::Mode Editor::selectionModeFor(Qt::KeyboardModifiers mods) const
{
    const bool shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    if (shift && alt)
        return sel::Mode::Intersect;
    if (shift)
        return sel::Mode::Add;
    if (alt)
        return sel::Mode::Subtract;
    return sel::Mode(std::clamp(m_ws->settings().selectionMode, 0, 3));
}

void Editor::applySelectionShape(const QImage &shapeIn, Qt::KeyboardModifiers mods, const QString &name)
{
    QImage shape = shapeIn;
    if (m_ws->settings().feather > 0)
        shape = sel::feather(shape, m_ws->settings().feather);
    setSelection(sel::combine(m_doc.selection, shape, selectionModeFor(mods)), name);
}

void Editor::selectLayerAt(const QPointF &pos)
{
    const QPoint p = pos.toPoint();
    if (!m_doc.rect().contains(p))
        return;
    const auto all = m_doc.flatten();
    for (int i = int(all.size()) - 1; i >= 0; --i) {
        const Layer *l = all[i];
        if (!l->visible || l->isGroup() || l->type == LayerType::Adjustment)
            continue;
        const QImage c = m_compositor.content(*l, m_doc.size);
        if (!c.isNull() && qAlpha(pixelAt(c, p.x(), p.y())) > 10) {
            setActive(l->id);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Peinture
// ---------------------------------------------------------------------------

void Editor::beginStroke(const QPointF &pos, Qt::KeyboardModifiers mods)
{
    Q_UNUSED(mods)
    QString why;
    Layer *l = editableLayer(true, &why);
    if (!l) {
        emit message(why);
        return;
    }
    const ToolSettings &s = m_ws->settings();
    Stroke st;
    st.tool = m_ws->tool();
    st.layerId = l->id;
    st.mask = m_editMask && l->hasMask();
    if (st.mask) {
        st.orig = maskToArgb(l->mask);
        st.origin = {};
    } else {
        ensureCovers(*l, m_doc.rect());
        st.orig = l->image.copy();
        st.origin = l->offset;
    }
    st.alpha.assign(size_t(st.orig.width()) * st.orig.height(), 0.f);
    st.color = m_ws->foreground();
    if (st.tool == ToolKind::Eraser) {
        st.eraseToBackground = st.mask || l->lockAlpha;
        st.color = m_ws->background();
    }
    if (st.mask) {
        const int g = qGray(st.color.rgb());
        st.color = QColor(g, g, g);
    }
    if (st.tool == ToolKind::CloneStamp || st.tool == ToolKind::Healing) {
        if (!m_cloneSourceSet) {
            emit message(tr("Alt+clic pour choisir la zone à reproduire."));
            return;
        }
        if (!m_cloneOffsetSet || !s.aligned) {
            m_cloneOffset = m_cloneSource - pos;
            m_cloneOffsetSet = true;
        }
        st.cloneOffset = m_cloneOffset;
        if (st.mask)
            st.source = st.orig;
        else
            st.source = s.sampleMerged ? m_composite.copy() : renderLayerContent(*l, m_doc.size).copy();
        if (st.tool == ToolKind::Healing) {
            const double r = std::max(2.0, s.size / 5.0);
            st.blurredSource = ops::gaussianBlur(st.source, r);
            st.blurred = ops::gaussianBlur(st.orig, r);
        }
    } else if (st.tool == ToolKind::Blur) {
        st.blurred = ops::gaussianBlur(st.orig, std::max(1.5, s.size / 10.0));
    } else if (st.tool == ToolKind::Sharpen) {
        st.sharpened = applyFilter(QStringLiteral("unsharpMask"), st.orig, {{"amount", 180}, {"radius", 1.2}});
    }
    st.active = true;
    st.last = pos;
    m_stroke = st;
    if (st.tool != ToolKind::Smudge) {
        dab(pos);
        renderStrokeRect(m_stroke.dirty);
        refresh(m_stroke.dirty.translated(m_stroke.origin).adjusted(-1, -1, 1, 1));
        m_stroke.dirty = QRect();
    }
}

void Editor::strokeTo(const QPointF &pos)
{
    if (!m_stroke.active)
        return;
    const ToolSettings &s = m_ws->settings();
    const double spacing = std::max(1.0, s.size * std::max(1, s.spacing) / 100.0);
    QPointF last = m_stroke.last;
    QPointF d = pos - last;
    double dist = std::hypot(d.x(), d.y());
    QRect canvasDirty;
    while (dist >= spacing) {
        const QPointF next = last + d / dist * spacing;
        if (m_stroke.tool == ToolKind::Smudge)
            smudgeDab(last, next);
        else
            dab(next);
        last = next;
        d = pos - last;
        dist = std::hypot(d.x(), d.y());
    }
    m_stroke.last = last;
    if (m_stroke.dirty.isEmpty())
        return;
    if (m_stroke.tool != ToolKind::Smudge)
        renderStrokeRect(m_stroke.dirty);
    else if (m_stroke.mask) {
        // Le doigt travaille directement dans l'image de travail : recopie vers le masque.
        renderStrokeRect(m_stroke.dirty);
    }
    canvasDirty = m_stroke.dirty.translated(m_stroke.origin).adjusted(-1, -1, 1, 1);
    m_stroke.dirty = QRect();
    refresh(canvasDirty);
}

void Editor::dab(const QPointF &center)
{
    const ToolSettings &s = m_ws->settings();
    const double r = std::max(0.5, s.size / 2.0);
    const bool pencil = m_stroke.tool == ToolKind::Pencil;
    const double hardness = pencil ? 1.0 : s.hardness / 100.0;
    const float flow = float(s.flow / 100.0);
    const QPointF c = center - QPointF(m_stroke.origin);
    const QRect box = QRect(QPoint(int(std::floor(c.x() - r - 1)), int(std::floor(c.y() - r - 1))),
                            QPoint(int(std::ceil(c.x() + r + 1)), int(std::ceil(c.y() + r + 1))))
                          .intersected(m_stroke.orig.rect());
    const int w = m_stroke.orig.width();
    for (int y = box.top(); y <= box.bottom(); ++y) {
        float *row = m_stroke.alpha.data() + size_t(y) * w;
        for (int x = box.left(); x <= box.right(); ++x) {
            const double dx = x + 0.5 - c.x(), dy = y + 0.5 - c.y();
            const double d = (s.squareTip ? std::max(std::abs(dx), std::abs(dy)) : std::hypot(dx, dy)) / r;
            float a;
            if (pencil)
                a = d <= 1.0 || (r < 1 && std::abs(dx) < 0.5 && std::abs(dy) < 0.5) ? 1.f : 0.f;
            else
                a = falloff(d, hardness);
            if (a <= 0)
                continue;
            row[x] = row[x] + a * flow * (1 - row[x]);
        }
    }
    m_stroke.dirty = m_stroke.dirty.united(box);
}

void Editor::renderStrokeRect(const QRect &rectIn)
{
    Layer *l = m_doc.find(m_stroke.layerId);
    if (!l)
        return;
    const ToolSettings &s = m_ws->settings();
    const QRect rect = rectIn.intersected(m_stroke.orig.rect());
    if (rect.isEmpty())
        return;
    if (m_stroke.mask && m_stroke.work.isNull())
        m_stroke.work = m_stroke.orig.copy();
    QImage *work = m_stroke.mask ? &m_stroke.work : &l->image;
    const float opacity = float(s.opacity / 100.0);
    const float strength = float(s.strength / 100.0);
    const QColor col = m_stroke.color;
    const QRgb colorPremul = qPremultiply(col.rgba());
    const QRgb colorU = col.rgba();
    const bool lockAlpha = !m_stroke.mask && l->lockAlpha;
    const bool hasSel = m_doc.hasSelection();
    const QPoint origin = m_stroke.origin;
    const int w = m_stroke.orig.width();
    const ToolKind tool = m_stroke.tool;

    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        const float *arow = m_stroke.alpha.data() + size_t(y) * w;
        const auto *orow = reinterpret_cast<const QRgb *>(m_stroke.orig.constScanLine(y));
        auto *trow = reinterpret_cast<QRgb *>(work->scanLine(y));
        const int cy = y + origin.y();
        const uchar *srow = (hasSel && cy >= 0 && cy < m_doc.size.height()) ? m_doc.selection.constScanLine(cy) : nullptr;
        for (int x = rect.left(); x <= rect.right(); ++x) {
            if (tool == ToolKind::Smudge)
                continue;
            float k = arow[x] * opacity;
            if (k <= 0)
                continue;
            const int cx = x + origin.x();
            if (hasSel) {
                const float sv = (srow && cx >= 0 && cx < m_doc.size.width()) ? srow[cx] / 255.f : 0.f;
                k *= sv;
                if (k <= 0) {
                    trow[x] = orow[x];
                    continue;
                }
            }
            const QRgb o = orow[x];
            QRgb out = o;
            switch (tool) {
            case ToolKind::Brush:
            case ToolKind::Pencil:
                out = lockAlpha ? recolorKeepAlpha(o, colorU, k) : lerpPremul(o, colorPremul, k);
                break;
            case ToolKind::Eraser:
                if (m_stroke.eraseToBackground)
                    out = (lockAlpha || m_stroke.mask) ? recolorKeepAlpha(o, colorU, k) : lerpPremul(o, colorPremul, k);
                else
                    out = lerpPremul(o, 0, k);
                break;
            case ToolKind::CloneStamp:
            case ToolKind::Healing: {
                const int sx = int(std::floor(cx + m_stroke.cloneOffset.x())), sy = int(std::floor(cy + m_stroke.cloneOffset.y()));
                if (sx < 0 || sy < 0 || sx >= m_stroke.source.width() || sy >= m_stroke.source.height())
                    continue;
                QRgb src = pixelAt(m_stroke.source, sx, sy);
                if (tool == ToolKind::Healing) {
                    // Texture de la source + tons (basses fréquences) de la destination.
                    const QRgb su = qUnpremultiply(src), bs = qUnpremultiply(pixelAt(m_stroke.blurredSource, sx, sy));
                    const QRgb bd = qUnpremultiply(pixelAt(m_stroke.blurred, x, y));
                    auto ch = [](int a, int b, int c) { return std::clamp(a - b + c, 0, 255); };
                    src = qPremultiply(qRgba(ch(qRed(su), qRed(bs), qRed(bd)), ch(qGreen(su), qGreen(bs), qGreen(bd)),
                                             ch(qBlue(su), qBlue(bs), qBlue(bd)), qAlpha(su)));
                }
                out = lockAlpha ? recolorKeepAlpha(o, qUnpremultiply(src), k) : lerpPremul(o, src, k);
                break;
            }
            case ToolKind::Dodge:
            case ToolKind::Burn:
            case ToolKind::Sponge: {
                if (qAlpha(o) == 0)
                    continue;
                const QRgb u = qUnpremultiply(o);
                float rgb[3] = {qRed(u) / 255.f, qGreen(u) / 255.f, qBlue(u) / 255.f};
                const float lum = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
                const float amount = k * strength;
                if (tool == ToolKind::Sponge) {
                    const float f = s.spongeSaturate ? 1 + amount : 1 - amount;
                    for (float &v : rgb)
                        v = std::clamp(lum + (v - lum) * f, 0.f, 1.f);
                } else {
                    float wgt;
                    switch (s.tonalRange) {
                    case 0: wgt = (1 - lum) * (1 - lum); break;
                    case 2: wgt = lum * lum; break;
                    default: wgt = 1 - std::abs(lum - 0.5f) * 1.6f; break;
                    }
                    const float a = amount * std::max(0.f, wgt) * 0.8f;
                    for (float &v : rgb)
                        v = tool == ToolKind::Dodge ? v + (1 - v) * a : v * (1 - a);
                }
                out = qPremultiply(qRgba(int(rgb[0] * 255 + 0.5f), int(rgb[1] * 255 + 0.5f), int(rgb[2] * 255 + 0.5f), qAlpha(o)));
                break;
            }
            case ToolKind::Blur:
                out = lerpPremul(o, pixelAt(m_stroke.blurred, x, y), std::min(1.f, k * strength * 1.5f));
                break;
            case ToolKind::Sharpen:
                out = lerpPremul(o, pixelAt(m_stroke.sharpened, x, y), std::min(1.f, k * strength));
                break;
            default:
                break;
            }
            trow[x] = out;
        }
    }
    if (m_stroke.mask) {
        // Recopie de la zone dans le masque (niveaux de gris).
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            const auto *s2 = reinterpret_cast<const QRgb *>(work->constScanLine(y));
            uchar *d = l->mask.scanLine(y);
            for (int x = rect.left(); x <= rect.right(); ++x)
                d[x] = uchar(qRed(s2[x]));
        }
    }
}

void Editor::smudgeDab(const QPointF &from, const QPointF &to)
{
    Layer *l = m_doc.find(m_stroke.layerId);
    if (!l)
        return;
    const ToolSettings &s = m_ws->settings();
    if (m_stroke.mask && m_stroke.work.isNull())
        m_stroke.work = m_stroke.orig.copy();
    QImage &img = m_stroke.mask ? m_stroke.work : l->image;
    const double r = std::max(1.0, s.size / 2.0);
    const QPointF c = to - QPointF(m_stroke.origin);
    const QPointF delta = to - from;
    const QRect box = QRect(QPoint(int(std::floor(c.x() - r)), int(std::floor(c.y() - r))),
                            QPoint(int(std::ceil(c.x() + r)), int(std::ceil(c.y() + r))))
                          .intersected(img.rect());
    if (box.isEmpty())
        return;
    // Copie de la zone source avant modification (évite de « traîner » dans la même touche).
    const QRect srcBox = box.translated(-delta.toPoint()).adjusted(-1, -1, 1, 1);
    const QImage patch = img.copy(srcBox);
    const float strength = float(s.strength / 100.0);
    const double hardness = s.hardness / 100.0;
    const bool hasSel = m_doc.hasSelection();
    for (int y = box.top(); y <= box.bottom(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = box.left(); x <= box.right(); ++x) {
            const double d = std::hypot(x + 0.5 - c.x(), y + 0.5 - c.y()) / r;
            float a = falloff(d, hardness) * strength;
            if (a <= 0)
                continue;
            if (hasSel) {
                const int cx = x + m_stroke.origin.x(), cy = y + m_stroke.origin.y();
                a *= (cx >= 0 && cy >= 0 && cx < m_doc.size.width() && cy < m_doc.size.height()) ? m_doc.selection.constScanLine(cy)[cx] / 255.f : 0.f;
            }
            const QRgb src = ops::sampleBilinear(patch, x + 0.5 - delta.x() - srcBox.x(), y + 0.5 - delta.y() - srcBox.y());
            row[x] = l->lockAlpha && !m_stroke.mask ? recolorKeepAlpha(row[x], qUnpremultiply(src), a) : lerpPremul(row[x], src, a);
        }
    }
    m_stroke.dirty = m_stroke.dirty.united(box);
}

void Editor::endStroke()
{
    if (!m_stroke.active)
        return;
    m_stroke.active = false;
    const QString name = toolInfo(m_stroke.tool).name;
    m_stroke = Stroke();
    commit(name);
    emit layersChanged();
}

// ---------------------------------------------------------------------------
// Dégradé et pot de peinture
// ---------------------------------------------------------------------------

Gradient Editor::currentGradient() const
{
    const ToolSettings &s = m_ws->settings();
    Gradient g;
    g.kind = GradientKind(std::clamp(s.gradientKind, 0, 4));
    const QColor fg = m_ws->foreground(), bg = m_ws->background();
    switch (s.gradientPreset) {
    case 1: {
        QColor t = fg;
        t.setAlpha(0);
        g.stops = {{0.0, fg}, {1.0, t}};
        break;
    }
    case 2: g.stops = {{0.0, Qt::black}, {1.0, Qt::white}}; break;
    case 3:
        g.stops = {{0.0, QColor(255, 0, 0)}, {1.0 / 6, QColor(255, 255, 0)}, {2.0 / 6, QColor(0, 255, 0)},
                   {3.0 / 6, QColor(0, 255, 255)}, {4.0 / 6, QColor(0, 0, 255)}, {5.0 / 6, QColor(255, 0, 255)}, {1.0, QColor(255, 0, 0)}};
        break;
    case 4: g.stops = {{0.0, QColor(0x4C, 0x1D, 0x95)}, {0.5, QColor(0xF9, 0x73, 0x16)}, {1.0, QColor(0xFD, 0xE0, 0x47)}}; break;
    default: g.stops = {{0.0, fg}, {1.0, bg}}; break;
    }
    g.reverse = s.gradientReverse;
    return g;
}

void Editor::gradientPreview(const QPointF &a, const QPointF &b)
{
    Layer *l = m_doc.find(m_stroke.layerId);
    if (!l)
        return;
    const ToolSettings &s = m_ws->settings();
    QImage grad(m_stroke.orig.size(), QImage::Format_ARGB32_Premultiplied);
    renderGradient(grad, currentGradient(), a, b, m_stroke.origin);
    if (s.gradientDither) {
        // Léger tramage pour éviter les bandes.
        for (int y = 0; y < grad.height(); ++y) {
            auto *row = reinterpret_cast<QRgb *>(grad.scanLine(y));
            for (int x = 0; x < grad.width(); ++x) {
                const int n = int(((x * 7 + y * 13) % 5)) - 2;
                const QRgb p = row[x];
                if (!qAlpha(p))
                    continue;
                auto c = [&](int v) { return std::clamp(v + (n > 0 ? 1 : (n < 0 ? -1 : 0)) * (std::abs(n) > 1), 0, qAlpha(p)); };
                row[x] = qRgba(c(qRed(p)), c(qGreen(p)), c(qBlue(p)), qAlpha(p));
            }
        }
    }
    const float opacity = float(s.opacity / 100.0);
    const bool hasSel = m_doc.hasSelection();
    QImage out = m_stroke.orig.copy();
    for (int y = 0; y < out.height(); ++y) {
        auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        const auto *g = reinterpret_cast<const QRgb *>(grad.constScanLine(y));
        const int cy = y + m_stroke.origin.y();
        for (int x = 0; x < out.width(); ++x) {
            float k = opacity;
            if (hasSel) {
                const int cx = x + m_stroke.origin.x();
                k *= (cx >= 0 && cy >= 0 && cx < m_doc.size.width() && cy < m_doc.size.height()) ? m_doc.selection.constScanLine(cy)[cx] / 255.f : 0.f;
            }
            if (k <= 0)
                continue;
            const QRgb src = g[x];
            if (m_stroke.mask) {
                const int gray = qGray(qUnpremultiply(src));
                o[x] = recolorKeepAlpha(o[x], qRgb(gray, gray, gray), k * qAlpha(src) / 255.f);
            } else if (l->lockAlpha) {
                o[x] = recolorKeepAlpha(o[x], qUnpremultiply(src), k * qAlpha(src) / 255.f);
            } else {
                // Source-over avec opacité.
                const float sa = qAlpha(src) / 255.f * k;
                auto ch = [&](int d, int sc) { return int(sc * k + d * (1 - sa) + 0.5f); };
                o[x] = qRgba(ch(qRed(o[x]), qRed(src)), ch(qGreen(o[x]), qGreen(src)), ch(qBlue(o[x]), qBlue(src)),
                             ch(qAlpha(o[x]), qAlpha(src)));
            }
        }
    }
    if (m_stroke.mask) {
        for (int y = 0; y < out.height(); ++y) {
            const auto *s2 = reinterpret_cast<const QRgb *>(out.constScanLine(y));
            uchar *d = l->mask.scanLine(y);
            for (int x = 0; x < out.width(); ++x)
                d[x] = uchar(qRed(s2[x]));
        }
    } else {
        l->image = out;
    }
    refresh();
}

void Editor::bucketFill(const QPointF &pos)
{
    QString why;
    if (!editableLayer(true, &why)) {
        emit message(why);
        return;
    }
    const ToolSettings &s = m_ws->settings();
    QImage sample;
    if (m_editMask)
        sample = maskToArgb(active()->mask);
    else
        sample = sampleImage(s.sampleMerged);
    QImage region = sel::colorRange(sample, pos.toPoint(), s.tolerance, s.contiguous, s.antialias);
    if (m_doc.hasSelection())
        region = sel::combine(m_doc.selection, region, sel::Mode::Intersect);
    const QImage saved = m_doc.selection;
    m_doc.selection = region;
    fillSelected(m_ws->foreground(), s.opacity / 100.0);
    m_doc.selection = saved;
    m_history[m_index].doc.selection = saved;
    m_history[m_index].name = tr("Pot de peinture");
    emit historyChanged();
}

// ---------------------------------------------------------------------------
// Déplacement
// ---------------------------------------------------------------------------

void Editor::beginMove(const QPointF &pos, Qt::KeyboardModifiers mods)
{
    if (m_ws->settings().autoSelect || (mods & Qt::ControlModifier))
        selectLayerAt(pos);
    Layer *l = active();
    if (!l)
        return;
    if (l->locked || l->lockPosition) {
        emit message(tr("La position du calque « %1 » est verrouillée.").arg(l->name));
        return;
    }
    if (l->type == LayerType::Adjustment || l->type == LayerType::Fill) {
        if (!l->hasMask()) {
            emit message(tr("Ce calque couvre toute l'image : rien à déplacer."));
            return;
        }
    }
    m_move = MoveState();
    m_move.active = true;
    m_move.start = pos;
    if (l->type == LayerType::Pixel && m_doc.hasSelection() && !m_editMask) {
        ensureCovers(*l, m_doc.rect());
        QImage selLayer(l->image.size(), QImage::Format_Grayscale8);
        selLayer.fill(0);
        QPainter p(&selLayer);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(-l->offset, m_doc.selection);
        p.end();
        m_move.floatImg = l->image.copy();
        ops::multiplyAlpha(m_move.floatImg, selLayer);
        m_move.base = l->image.copy();
        ops::multiplyAlpha(m_move.base, sel::invert(selLayer));
        m_move.selection = m_doc.selection;
        m_move.floating = true;
    }
}

void Editor::updateMove(const QPointF &pos, Qt::KeyboardModifiers mods)
{
    if (!m_move.active)
        return;
    Layer *l = active();
    if (!l)
        return;
    QPointF d = pos - m_move.start;
    if (mods & Qt::ShiftModifier) {
        if (std::abs(d.x()) > std::abs(d.y()))
            d.setY(0);
        else
            d.setX(0);
    }
    const QPoint delta = d.toPoint();
    if (delta == m_move.applied)
        return;
    if (m_move.floating) {
        QImage img = m_move.base.copy();
        QPainter p(&img);
        p.drawImage(delta, m_move.floatImg);
        p.end();
        l->image = img;
        QImage moved = sel::empty(m_doc.size);
        QPainter ps(&moved);
        ps.setCompositionMode(QPainter::CompositionMode_Source);
        ps.drawImage(delta, m_move.selection);
        ps.end();
        m_doc.selection = moved;
    } else if (m_editMask && l->hasMask()) {
        Layer tmp;
        tmp.type = LayerType::Adjustment;
        tmp.mask = l->mask;
        translateLayer(tmp, delta - m_move.applied, true);
        l->mask = tmp.mask;
    } else {
        translateLayer(*l, delta - m_move.applied, true);
    }
    m_move.applied = delta;
    m_move.moved = true;
    refresh();
}

void Editor::endMove()
{
    if (!m_move.active)
        return;
    const bool moved = m_move.moved;
    const bool floating = m_move.floating;
    m_move = MoveState();
    if (!moved)
        return;
    if (floating) {
        updateOutline();
        emit selectionChanged();
    }
    commit(tr("Déplacement"));
    emit layersChanged();
}

void Editor::nudge(const QPoint &delta)
{
    Layer *l = active();
    if (!l || l->locked || l->lockPosition)
        return;
    if (m_editMask && l->hasMask()) {
        Layer tmp;
        tmp.type = LayerType::Adjustment;
        tmp.mask = l->mask;
        translateLayer(tmp, delta, true);
        l->mask = tmp.mask;
    } else {
        translateLayer(*l, delta, true);
    }
    refresh();
    commit(tr("Déplacement"), QStringLiteral("nudge:") + l->id);
    emit layersChanged();
}

// ---------------------------------------------------------------------------
// Transformation manuelle
// ---------------------------------------------------------------------------

bool Editor::beginTransform()
{
    if (m_tf.active)
        return true;
    Layer *l = active();
    if (!l || l->locked) {
        emit message(tr("Sélectionnez un calque non verrouillé à transformer."));
        return false;
    }
    TransformState t;
    t.layerId = l->id;
    t.original = *l;
    switch (l->type) {
    case LayerType::Pixel: {
        const QRect b = ops::opaqueBounds(l->image);
        if (b.isEmpty()) {
            emit message(tr("Le calque est vide."));
            return false;
        }
        t.box = QRectF(b.translated(l->offset));
        t.pixels = l->image.copy(b);
        t.angle = 0;
        break;
    }
    case LayerType::Shape:
        t.box = l->shape.rect.normalized();
        t.angle = l->shape.rotation;
        break;
    case LayerType::Text: {
        TextData flat = l->text;
        flat.rotation = 0;
        t.box = textBounds(flat);
        t.angle = l->text.rotation;
        break;
    }
    default:
        emit message(tr("Ce type de calque ne peut pas être transformé."));
        return false;
    }
    if (t.box.width() < 1 || t.box.height() < 1)
        return false;
    t.center = t.box.center();
    t.active = true;
    m_tf = t;
    m_overlay.transformActive = true;
    m_overlay.transformQuad = transformQuad();
    emit overlayChanged();
    return true;
}

QTransform Editor::currentTransform() const
{
    QTransform t;
    t.translate(m_tf.center.x(), m_tf.center.y());
    t.rotate(m_tf.angle);
    t.scale(m_tf.sx, m_tf.sy);
    t.translate(-m_tf.box.center().x(), -m_tf.box.center().y());
    return t;
}

QPolygonF Editor::transformQuad() const
{
    return currentTransform().map(QPolygonF(m_tf.box));
}

void Editor::applyTransformPreview()
{
    Layer *l = m_doc.find(m_tf.layerId);
    if (!l)
        return;
    const Layer &o = m_tf.original;
    switch (o.type) {
    case LayerType::Pixel: {
        const QTransform t = currentTransform();
        const QRect r = t.mapRect(m_tf.box).toAlignedRect().adjusted(-1, -1, 1, 1);
        QImage img = blankLayerImage(r.size());
        QPainter p(&img);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-r.topLeft());
        p.setTransform(t, true);
        p.drawImage(m_tf.box.topLeft(), m_tf.pixels);
        p.end();
        l->image = img;
        l->offset = r.topLeft();
        break;
    }
    case LayerType::Shape: {
        const QSizeF sz(m_tf.box.width() * std::abs(m_tf.sx), m_tf.box.height() * std::abs(m_tf.sy));
        l->shape.rect = QRectF(m_tf.center - QPointF(sz.width() / 2, sz.height() / 2), sz);
        l->shape.rotation = m_tf.angle;
        break;
    }
    case LayerType::Text: {
        l->text = o.text;
        l->text.size = std::max(1.0, o.text.size * std::abs(m_tf.sy));
        l->text.letterSpacing = o.text.letterSpacing * std::abs(m_tf.sx);
        if (o.text.boxWidth > 0)
            l->text.boxWidth = o.text.boxWidth * std::abs(m_tf.sx);
        l->text.rotation = 0;
        const QRectF b = textBounds(l->text);
        l->text.pos += m_tf.center - b.center();
        l->text.rotation = m_tf.angle;
        break;
    }
    default:
        break;
    }
    m_overlay.transformQuad = transformQuad();
    refresh();
    emit overlayChanged();
}

int Editor::hitTransform(const QPointF &pos, double handle) const
{
    const QPolygonF q = transformQuad();
    if (q.size() < 4)
        return -1;
    const QPointF pts[8] = {q[0], (q[0] + q[1]) / 2, q[1], (q[1] + q[2]) / 2, q[2], (q[2] + q[3]) / 2, q[3], (q[3] + q[0]) / 2};
    for (int i = 0; i < 8; ++i)
        if (QLineF(pos, pts[i]).length() <= handle * 1.6)
            return i;
    if (q.containsPoint(pos, Qt::OddEvenFill))
        return 8;
    return 9;
}

void Editor::commitTransform()
{
    if (!m_tf.active)
        return;
    m_tf.active = false;
    m_overlay.transformActive = false;
    emit overlayChanged();
    commit(tr("Transformation manuelle"));
    emit layersChanged();
}

void Editor::cancelTransform()
{
    if (!m_tf.active)
        return;
    if (Layer *l = m_doc.find(m_tf.layerId))
        *l = m_tf.original;
    m_tf.active = false;
    m_overlay.transformActive = false;
    refresh();
    emit overlayChanged();
}

// ---------------------------------------------------------------------------
// Recadrage
// ---------------------------------------------------------------------------

int Editor::hitCrop(const QPointF &pos, double handle) const
{
    if (!m_crop.active)
        return -1;
    const QRectF r = m_crop.rect;
    const QPointF pts[8] = {r.topLeft(), QPointF(r.center().x(), r.top()), r.topRight(), QPointF(r.right(), r.center().y()),
                            r.bottomRight(), QPointF(r.center().x(), r.bottom()), r.bottomLeft(), QPointF(r.left(), r.center().y())};
    for (int i = 0; i < 8; ++i)
        if (QLineF(pos, pts[i]).length() <= handle * 1.6)
            return i;
    if (r.contains(pos))
        return 8;
    return -1;
}

QRectF Editor::constrainCrop(const QRectF &rIn, int handle) const
{
    QRectF r = rIn;
    double ratio = 0;
    switch (m_ws->settings().cropRatio) {
    case 1: ratio = double(m_doc.size.width()) / m_doc.size.height(); break;
    case 2: ratio = 1; break;
    case 3: ratio = 4.0 / 3; break;
    case 4: ratio = 3.0 / 2; break;
    case 5: ratio = 16.0 / 9; break;
    case 6: ratio = 9.0 / 16; break;
    case 7: ratio = 4.0 / 5; break;
    default: break;
    }
    if (ratio <= 0)
        return r;
    // On ajuste la hauteur (ou la largeur pour les poignées haut/bas) en gardant le côté opposé.
    if (handle == 1 || handle == 5) {
        const double w = std::abs(r.height()) * ratio;
        const double cx = r.center().x();
        r.setLeft(cx - w / 2);
        r.setRight(cx + w / 2);
    } else {
        const double h = std::abs(r.width()) / ratio * (r.height() < 0 ? -1 : 1);
        if (handle == 0 || handle == 2)
            r.setTop(r.bottom() - h);
        else if (handle == 3 || handle == 7) {
            const double cy = r.center().y();
            r.setTop(cy - h / 2);
            r.setBottom(cy + h / 2);
        } else
            r.setBottom(r.top() + h);
    }
    return r;
}

void Editor::commitCrop()
{
    if (!m_crop.active)
        return;
    const QRect r = m_crop.rect.normalized().toRect().intersected(m_doc.rect());
    m_crop = CropState();
    m_overlay.cropActive = false;
    emit overlayChanged();
    if (r.width() > 1 && r.height() > 1)
        crop(r);
}

void Editor::cancelCrop()
{
    m_crop = CropState();
    m_overlay.cropActive = false;
    emit overlayChanged();
}

// ---------------------------------------------------------------------------
// Pointeur
// ---------------------------------------------------------------------------

void Editor::pointerPress(const QPointF &pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, double handle)
{
    if (button != Qt::LeftButton)
        return;
    m_pressed = true;
    m_press = pos;
    m_pressMods = mods;
    const ToolKind tool = m_ws->tool();
    m_pressTool = tool;

    if (m_tf.active) {
        m_tf.drag = hitTransform(pos, handle);
        m_tf.pressPos = pos;
        m_tf.startCenter = m_tf.center;
        m_tf.startSx = m_tf.sx;
        m_tf.startSy = m_tf.sy;
        m_tf.startAngle = m_tf.angle;
        return;
    }

    switch (tool) {
    case ToolKind::Move:
        beginMove(pos, mods);
        break;
    case ToolKind::MarqueeRect:
    case ToolKind::MarqueeEllipse:
        m_overlay.marquee = QRectF(pos, pos);
        m_overlay.marqueeEllipse = tool == ToolKind::MarqueeEllipse;
        emit overlayChanged();
        break;
    case ToolKind::Lasso:
        m_overlay.lasso = QPolygonF{pos};
        m_overlay.lassoOpen = false;
        emit overlayChanged();
        break;
    case ToolKind::PolyLasso: {
        QPolygonF &poly = m_overlay.lasso;
        if (!m_overlay.lassoOpen) {
            poly = QPolygonF{pos};
            m_overlay.lassoOpen = true;
        } else if (poly.size() >= 3 && QLineF(pos, poly.first()).length() <= handle * 2) {
            keyPress(Qt::Key_Return, mods);
            return;
        } else {
            poly << pos;
        }
        m_overlay.lassoCursor = pos;
        emit overlayChanged();
        break;
    }
    case ToolKind::MagicWand: {
        const ToolSettings &s = m_ws->settings();
        const QImage shape = sel::colorRange(sampleImage(s.sampleMerged), pos.toPoint(), s.tolerance, s.contiguous, s.antialias);
        applySelectionShape(shape, mods, tr("Baguette magique"));
        break;
    }
    case ToolKind::Crop: {
        const int hit = hitCrop(pos, handle);
        if (hit >= 0) {
            m_crop.drag = hit;
        } else {
            m_crop.active = true;
            m_crop.rect = QRectF(pos, pos);
            m_crop.drag = 4;
        }
        m_crop.pressPos = pos;
        m_crop.startRect = m_crop.rect;
        m_overlay.cropActive = true;
        m_overlay.crop = m_crop.rect;
        emit overlayChanged();
        break;
    }
    case ToolKind::Eyedropper: {
        const QColor c = sampleColor(pos, true);
        if (c.isValid()) {
            if (mods & Qt::AltModifier)
                m_ws->setBackground(c);
            else
                m_ws->setForeground(c);
        }
        break;
    }
    case ToolKind::Bucket:
        bucketFill(pos);
        m_pressed = false;
        break;
    case ToolKind::Gradient: {
        QString why;
        Layer *l = editableLayer(true, &why);
        if (!l) {
            emit message(why);
            m_pressed = false;
            break;
        }
        m_stroke = Stroke();
        m_stroke.layerId = l->id;
        m_stroke.mask = m_editMask && l->hasMask();
        if (m_stroke.mask) {
            m_stroke.orig = maskToArgb(l->mask);
        } else {
            ensureCovers(*l, m_doc.rect());
            m_stroke.orig = l->image.copy();
            m_stroke.origin = l->offset;
        }
        m_overlay.gradient = QLineF(pos, pos);
        m_overlay.gradientActive = true;
        emit overlayChanged();
        break;
    }
    case ToolKind::Text: {
        const auto all = m_doc.flatten();
        for (int i = int(all.size()) - 1; i >= 0; --i) {
            const Layer *l = all[i];
            if (l->type == LayerType::Text && l->visible && textBounds(l->text).contains(pos)) {
                setActive(l->id);
                emit textEditRequested();
                m_pressed = false;
                return;
            }
        }
        const double size = m_ws->settings().fontSize;
        addTextLayer(pos - QPointF(0, size * 0.6));
        m_pressed = false;
        break;
    }
    case ToolKind::Shape: {
        const ToolSettings &s = m_ws->settings();
        Layer l;
        l.id = newLayerId();
        l.type = LayerType::Shape;
        l.shape.kind = ShapeKind(std::clamp(s.shapeKind, 0, int(ShapeKind::Heart)));
        l.shape.rect = QRectF(pos, pos);
        l.shape.fill = s.shapeFill;
        l.shape.fillColor = m_ws->foreground();
        l.shape.stroke = s.shapeStroke;
        l.shape.strokeColor = m_ws->background();
        l.shape.strokeWidth = s.strokeWidth;
        l.shape.radius = s.cornerRadius;
        l.shape.sides = s.sides;
        if (l.shape.kind == ShapeKind::Line) {
            l.shape.stroke = true;
            l.shape.strokeColor = m_ws->foreground();
        }
        l.name = m_doc.uniqueName(shapeKindName(l.shape.kind));
        insertAboveActive(l);
        m_editMask = false;
        m_shapeLayer = l.id;
        emit layersChanged();
        break;
    }
    case ToolKind::Hand:
    case ToolKind::Zoom:
    case ToolKind::Count:
        break;
    default:
        if (isPaintTool(tool)) {
            if ((tool == ToolKind::CloneStamp || tool == ToolKind::Healing) && (mods & Qt::AltModifier)) {
                m_cloneSource = pos;
                m_cloneSourceSet = true;
                m_cloneOffsetSet = false;
                m_overlay.cloneSource = pos;
                m_overlay.cloneSourceSet = true;
                emit message(tr("Source définie : peignez pour reproduire cette zone."));
                emit overlayChanged();
                m_pressed = false;
                return;
            }
            beginStroke(pos, mods);
        }
        break;
    }
}

void Editor::pointerMove(const QPointF &pos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double handle)
{
    Q_UNUSED(handle)
    if (!m_pressed || !(buttons & Qt::LeftButton)) {
        if (m_overlay.lassoOpen) {
            m_overlay.lassoCursor = pos;
            emit overlayChanged();
        }
        return;
    }
    if (m_tf.active) {
        const int drag = m_tf.drag;
        if (drag == 8) {
            m_tf.center = m_tf.startCenter + (pos - m_tf.pressPos);
        } else if (drag == 9) {
            const QPointF c = m_tf.startCenter;
            const double a0 = std::atan2(m_tf.pressPos.y() - c.y(), m_tf.pressPos.x() - c.x());
            const double a1 = std::atan2(pos.y() - c.y(), pos.x() - c.x());
            double ang = m_tf.startAngle + qRadiansToDegrees(a1 - a0);
            if (mods & Qt::ShiftModifier)
                ang = std::round(ang / 15.0) * 15.0;
            m_tf.angle = ang;
        } else if (drag >= 0 && drag < 8) {
            static const int hx[8] = {-1, 0, 1, 1, 1, 0, -1, -1};
            static const int hy[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
            const int ix = hx[drag], iy = hy[drag];
            const double w = m_tf.box.width(), h = m_tf.box.height();
            // Position du pointeur dans le repère local (non tourné) centré sur le centre de départ.
            QTransform inv;
            inv.rotate(-m_tf.startAngle);
            const QPointF v = inv.map(pos - m_tf.startCenter);
            const bool fromCenter = mods & Qt::AltModifier;
            const QPointF anchor = fromCenter ? QPointF(0, 0) : QPointF(-ix * w * m_tf.startSx / 2, -iy * h * m_tf.startSy / 2);
            double sx = m_tf.startSx, sy = m_tf.startSy;
            if (ix != 0)
                sx = (v.x() - anchor.x()) / (ix * w * (fromCenter ? 0.5 : 1.0));
            if (iy != 0)
                sy = (v.y() - anchor.y()) / (iy * h * (fromCenter ? 0.5 : 1.0));
            const bool keepRatio = ix != 0 && iy != 0 && (mods & Qt::ShiftModifier);
            if (keepRatio) {
                const double s = std::max(std::abs(sx), std::abs(sy));
                sx = std::copysign(s, sx);
                sy = std::copysign(s, sy);
            }
            QPointF centerLocal(0, 0);
            if (!fromCenter) {
                centerLocal.setX(ix != 0 ? anchor.x() + ix * w * sx / 2 : 0);
                centerLocal.setY(iy != 0 ? anchor.y() + iy * h * sy / 2 : 0);
            }
            QTransform rot;
            rot.rotate(m_tf.startAngle);
            m_tf.center = m_tf.startCenter + rot.map(centerLocal);
            m_tf.sx = std::abs(sx) < 0.01 ? std::copysign(0.01, sx) : sx;
            m_tf.sy = std::abs(sy) < 0.01 ? std::copysign(0.01, sy) : sy;
        }
        applyTransformPreview();
        return;
    }

    switch (m_pressTool) {
    case ToolKind::Move:
        updateMove(pos, mods);
        break;
    case ToolKind::MarqueeRect:
    case ToolKind::MarqueeEllipse: {
        const ToolSettings &s = m_ws->settings();
        QPointF d = pos - m_press;
        if (s.marqueeStyle == 2) {
            d = QPointF(std::copysign(s.fixedW, d.x() == 0 ? 1 : d.x()), std::copysign(s.fixedH, d.y() == 0 ? 1 : d.y()));
        } else if (s.marqueeStyle == 1 && s.fixedW > 0 && s.fixedH > 0) {
            const double ratio = double(s.fixedW) / s.fixedH;
            d.setY(std::copysign(std::abs(d.x()) / ratio, d.y() == 0 ? 1 : d.y()));
        } else if (mods & Qt::ShiftModifier) {
            const double m = std::max(std::abs(d.x()), std::abs(d.y()));
            d = QPointF(std::copysign(m, d.x()), std::copysign(m, d.y()));
        }
        QRectF r = (mods & Qt::AltModifier) ? QRectF(m_press - d, m_press + d) : QRectF(m_press, m_press + d);
        m_overlay.marquee = r.normalized();
        emit overlayChanged();
        break;
    }
    case ToolKind::Lasso:
        if (m_overlay.lasso.isEmpty() || QLineF(m_overlay.lasso.last(), pos).length() >= 1.0) {
            m_overlay.lasso << pos;
            emit overlayChanged();
        }
        break;
    case ToolKind::Crop: {
        QRectF r = m_crop.startRect;
        const QPointF d = pos - m_crop.pressPos;
        switch (m_crop.drag) {
        case 8: r.translate(d); break;
        case 0: r.setTopLeft(r.topLeft() + d); break;
        case 1: r.setTop(r.top() + d.y()); break;
        case 2: r.setTopRight(r.topRight() + d); break;
        case 3: r.setRight(r.right() + d.x()); break;
        case 4: r.setBottomRight(r.bottomRight() + d); break;
        case 5: r.setBottom(r.bottom() + d.y()); break;
        case 6: r.setBottomLeft(r.bottomLeft() + d); break;
        case 7: r.setLeft(r.left() + d.x()); break;
        default: break;
        }
        if (m_crop.drag != 8)
            r = constrainCrop(r, m_crop.drag);
        m_crop.rect = r;
        m_overlay.crop = r.normalized();
        emit overlayChanged();
        break;
    }
    case ToolKind::Eyedropper: {
        const QColor c = sampleColor(pos, true);
        if (c.isValid()) {
            if (m_pressMods & Qt::AltModifier)
                m_ws->setBackground(c);
            else
                m_ws->setForeground(c);
        }
        break;
    }
    case ToolKind::Gradient: {
        if (m_stroke.layerId.isEmpty())
            break;
        QPointF end = pos;
        if (mods & Qt::ShiftModifier) {
            // Contrainte à 45°.
            const QPointF d = pos - m_press;
            const double len = std::hypot(d.x(), d.y());
            const double a = std::round(std::atan2(d.y(), d.x()) / (M_PI / 4)) * (M_PI / 4);
            end = m_press + QPointF(std::cos(a) * len, std::sin(a) * len);
        }
        m_overlay.gradient = QLineF(m_press, end);
        gradientPreview(m_press, end);
        emit overlayChanged();
        break;
    }
    case ToolKind::Shape: {
        Layer *l = m_doc.find(m_shapeLayer);
        if (!l)
            break;
        QPointF d = pos - m_press;
        const bool line = l->shape.kind == ShapeKind::Line || l->shape.kind == ShapeKind::Arrow;
        if (mods & Qt::ShiftModifier) {
            if (line) {
                const double len = std::hypot(d.x(), d.y());
                const double a = std::round(std::atan2(d.y(), d.x()) / (M_PI / 4)) * (M_PI / 4);
                d = QPointF(std::cos(a) * len, std::sin(a) * len);
            } else {
                const double m = std::max(std::abs(d.x()), std::abs(d.y()));
                d = QPointF(std::copysign(m, d.x()), std::copysign(m, d.y()));
            }
        }
        QRectF r = (mods & Qt::AltModifier) ? QRectF(m_press - d, m_press + d) : QRectF(m_press, m_press + d);
        l->shape.rect = line ? r : r.normalized();
        refresh();
        break;
    }
    default:
        if (isPaintTool(m_pressTool))
            strokeTo(pos);
        break;
    }
}

void Editor::pointerRelease(const QPointF &pos, Qt::MouseButton button, Qt::KeyboardModifiers mods)
{
    Q_UNUSED(mods)
    if (button != Qt::LeftButton || !m_pressed)
        return;
    m_pressed = false;
    if (m_tf.active) {
        m_tf.drag = -1;
        return;
    }
    switch (m_pressTool) {
    case ToolKind::Move:
        endMove();
        break;
    case ToolKind::MarqueeRect:
    case ToolKind::MarqueeEllipse: {
        const QRectF r = m_overlay.marquee;
        m_overlay.marquee = QRectF();
        emit overlayChanged();
        if (r.width() < 2 && r.height() < 2) {
            if (selectionModeFor(m_pressMods) == sel::Mode::Replace)
                deselect();
            break;
        }
        QPainterPath path;
        if (m_pressTool == ToolKind::MarqueeEllipse)
            path.addEllipse(r);
        else
            path.addRect(r.toRect());
        applySelectionShape(sel::fromPath(m_doc.size, path, m_ws->settings().antialias), m_pressMods,
                            m_pressTool == ToolKind::MarqueeEllipse ? tr("Ellipse de sélection") : tr("Rectangle de sélection"));
        break;
    }
    case ToolKind::Lasso: {
        QPolygonF poly = m_overlay.lasso;
        m_overlay.lasso.clear();
        emit overlayChanged();
        if (poly.size() < 3)
            break;
        QPainterPath path;
        path.addPolygon(poly);
        path.closeSubpath();
        applySelectionShape(sel::fromPath(m_doc.size, path, m_ws->settings().antialias), m_pressMods, tr("Lasso"));
        break;
    }
    case ToolKind::Crop: {
        m_crop.drag = -1;
        m_crop.rect = m_crop.rect.normalized();
        if (m_crop.rect.width() < 3 || m_crop.rect.height() < 3)
            cancelCrop();
        break;
    }
    case ToolKind::Gradient:
        m_overlay.gradientActive = false;
        emit overlayChanged();
        if (QLineF(m_press, pos).length() < 1 || m_stroke.layerId.isEmpty()) {
            if (!m_stroke.layerId.isEmpty())
                revert();
        } else {
            commit(tr("Dégradé"));
            emit layersChanged();
        }
        m_stroke = Stroke();
        break;
    case ToolKind::Shape: {
        Layer *l = m_doc.find(m_shapeLayer);
        m_shapeLayer.clear();
        if (!l)
            break;
        const QRectF r = l->shape.rect;
        if (std::abs(r.width()) < 3 && std::abs(r.height()) < 3) {
            revert();
        } else {
            commit(tr("Forme : %1").arg(shapeKindName(l->shape.kind)));
            emit layersChanged();
        }
        break;
    }
    default:
        if (isPaintTool(m_pressTool))
            endStroke();
        break;
    }
}

void Editor::pointerDoubleClick(const QPointF &pos)
{
    if (m_tf.active) {
        commitTransform();
        return;
    }
    switch (m_ws->tool()) {
    case ToolKind::PolyLasso:
        keyPress(Qt::Key_Return, {});
        break;
    case ToolKind::Crop:
        if (m_crop.active && m_crop.rect.contains(pos))
            commitCrop();
        break;
    case ToolKind::Move: {
        const Layer *l = active();
        if (l && l->type == LayerType::Text)
            emit textEditRequested();
        break;
    }
    default:
        break;
    }
}

bool Editor::keyPress(int key, Qt::KeyboardModifiers mods)
{
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (m_tf.active) {
        if (enter) {
            commitTransform();
            return true;
        }
        if (key == Qt::Key_Escape) {
            cancelTransform();
            return true;
        }
    }
    if (m_crop.active) {
        if (enter) {
            commitCrop();
            return true;
        }
        if (key == Qt::Key_Escape) {
            cancelCrop();
            return true;
        }
    }
    if (m_overlay.lassoOpen) {
        if (enter) {
            QPolygonF poly = m_overlay.lasso;
            m_overlay.lasso.clear();
            m_overlay.lassoOpen = false;
            emit overlayChanged();
            if (poly.size() >= 3) {
                QPainterPath path;
                path.addPolygon(poly);
                path.closeSubpath();
                applySelectionShape(sel::fromPath(m_doc.size, path, m_ws->settings().antialias), m_pressMods | mods,
                                    tr("Lasso polygonal"));
            }
            return true;
        }
        if (key == Qt::Key_Escape) {
            m_overlay.lasso.clear();
            m_overlay.lassoOpen = false;
            emit overlayChanged();
            return true;
        }
        if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
            if (m_overlay.lasso.size() > 1)
                m_overlay.lasso.removeLast();
            emit overlayChanged();
            return true;
        }
    }
    return false;
}

void Editor::cancelInteraction()
{
    m_pressed = false;
    m_stroke = Stroke();
    m_move = MoveState();
    m_tf = TransformState();
    m_crop = CropState();
    m_shapeLayer.clear();
    const bool src = m_overlay.cloneSourceSet;
    const QPointF srcPos = m_overlay.cloneSource;
    m_overlay = Overlay();
    m_overlay.cloneSourceSet = src;
    m_overlay.cloneSource = srcPos;
    emit overlayChanged();
}

Qt::CursorShape Editor::cursorAt(const QPointF &pos, double handle) const
{
    auto shapeFor = [](int hit) {
        switch (hit) {
        case 0: case 4: return Qt::SizeFDiagCursor;
        case 2: case 6: return Qt::SizeBDiagCursor;
        case 1: case 5: return Qt::SizeVerCursor;
        case 3: case 7: return Qt::SizeHorCursor;
        case 8: return Qt::SizeAllCursor;
        default: return Qt::CrossCursor;
        }
    };
    if (m_tf.active)
        return shapeFor(hitTransform(pos, handle));
    if (m_crop.active && m_ws->tool() == ToolKind::Crop) {
        const int hit = hitCrop(pos, handle);
        if (hit >= 0)
            return shapeFor(hit);
    }
    return Qt::BitmapCursor; // pas de forme particulière : le canevas choisit selon l'outil
}

} // namespace mt::photo
