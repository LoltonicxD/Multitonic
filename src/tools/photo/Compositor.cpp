#include "tools/photo/Compositor.h"

#include "tools/photo/Adjustments.h"
#include "tools/photo/LayerStyles.h"
#include "tools/photo/Parallel.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <vector>

namespace mt::photo {

namespace {

inline float clamp01(float v)
{
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

float softLight(float cb, float cs)
{
    if (cs <= 0.5f)
        return cb - (1 - 2 * cs) * cb * (1 - cb);
    const float d = cb <= 0.25f ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
    return cb + (2 * cs - 1) * (d - cb);
}

float colorDodge(float cb, float cs)
{
    if (cb <= 0)
        return 0;
    if (cs >= 1)
        return 1;
    return std::min(1.f, cb / (1 - cs));
}

float colorBurn(float cb, float cs)
{
    if (cb >= 1)
        return 1;
    if (cs <= 0)
        return 0;
    return 1 - std::min(1.f, (1 - cb) / cs);
}

float lum(const float c[3])
{
    return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2];
}

void clipColor(float c[3])
{
    const float l = lum(c);
    const float n = std::min({c[0], c[1], c[2]});
    const float x = std::max({c[0], c[1], c[2]});
    for (int i = 0; i < 3; ++i) {
        if (n < 0)
            c[i] = l + (c[i] - l) * l / std::max(1e-6f, l - n);
        if (x > 1)
            c[i] = l + (c[i] - l) * (1 - l) / std::max(1e-6f, x - l);
    }
}

void setLum(const float c[3], float l, float out[3])
{
    const float d = l - lum(c);
    for (int i = 0; i < 3; ++i)
        out[i] = c[i] + d;
    clipColor(out);
}

float sat(const float c[3])
{
    return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]});
}

void setSat(const float c[3], float s, float out[3])
{
    int imax = 0, imin = 0;
    for (int i = 1; i < 3; ++i) {
        if (c[i] > c[imax])
            imax = i;
        if (c[i] < c[imin])
            imin = i;
    }
    if (imax == imin) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    const int imid = 3 - imax - imin;
    const float range = c[imax] - c[imin];
    out[imid] = (c[imid] - c[imin]) * s / range;
    out[imax] = s;
    out[imin] = 0;
}

// Bruit déterministe pour le mode « Fondu ».
inline float hashNoise(int x, int y)
{
    quint32 h = quint32(x) * 374761393u + quint32(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float(h & 0xFFFF) / 65535.f;
}

// Tampon flottant RGBA prémultiplié couvrant une zone du canevas.
struct Buffer
{
    QRect rect;
    std::vector<float> px;
    explicit Buffer(const QRect &r) : rect(r), px(size_t(std::max(0, r.width())) * std::max(0, r.height()) * 4, 0.f) {}
    float *row(int y) { return px.data() + size_t(y) * rect.width() * 4; }
    const float *row(int y) const { return px.data() + size_t(y) * rect.width() * 4; }
};

// Facteur d'alpha supplémentaire (masque, écrêtage) lu dans une image Grayscale8 du canevas.
inline float gray(const QImage &g, int x, int y)
{
    return g.constScanLine(y)[x] / 255.f;
}

QString contentKey(const Layer &l)
{
    switch (l.type) {
    case LayerType::Pixel:
        return QStringLiteral("p%1@%2,%3").arg(l.image.cacheKey()).arg(l.offset.x()).arg(l.offset.y());
    case LayerType::Text: {
        const TextData &t = l.text;
        return QStringLiteral("t|%1|%2|%3|%4%5%6%7%8|%9|%10|%11|%12|%13,%14|%15|%16|%17")
            .arg(t.text, t.family)
            .arg(t.size)
            .arg(t.bold).arg(t.italic).arg(t.underline).arg(t.strikeout).arg(t.allCaps)
            .arg(t.color.name(QColor::HexArgb))
            .arg(t.align)
            .arg(t.letterSpacing)
            .arg(t.lineHeight)
            .arg(t.pos.x()).arg(t.pos.y())
            .arg(t.boxWidth)
            .arg(t.rotation)
            .arg(t.antialias);
    }
    case LayerType::Shape: {
        const ShapeData &s = l.shape;
        return QStringLiteral("s|%1|%2,%3,%4,%5|%6|%7|%8|%9|%10%11|%12|%13|%14|%15|%16")
            .arg(int(s.kind))
            .arg(s.rect.x()).arg(s.rect.y()).arg(s.rect.width()).arg(s.rect.height())
            .arg(s.radius).arg(s.sides).arg(s.innerRatio).arg(s.rotation)
            .arg(s.fill).arg(s.fillColor.name(QColor::HexArgb))
            .arg(s.stroke).arg(s.strokeColor.name(QColor::HexArgb))
            .arg(s.strokeWidth).arg(s.dash);
    }
    case LayerType::Fill: {
        const FillData &f = l.fill;
        QString stops;
        for (const auto &s : f.gradient.stops)
            stops += QStringLiteral("%1:%2;").arg(s.first).arg(s.second.name(QColor::HexArgb));
        return QStringLiteral("f|%1|%2|%3|%4|%5|%6|%7|%8|%9")
            .arg(int(f.kind)).arg(f.color.name(QColor::HexArgb)).arg(stops)
            .arg(int(f.gradient.kind)).arg(f.gradient.reverse).arg(f.angle).arg(f.scale)
            .arg(f.color2.name(QColor::HexArgb)).arg(f.patternSize);
    }
    case LayerType::Adjustment:
    case LayerType::Group:
        break;
    }
    return {};
}

QString styleKey(const LayerStyle &s, double fill)
{
    QString k = QString::number(fill);
    for (int i = 0; i < int(Effect::Count); ++i)
        if (s.on[i])
            k += QString::number(i) + QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(s.params[i])).toJson(QJsonDocument::Compact));
    return k;
}

class Renderer
{
public:
    Renderer(Compositor &c, const Document &d) : comp(c), doc(d) {}

    // Fusionne « list » (de bas en haut) dans « dst ».
    void compositeList(const QVector<Layer> &list, Buffer &dst)
    {
        QImage baseAlpha;      // alpha de la base d'écrêtage courante (Grayscale8 du canevas)
        bool baseVisible = true;
        for (int i = 0; i < list.size(); ++i) {
            const Layer &l = list[i];
            if (!l.clipped) {
                baseVisible = l.visible;
                baseAlpha = QImage();
                if (!l.visible)
                    continue;
                // Les calques écrêtés au-dessus utilisent la forme de celui-ci.
                const bool needAlpha = i + 1 < list.size() && list[i + 1].clipped;
                compositeLayer(l, dst, QImage(), needAlpha ? &baseAlpha : nullptr);
            } else {
                if (!l.visible || !baseVisible)
                    continue;
                compositeLayer(l, dst, baseAlpha, nullptr);
            }
        }
    }

private:
    Compositor &comp;
    const Document &doc;

    void compositeLayer(const Layer &l, Buffer &dst, const QImage &clip, QImage *alphaOut)
    {
        const QImage mask = (l.hasMask() && l.maskEnabled) ? l.mask : QImage();
        if (l.type == LayerType::Group) {
            if (l.blend == BlendMode::PassThrough) {
                Buffer copy = dst;
                compositeList(l.children, copy);
                mixBuffers(dst, copy, l.opacity, mask, clip);
                if (alphaOut)
                    *alphaOut = QImage(); // base = tout
                return;
            }
            Buffer tmp(dst.rect);
            compositeList(l.children, tmp);
            if (alphaOut)
                *alphaOut = alphaOfBuffer(tmp, mask);
            blendBuffer(dst, tmp, l.blend, l.opacity, mask, clip);
            return;
        }
        if (l.type == LayerType::Adjustment) {
            applyAdjustmentLayer(dst, l, mask, clip);
            if (alphaOut)
                *alphaOut = QImage();
            return;
        }
        const QImage src = comp.styledContent(l, doc.size);
        if (src.isNull())
            return;
        if (alphaOut) {
            QImage a(doc.size, QImage::Format_Grayscale8);
            const QImage raw = rawAlpha(l);
            for (int y = 0; y < a.height(); ++y) {
                const auto *s = reinterpret_cast<const QRgb *>(raw.constScanLine(y));
                uchar *o = a.scanLine(y);
                const uchar *m = mask.isNull() ? nullptr : mask.constScanLine(y);
                for (int x = 0; x < a.width(); ++x)
                    o[x] = uchar(m ? (qAlpha(s[x]) * m[x] + 127) / 255 : qAlpha(s[x]));
            }
            *alphaOut = a;
        }
        Buffer sb(dst.rect);
        const QRect r = dst.rect;
        parallelRows(r.height(), [&](int a, int b) {
            for (int y = a; y < b; ++y) {
                const auto *s = reinterpret_cast<const QRgb *>(src.constScanLine(y + r.y())) + r.x();
                float *o = sb.row(y);
                for (int x = 0; x < r.width(); ++x) {
                    const QRgb p = s[x];
                    o[x * 4 + 0] = qRed(p) / 255.f;
                    o[x * 4 + 1] = qGreen(p) / 255.f;
                    o[x * 4 + 2] = qBlue(p) / 255.f;
                    o[x * 4 + 3] = qAlpha(p) / 255.f;
                }
            }
        });
        blendBuffer(dst, sb, l.blend, l.opacity, mask, clip);
    }

    QImage rawAlpha(const Layer &l) { return comp.content(l, doc.size); }

    QImage alphaOfBuffer(const Buffer &b, const QImage &mask)
    {
        QImage a(doc.size, QImage::Format_Grayscale8);
        a.fill(0);
        for (int y = 0; y < b.rect.height(); ++y) {
            const float *s = b.row(y);
            uchar *o = a.scanLine(y + b.rect.y()) + b.rect.x();
            const uchar *m = mask.isNull() ? nullptr : mask.constScanLine(y + b.rect.y()) + b.rect.x();
            for (int x = 0; x < b.rect.width(); ++x)
                o[x] = uchar(clamp01(s[x * 4 + 3] * (m ? m[x] / 255.f : 1.f)) * 255.f + 0.5f);
        }
        return a;
    }

    // Mélange src (prémultiplié) dans dst avec le mode et l'opacité donnés.
    void blendBuffer(Buffer &dst, const Buffer &src, BlendMode mode, double opacity, const QImage &mask, const QImage &clip)
    {
        const QRect r = dst.rect;
        const float op = float(opacity);
        parallelRows(r.height(), [&](int a, int b) {
            for (int y = a; y < b; ++y) {
                float *d = dst.row(y);
                const float *s = src.row(y);
                const int cy = y + r.y();
                for (int x = 0; x < r.width(); ++x) {
                    const float sa0 = s[x * 4 + 3];
                    if (sa0 <= 0)
                        continue;
                    const int cx = x + r.x();
                    float k = op;
                    if (!mask.isNull())
                        k *= gray(mask, cx, cy);
                    if (!clip.isNull())
                        k *= gray(clip, cx, cy);
                    if (k <= 0)
                        continue;
                    float as = sa0 * k;
                    if (mode == BlendMode::Dissolve) {
                        as = hashNoise(cx, cy) < as ? 1.f : 0.f;
                        if (as <= 0)
                            continue;
                    }
                    float *dp = d + x * 4;
                    const float ab = dp[3];
                    if (mode == BlendMode::Normal || mode == BlendMode::Dissolve || mode == BlendMode::PassThrough || ab <= 0) {
                        // Source-over classique.
                        const float f = as / sa0;
                        for (int c = 0; c < 3; ++c)
                            dp[c] = s[x * 4 + c] * f + dp[c] * (1 - as);
                        dp[3] = as + ab * (1 - as);
                        continue;
                    }
                    const float cs[3] = {s[x * 4] / sa0, s[x * 4 + 1] / sa0, s[x * 4 + 2] / sa0};
                    const float cb[3] = {dp[0] / ab, dp[1] / ab, dp[2] / ab};
                    float bl[3];
                    blendColor(mode, cb, cs, bl);
                    for (int c = 0; c < 3; ++c) {
                        const float mixc = (1 - ab) * cs[c] + ab * clamp01(bl[c]);
                        dp[c] = as * mixc + (1 - as) * dp[c];
                    }
                    dp[3] = as + ab * (1 - as);
                }
            }
        });
    }

    // Groupe « transfert » : interpolation entre le fond et le résultat.
    void mixBuffers(Buffer &dst, const Buffer &result, double opacity, const QImage &mask, const QImage &clip)
    {
        const QRect r = dst.rect;
        for (int y = 0; y < r.height(); ++y) {
            float *d = dst.row(y);
            const float *s = result.row(y);
            for (int x = 0; x < r.width(); ++x) {
                float k = float(opacity);
                if (!mask.isNull())
                    k *= gray(mask, x + r.x(), y + r.y());
                if (!clip.isNull())
                    k *= gray(clip, x + r.x(), y + r.y());
                for (int c = 0; c < 4; ++c)
                    d[x * 4 + c] += (s[x * 4 + c] - d[x * 4 + c]) * k;
            }
        }
    }

    void applyAdjustmentLayer(Buffer &dst, const Layer &l, const QImage &mask, const QImage &clip)
    {
        const PreparedAdjustment prep(l.adjustment);
        const QRect r = dst.rect;
        const float op = float(l.opacity);
        const BlendMode mode = l.blend;
        parallelRows(r.height(), [&](int a, int b) {
            for (int y = a; y < b; ++y) {
                float *d = dst.row(y);
                for (int x = 0; x < r.width(); ++x) {
                    float *dp = d + x * 4;
                    const float ab = dp[3];
                    if (ab <= 0)
                        continue;
                    float k = op;
                    if (!mask.isNull())
                        k *= gray(mask, x + r.x(), y + r.y());
                    if (!clip.isNull())
                        k *= gray(clip, x + r.x(), y + r.y());
                    if (k <= 0)
                        continue;
                    const float cb[3] = {dp[0] / ab, dp[1] / ab, dp[2] / ab};
                    float cs[3] = {cb[0], cb[1], cb[2]};
                    prep.apply(cs[0], cs[1], cs[2]);
                    float res[3];
                    if (mode == BlendMode::Normal || mode == BlendMode::PassThrough || mode == BlendMode::Dissolve) {
                        res[0] = cs[0];
                        res[1] = cs[1];
                        res[2] = cs[2];
                    } else {
                        blendColor(mode, cb, cs, res);
                    }
                    for (int c = 0; c < 3; ++c)
                        dp[c] = (cb[c] + (clamp01(res[c]) - cb[c]) * k) * ab;
                }
            }
        });
    }
};

} // namespace

float blendChannel(BlendMode mode, float cb, float cs)
{
    switch (mode) {
    case BlendMode::Normal:
    case BlendMode::Dissolve:
    case BlendMode::PassThrough:
    case BlendMode::Count:
        return cs;
    case BlendMode::Darken: return std::min(cb, cs);
    case BlendMode::Multiply: return cb * cs;
    case BlendMode::ColorBurn: return colorBurn(cb, cs);
    case BlendMode::LinearBurn: return std::max(0.f, cb + cs - 1);
    case BlendMode::Lighten: return std::max(cb, cs);
    case BlendMode::Screen: return cb + cs - cb * cs;
    case BlendMode::ColorDodge: return colorDodge(cb, cs);
    case BlendMode::LinearDodge: return std::min(1.f, cb + cs);
    case BlendMode::Overlay: return cb <= 0.5f ? 2 * cs * cb : 1 - 2 * (1 - cs) * (1 - cb);
    case BlendMode::SoftLight: return softLight(cb, cs);
    case BlendMode::HardLight: return cs <= 0.5f ? 2 * cs * cb : 1 - 2 * (1 - cs) * (1 - cb);
    case BlendMode::VividLight: return cs <= 0.5f ? colorBurn(cb, 2 * cs) : colorDodge(cb, 2 * (cs - 0.5f));
    case BlendMode::LinearLight: return clamp01(cb + 2 * cs - 1);
    case BlendMode::PinLight: return cs <= 0.5f ? std::min(cb, 2 * cs) : std::max(cb, 2 * cs - 1);
    case BlendMode::HardMix: return cb + cs >= 1.f ? 1.f : 0.f;
    case BlendMode::Difference: return std::abs(cb - cs);
    case BlendMode::Exclusion: return cb + cs - 2 * cb * cs;
    case BlendMode::Subtract: return std::max(0.f, cb - cs);
    case BlendMode::Divide: return cs <= 0 ? (cb > 0 ? 1.f : 0.f) : std::min(1.f, cb / cs);
    case BlendMode::DarkerColor:
    case BlendMode::LighterColor:
    case BlendMode::Hue:
    case BlendMode::Saturation:
    case BlendMode::Color:
    case BlendMode::Luminosity:
        return cs; // non séparables : voir blendColor
    }
    return cs;
}

void blendColor(BlendMode mode, const float cb[3], const float cs[3], float out[3])
{
    switch (mode) {
    case BlendMode::DarkerColor: {
        const bool src = lum(cs) < lum(cb);
        for (int i = 0; i < 3; ++i)
            out[i] = src ? cs[i] : cb[i];
        return;
    }
    case BlendMode::LighterColor: {
        const bool src = lum(cs) > lum(cb);
        for (int i = 0; i < 3; ++i)
            out[i] = src ? cs[i] : cb[i];
        return;
    }
    case BlendMode::Hue: {
        float t[3];
        setSat(cs, sat(cb), t);
        setLum(t, lum(cb), out);
        return;
    }
    case BlendMode::Saturation: {
        float t[3];
        setSat(cb, sat(cs), t);
        setLum(t, lum(cb), out);
        return;
    }
    case BlendMode::Color:
        setLum(cs, lum(cb), out);
        return;
    case BlendMode::Luminosity:
        setLum(cb, lum(cs), out);
        return;
    default:
        for (int i = 0; i < 3; ++i)
            out[i] = blendChannel(mode, cb[i], cs[i]);
        return;
    }
}

QImage Compositor::content(const Layer &layer, const QSize &canvas)
{
    // Calque de pixels déjà à la taille du canevas : aucune copie (et pas de référence gardée,
    // pour que la peinture en place ne force pas de duplication de l'image).
    if (layer.type == LayerType::Pixel && layer.offset.isNull() && layer.image.size() == canvas
        && layer.image.format() == QImage::Format_ARGB32_Premultiplied) {
        m_content.remove(layer.id);
        return layer.image;
    }
    const QString key = contentKey(layer) + QStringLiteral("#%1x%2").arg(canvas.width()).arg(canvas.height());
    auto it = m_content.find(layer.id);
    if (it != m_content.end() && it->key == key)
        return it->image;
    QImage img = renderLayerContent(layer, canvas);
    m_content.insert(layer.id, {key, img});
    return img;
}

QImage Compositor::styledContent(const Layer &layer, const QSize &canvas)
{
    const QImage raw = content(layer, canvas);
    if (!layer.style.any() && layer.fillOpacity >= 1.0)
        return raw;
    const QString key = contentKey(layer) + QStringLiteral("#%1x%2|").arg(canvas.width()).arg(canvas.height())
                        + styleKey(layer.style, layer.fillOpacity);
    auto it = m_styled.find(layer.id);
    if (it != m_styled.end() && it->key == key)
        return it->image;
    QImage img = renderStyled(raw, layer.style, layer.fillOpacity);
    m_styled.insert(layer.id, {key, img});
    return img;
}

void Compositor::clear()
{
    m_content.clear();
    m_styled.clear();
}

QImage Compositor::render(const Document &doc, const QRect &roiIn)
{
    const QRect roi = roiIn.isEmpty() ? doc.rect() : roiIn.intersected(doc.rect());
    QImage out(roi.size(), QImage::Format_ARGB32_Premultiplied);
    if (roi.isEmpty())
        return out;
    // Les caches des calques supprimés sont purgés de temps en temps.
    if (m_content.size() > doc.layerCount() * 2 + 8) {
        QHash<QString, Entry> keep;
        for (const Layer *l : doc.flatten())
            if (m_content.contains(l->id))
                keep.insert(l->id, m_content.value(l->id));
        m_content = keep;
        m_styled.clear();
    }
    Buffer buf(roi);
    Renderer(*this, doc).compositeList(doc.layers, buf);
    parallelRows(roi.height(), [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            const float *s = buf.row(y);
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < roi.width(); ++x) {
                const float al = clamp01(s[x * 4 + 3]);
                const int A = int(al * 255.f + 0.5f);
                auto ch = [&](int c) { return std::min(A, int(clamp01(s[x * 4 + c]) * 255.f + 0.5f)); };
                o[x] = qRgba(ch(0), ch(1), ch(2), A);
            }
        }
    });
    return out;
}

QImage flattenDocument(const Document &doc)
{
    Compositor c;
    return c.render(doc);
}

} // namespace mt::photo
