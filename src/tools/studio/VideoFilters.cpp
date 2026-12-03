#include "tools/studio/VideoFilters.h"

#include "tools/editor/ColorLut.h"

#include <QtMath>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <vector>

namespace mt::studio {

QList<FilterTypeInfo> videoFilterTypes()
{
    return {{"color_correction", QObject::tr("Correction des couleurs"), false},
            {"chroma_key", QObject::tr("Incrustation chroma (fond vert)"), false},
            {"color_key", QObject::tr("Incrustation de couleur"), false},
            {"lut", QObject::tr("Appliquer une LUT (.cube)"), false},
            {"sharpen", QObject::tr("Netteté"), false},
            {"blur", QObject::tr("Flou"), false},
            {"rounded", QObject::tr("Coins arrondis et bordure"), false},
            {"image_mask", QObject::tr("Masque d'image / fusion"), false},
            {"scroll", QObject::tr("Défilement"), false}};
}

PropertyList videoFilterProperties(const QString &type)
{
    using P = Property;
    if (type == QLatin1String("color_correction"))
        return {P::slider("gamma", QObject::tr("Gamma"), 0, -3, 3, 0.01),
                P::slider("contrast", QObject::tr("Contraste"), 0, -100, 100, 1, "%"),
                P::slider("brightness", QObject::tr("Luminosité"), 0, -100, 100, 1, "%"),
                P::slider("saturation", QObject::tr("Saturation"), 0, -100, 300, 1, "%"),
                P::slider("hue", QObject::tr("Rotation de teinte"), 0, -180, 180, 1, "°"),
                P::slider("opacity", QObject::tr("Opacité"), 100, 0, 100, 1, "%"),
                P::color("multiply", QObject::tr("Couleur (multiplication)"), Qt::white)};
    if (type == QLatin1String("chroma_key"))
        return {P::list("key", QObject::tr("Type de couleur clé"),
                        {{QObject::tr("Vert"), "green"}, {QObject::tr("Bleu"), "blue"},
                         {QObject::tr("Magenta"), "magenta"}, {QObject::tr("Personnalisée"), "custom"}},
                        "green"),
                P::color("color", QObject::tr("Couleur clé"), QColor(0, 255, 0)).when("key", "custom"),
                P::slider("similarity", QObject::tr("Similarité"), 400, 1, 1000),
                P::slider("smoothness", QObject::tr("Douceur"), 80, 1, 1000),
                P::slider("spill", QObject::tr("Réduction du débordement"), 100, 1, 1000),
                P::slider("opacity", QObject::tr("Opacité"), 100, 0, 100, 1, "%")};
    if (type == QLatin1String("color_key"))
        return {P::color("color", QObject::tr("Couleur clé"), QColor(0, 255, 0)),
                P::slider("similarity", QObject::tr("Similarité"), 80, 1, 1000),
                P::slider("smoothness", QObject::tr("Douceur"), 50, 1, 1000)};
    if (type == QLatin1String("lut"))
        return {P::path("path", QObject::tr("Fichier LUT"), QObject::tr("LUT 3D (*.cube)")),
                P::slider("amount", QObject::tr("Intensité"), 100, 0, 100, 1, "%")};
    if (type == QLatin1String("sharpen"))
        return {P::slider("amount", QObject::tr("Netteté"), 30, 0, 100, 1, "%")};
    if (type == QLatin1String("blur"))
        return {P::slider("radius", QObject::tr("Rayon"), 6, 1, 60, 1, "px")};
    if (type == QLatin1String("rounded"))
        return {P::slider("radius", QObject::tr("Rayon des coins"), 24, 0, 500, 1, "px"),
                P::slider("border", QObject::tr("Épaisseur de bordure"), 0, 0, 60, 1, "px"),
                P::color("borderColor", QObject::tr("Couleur de bordure"), Qt::white),
                P::boolean("circle", QObject::tr("Découpe en cercle"), false)};
    if (type == QLatin1String("image_mask"))
        return {P::path("path", QObject::tr("Image"), QObject::tr("Images (*.png *.jpg *.jpeg *.bmp *.webp)")),
                P::list("mode", QObject::tr("Type"),
                        {{QObject::tr("Masque alpha (canal alpha)"), "alpha"},
                         {QObject::tr("Masque alpha (luminosité)"), "luma"},
                         {QObject::tr("Fusion : multiplication"), "multiply"},
                         {QObject::tr("Fusion : addition"), "add"}},
                        "alpha"),
                P::boolean("invert", QObject::tr("Inverser le masque"), false)};
    if (type == QLatin1String("scroll"))
        return {P::slider("speedX", QObject::tr("Vitesse horizontale"), 50, -1000, 1000, 1, "px/s"),
                P::slider("speedY", QObject::tr("Vitesse verticale"), 0, -1000, 1000, 1, "px/s"),
                P::boolean("loop", QObject::tr("Boucler"), true)};
    return {};
}

namespace {

template <typename Fn>
void parallelRows(int height, Fn fn)
{
    const int chunks = qMin(height, qMax(1, QThread::idealThreadCount() * 2));
    if (chunks <= 1 || height < 64) {
        fn(0, height);
        return;
    }
    std::vector<std::pair<int, int>> ranges;
    for (int i = 0; i < chunks; ++i)
        ranges.emplace_back(height * i / chunks, height * (i + 1) / chunks);
    QtConcurrent::blockingMap(ranges, [&](const std::pair<int, int> &r) { fn(r.first, r.second); });
}

inline float clamp01(float v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

inline float smoothPow(float v)
{
    v = clamp01(v);
    return std::pow(v, 1.5f);
}

QImage colorCorrection(QImage img, const QVariantMap &s)
{
    const double gamma = s.value("gamma", 0).toDouble();
    const double contrast = s.value("contrast", 0).toDouble() / 100.0;
    const double brightness = s.value("brightness", 0).toDouble() / 100.0;
    const double saturation = 1.0 + s.value("saturation", 0).toDouble() / 100.0;
    const double hue = s.value("hue", 0).toDouble();
    const double opacity = s.value("opacity", 100).toDouble() / 100.0;
    const QColor mul(s.value("multiply", QStringLiteral("#ffffffff")).toString());

    // Gamma, contraste, luminosité : tables par canal (8 bits).
    const double g = gamma < 0 ? 1.0 / (1.0 - gamma) : 1.0 + gamma;
    const double cf = contrast >= 0 ? 1.0 + contrast * 3 : 1.0 + contrast;
    quint8 lut[3][256];
    const double m[3] = {mul.redF(), mul.greenF(), mul.blueF()};
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < 256; ++i) {
            double v = i / 255.0;
            v = std::pow(v, 1.0 / g);
            v = (v - 0.5) * cf + 0.5 + brightness;
            v *= m[c];
            lut[c][i] = quint8(std::clamp(v, 0.0, 1.0) * 255.0 + 0.5);
        }

    // Saturation + rotation de teinte : matrice 3×3 (rotation autour de l'axe des gris).
    const double a = hue * M_PI / 180.0;
    const double cosA = std::cos(a), sinA = std::sin(a);
    const double k = 1.0 / 3.0, sq = std::sqrt(k);
    double h[3][3] = {{cosA + (1 - cosA) * k, k * (1 - cosA) - sq * sinA, k * (1 - cosA) + sq * sinA},
                      {k * (1 - cosA) + sq * sinA, cosA + k * (1 - cosA), k * (1 - cosA) - sq * sinA},
                      {k * (1 - cosA) - sq * sinA, k * (1 - cosA) + sq * sinA, cosA + k * (1 - cosA)}};
    const double lr = 0.2126, lg = 0.7152, lb = 0.0722;
    const double sm[3][3] = {{lr * (1 - saturation) + saturation, lg * (1 - saturation), lb * (1 - saturation)},
                             {lr * (1 - saturation), lg * (1 - saturation) + saturation, lb * (1 - saturation)},
                             {lr * (1 - saturation), lg * (1 - saturation), lb * (1 - saturation) + saturation}};
    float mat[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            double v = 0;
            for (int i = 0; i < 3; ++i)
                v += sm[r][i] * h[i][c];
            mat[r][c] = float(v);
        }
    const bool colorMatrix = std::fabs(saturation - 1) > 1e-3 || std::fabs(hue) > 1e-3;
    const int alphaMul = int(std::lround(opacity * 256));

    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width();
    parallelRows(img.height(), [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb px = line[x];
                int al = qAlpha(px);
                if (al == 0)
                    continue;
                // Dé-prémultiplication pour travailler sur les vraies couleurs.
                int r = qRed(px), gg = qGreen(px), b = qBlue(px);
                if (al < 255) {
                    r = r * 255 / al;
                    gg = gg * 255 / al;
                    b = b * 255 / al;
                }
                r = lut[0][qMin(r, 255)];
                gg = lut[1][qMin(gg, 255)];
                b = lut[2][qMin(b, 255)];
                if (colorMatrix) {
                    const float fr = r, fg = gg, fb = b;
                    r = std::clamp(int(mat[0][0] * fr + mat[0][1] * fg + mat[0][2] * fb), 0, 255);
                    gg = std::clamp(int(mat[1][0] * fr + mat[1][1] * fg + mat[1][2] * fb), 0, 255);
                    b = std::clamp(int(mat[2][0] * fr + mat[2][1] * fg + mat[2][2] * fb), 0, 255);
                }
                al = (al * alphaMul) >> 8;
                line[x] = qRgba(r * al / 255, gg * al / 255, b * al / 255, al);
            }
        }
    });
    return img;
}

QImage keyFilter(QImage img, const QVariantMap &s, bool chroma)
{
    QColor key;
    if (chroma) {
        const QString t = s.value("key", QStringLiteral("green")).toString();
        if (t == QLatin1String("blue"))
            key = QColor(0, 0, 255);
        else if (t == QLatin1String("magenta"))
            key = QColor(255, 0, 255);
        else if (t == QLatin1String("custom"))
            key = QColor(s.value("color", QStringLiteral("#ff00ff00")).toString());
        else
            key = QColor(0, 255, 0);
    } else {
        key = QColor(s.value("color", QStringLiteral("#ff00ff00")).toString());
    }
    const float similarity = float(s.value("similarity", chroma ? 400 : 80).toDouble() / 1000.0);
    const float smoothness = float(qMax(0.001, s.value("smoothness", chroma ? 80 : 50).toDouble() / 1000.0));
    const float spill = float(qMax(0.001, s.value("spill", 100).toDouble() / 1000.0));
    const float opacity = float(s.value("opacity", 100).toDouble() / 100.0);

    // Chrominance BT.709 (Cb, Cr centrés sur 0,5).
    auto cbcr = [](float r, float g, float b, float &cb, float &cr) {
        cb = -0.100644f * r - 0.338572f * g + 0.439216f * b + 0.501961f;
        cr = 0.439216f * r - 0.398942f * g - 0.040274f * b + 0.501961f;
    };
    float kcb, kcr;
    cbcr(float(key.redF()), float(key.greenF()), float(key.blueF()), kcb, kcr);
    const float kr = float(key.redF()), kg = float(key.greenF()), kb = float(key.blueF());

    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width();
    parallelRows(img.height(), [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb px = line[x];
                const int al = qAlpha(px);
                if (al == 0)
                    continue;
                float r = qRed(px) / 255.f, g = qGreen(px) / 255.f, b = qBlue(px) / 255.f;
                const float inv = al < 255 ? 255.f / al : 1.f;
                r *= inv;
                g *= inv;
                b *= inv;
                float dist;
                if (chroma) {
                    float cb, cr;
                    cbcr(r, g, b, cb, cr);
                    dist = std::sqrt((cb - kcb) * (cb - kcb) + (cr - kcr) * (cr - kcr));
                } else {
                    dist = std::sqrt((r - kr) * (r - kr) + (g - kg) * (g - kg) + (b - kb) * (b - kb));
                }
                const float base = dist - similarity;
                const float mask = smoothPow(base / smoothness);
                if (chroma) {
                    const float spillVal = smoothPow(base / spill);
                    const float desat = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                    r = desat + (r - desat) * spillVal;
                    g = desat + (g - desat) * spillVal;
                    b = desat + (b - desat) * spillVal;
                }
                const float a = clamp01(al / 255.f * mask * opacity);
                line[x] = qRgba(int(clamp01(r) * a * 255.f + 0.5f), int(clamp01(g) * a * 255.f + 0.5f),
                                int(clamp01(b) * a * 255.f + 0.5f), int(a * 255.f + 0.5f));
            }
        }
    });
    return img;
}

QImage boxBlur(const QImage &src, int radius)
{
    if (radius <= 0)
        return src;
    // Trois passes de flou par boîte ≈ flou gaussien ; calcul sur une version réduite si gros rayon.
    QImage img = src.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int downscale = radius > 12 ? 4 : (radius > 6 ? 2 : 1);
    if (downscale > 1)
        img = img.scaled(qMax(1, img.width() / downscale), qMax(1, img.height() / downscale), Qt::IgnoreAspectRatio,
                         Qt::SmoothTransformation);
    const int r = qMax(1, radius / downscale);
    const int w = img.width(), h = img.height();
    QImage tmp(w, h, QImage::Format_ARGB32_Premultiplied);
    auto pass = [&](const QImage &in, QImage &out, bool horizontal) {
        const int len = horizontal ? w : h;
        const int lines = horizontal ? h : w;
        parallelRows(lines, [&](int l0, int l1) {
            std::vector<int> acc(4);
            for (int l = l0; l < l1; ++l) {
                auto at = [&](int i) -> QRgb {
                    i = std::clamp(i, 0, len - 1);
                    return horizontal ? reinterpret_cast<const QRgb *>(in.constScanLine(l))[i]
                                      : reinterpret_cast<const QRgb *>(in.constScanLine(i))[l];
                };
                int sa = 0, sr = 0, sg = 0, sb = 0;
                for (int i = -r; i <= r; ++i) {
                    const QRgb p = at(i);
                    sa += qAlpha(p);
                    sr += qRed(p);
                    sg += qGreen(p);
                    sb += qBlue(p);
                }
                const int n = 2 * r + 1;
                for (int i = 0; i < len; ++i) {
                    const QRgb v = qRgba(sr / n, sg / n, sb / n, sa / n);
                    if (horizontal)
                        reinterpret_cast<QRgb *>(out.scanLine(l))[i] = v;
                    else
                        reinterpret_cast<QRgb *>(out.scanLine(i))[l] = v;
                    const QRgb add = at(i + r + 1), sub = at(i - r);
                    sa += qAlpha(add) - qAlpha(sub);
                    sr += qRed(add) - qRed(sub);
                    sg += qGreen(add) - qGreen(sub);
                    sb += qBlue(add) - qBlue(sub);
                }
            }
        });
    };
    for (int i = 0; i < 3; ++i) {
        pass(img, tmp, true);
        pass(tmp, img, false);
    }
    if (downscale > 1)
        img = img.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return img;
}

QImage sharpen(const QImage &src, double amount)
{
    if (amount <= 0)
        return src;
    // Masque flou : image + amount × (image − flou).
    QImage img = src.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage soft = boxBlur(img, 1);
    const int w = img.width();
    const int k = int(amount * 2.5 * 256);
    parallelRows(img.height(), [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            const auto *bl = reinterpret_cast<const QRgb *>(soft.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb p = line[x], q = bl[x];
                const int a = qAlpha(p);
                auto ch = [&](int v, int bv) { return std::clamp(v + (((v - bv) * k) >> 8), 0, a); };
                line[x] = qRgba(ch(qRed(p), qRed(q)), ch(qGreen(p), qGreen(q)), ch(qBlue(p), qBlue(q)), a);
            }
        }
    });
    return img;
}

QImage rounded(const QImage &src, const QVariantMap &s)
{
    QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF r(out.rect());
    QPainterPath path;
    if (s.value("circle", false).toBool()) {
        const double d = std::min(r.width(), r.height());
        path.addEllipse(QRectF(r.center().x() - d / 2, r.center().y() - d / 2, d, d));
    } else {
        const double radius = std::min(s.value("radius", 24).toDouble(), std::min(r.width(), r.height()) / 2);
        path.addRoundedRect(r, radius, radius);
    }
    p.setClipPath(path);
    p.drawImage(0, 0, src);
    const double border = s.value("border", 0).toDouble();
    if (border > 0) {
        p.setClipping(false);
        QPen pen(QColor(s.value("borderColor", QStringLiteral("#ffffffff")).toString()), border * 2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.setClipPath(path);
        p.drawPath(path);
    }
    return out;
}

QImage imageMask(QImage img, const QVariantMap &s)
{
    const QString path = s.value("path").toString();
    if (path.isEmpty())
        return img;
    static QMutex mutex;
    static QHash<QString, QImage> cache;
    QImage mask;
    {
        QMutexLocker lock(&mutex);
        const QString key = path + QString::number(QFileInfo(path).lastModified().toMSecsSinceEpoch());
        if (!cache.contains(key))
            cache.insert(key, QImage(path).convertToFormat(QImage::Format_ARGB32));
        mask = cache.value(key);
    }
    if (mask.isNull())
        return img;
    mask = mask.scaled(img.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString mode = s.value("mode", QStringLiteral("alpha")).toString();
    const bool invert = s.value("invert", false).toBool();
    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width();
    parallelRows(img.height(), [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            const auto *ml = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb p = line[x], m = ml[x];
                if (mode == QLatin1String("multiply")) {
                    line[x] = qRgba(qRed(p) * qRed(m) / 255, qGreen(p) * qGreen(m) / 255, qBlue(p) * qBlue(m) / 255,
                                    qAlpha(p));
                } else if (mode == QLatin1String("add")) {
                    const int a = qAlpha(p);
                    line[x] = qRgba(qMin(a, qRed(p) + qRed(m) * a / 255), qMin(a, qGreen(p) + qGreen(m) * a / 255),
                                    qMin(a, qBlue(p) + qBlue(m) * a / 255), a);
                } else {
                    int k = mode == QLatin1String("luma") ? qGray(m) : qAlpha(m);
                    if (invert)
                        k = 255 - k;
                    line[x] = qRgba(qRed(p) * k / 255, qGreen(p) * k / 255, qBlue(p) * k / 255, qAlpha(p) * k / 255);
                }
            }
        }
    });
    return img;
}

QImage scroll(const QImage &img, const QVariantMap &s, double t)
{
    const double sx = s.value("speedX", 50).toDouble(), sy = s.value("speedY", 0).toDouble();
    const int w = img.width(), h = img.height();
    if (w <= 0 || h <= 0)
        return img;
    const bool loop = s.value("loop", true).toBool();
    double ox = std::fmod(sx * t, double(w));
    double oy = std::fmod(sy * t, double(h));
    QImage out(img.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    if (loop) {
        if (ox < 0)
            ox += w;
        if (oy < 0)
            oy += h;
        for (int dx = -1; dx <= 0; ++dx)
            for (int dy = -1; dy <= 0; ++dy)
                p.drawImage(QPointF(ox + dx * w, oy + dy * h), img);
    } else {
        p.drawImage(QPointF(sx * t, sy * t), img);
    }
    return out;
}

QImage applyLut(QImage img, const QVariantMap &s)
{
    const QString path = s.value("path").toString();
    if (path.isEmpty())
        return img;
    const auto lut = editor::CubeLut::cached(path);
    if (!lut || !lut->isValid())
        return img;
    const double amount = s.value("amount", 100).toDouble() / 100.0;
    // La LUT travaille en RGBA non prémultiplié.
    QImage graded = img.convertToFormat(QImage::Format_RGBA8888);
    lut->applyTo(graded);
    if (amount >= 0.999)
        return graded;
    QImage base = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&base);
    p.setOpacity(amount);
    p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    p.drawImage(0, 0, graded);
    p.end();
    return base;
}

} // namespace

QImage applyVideoFilter(const QImage &input, const FilterInstance &f, double timeSec)
{
    if (!f.enabled || input.isNull())
        return input;
    const QVariantMap s = withDefaults(videoFilterProperties(f.type), f.settings);
    if (f.type == QLatin1String("color_correction"))
        return colorCorrection(input, s);
    if (f.type == QLatin1String("chroma_key"))
        return keyFilter(input, s, true);
    if (f.type == QLatin1String("color_key"))
        return keyFilter(input, s, false);
    if (f.type == QLatin1String("lut"))
        return applyLut(input, s);
    if (f.type == QLatin1String("sharpen"))
        return sharpen(input, s.value("amount").toDouble() / 100.0);
    if (f.type == QLatin1String("blur"))
        return boxBlur(input, s.value("radius").toInt());
    if (f.type == QLatin1String("rounded"))
        return rounded(input, s);
    if (f.type == QLatin1String("image_mask"))
        return imageMask(input, s);
    if (f.type == QLatin1String("scroll"))
        return scroll(input, s, timeSec);
    return input;
}

QImage applyVideoFilters(const QImage &input, const QList<FilterInstance> &filters, double timeSec)
{
    QImage img = input;
    for (const FilterInstance &f : filters)
        img = applyVideoFilter(img, f, timeSec);
    return img;
}

} // namespace mt::studio
