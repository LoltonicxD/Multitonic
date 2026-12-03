#include "tools/photo/Filters.h"

#include "tools/photo/Adjustments.h"
#include "tools/photo/ImageOps.h"
#include "tools/photo/Parallel.h"

#include <QCoreApplication>
#include <QRandomGenerator>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>

namespace mt::photo {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

inline int clamp255(double v)
{
    return std::clamp(int(v + 0.5), 0, 255);
}

QImage premul(const QImage &img)
{
    return img.format() == QImage::Format_ARGB32_Premultiplied ? img : img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// Applique une fonction couleur (non prémultipliée) à chaque pixel.
QImage mapPixels(const QImage &src, const std::function<QRgb(QRgb, int, int)> &fn)
{
    QImage out = premul(src).copy();
    const int w = out.width();
    parallelRows(out.height(), [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            auto *row = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb p = row[x];
                if (qAlpha(p) == 0)
                    continue;
                const QRgb u = fn(qUnpremultiply(p), x, y);
                row[x] = qPremultiply(qRgba(qRed(u), qGreen(u), qBlue(u), qAlpha(p)));
            }
        }
    });
    return out;
}

// Déformation : pour chaque pixel de sortie, position source.
QImage remap(const QImage &src, const std::function<QPointF(double, double)> &fn, bool clampEdges = true)
{
    const QImage in = premul(src);
    QImage out(in.size(), QImage::Format_ARGB32_Premultiplied);
    const int w = in.width();
    parallelRows(in.height(), [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            auto *row = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QPointF s = fn(x + 0.5, y + 0.5);
                row[x] = ops::sampleBilinear(in, s.x(), s.y(), clampEdges);
            }
        }
    });
    return out;
}

QImage convolve3(const QImage &src, const float k[9], float bias = 0, bool keepAlpha = true)
{
    const QImage in = premul(src);
    QImage out(in.size(), QImage::Format_ARGB32_Premultiplied);
    const int w = in.width(), h = in.height();
    parallelRows(h, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            const QRgb *rows[3];
            for (int i = 0; i < 3; ++i)
                rows[i] = reinterpret_cast<const QRgb *>(in.constScanLine(std::clamp(y - 1 + i, 0, h - 1)));
            for (int x = 0; x < w; ++x) {
                float r = 0, g = 0, bl = 0;
                for (int j = 0; j < 3; ++j)
                    for (int i = 0; i < 3; ++i) {
                        const QRgb p = qUnpremultiply(rows[j][std::clamp(x - 1 + i, 0, w - 1)]);
                        const float kk = k[j * 3 + i];
                        r += qRed(p) * kk;
                        g += qGreen(p) * kk;
                        bl += qBlue(p) * kk;
                    }
                const int al = keepAlpha ? qAlpha(rows[1][x]) : 255;
                o[x] = qPremultiply(qRgba(clamp255(r + bias), clamp255(g + bias), clamp255(bl + bias), al));
            }
        }
    });
    return out;
}

// Médiane par couche (histogramme glissant), avec seuil optionnel (antipoussière).
QImage median(const QImage &src, int radius, int threshold = 0)
{
    const QImage in = premul(src);
    QImage out(in.size(), QImage::Format_ARGB32_Premultiplied);
    const int w = in.width(), h = in.height();
    const int r = std::max(1, radius);
    parallelRows(h, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            std::array<std::array<int, 256>, 4> hist{};
            int count = 0;
            auto addPx = [&](int xx, int sign) {
                if (xx < 0 || xx >= w)
                    return;
                for (int yy = std::max(0, y - r); yy <= std::min(h - 1, y + r); ++yy) {
                    const QRgb p = reinterpret_cast<const QRgb *>(in.constScanLine(yy))[xx];
                    hist[0][qRed(p)] += sign;
                    hist[1][qGreen(p)] += sign;
                    hist[2][qBlue(p)] += sign;
                    hist[3][qAlpha(p)] += sign;
                    count += sign;
                }
            };
            for (int xx = -r; xx <= r; ++xx)
                addPx(xx, 1);
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            const auto *s = reinterpret_cast<const QRgb *>(in.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                int m[4];
                for (int c = 0; c < 4; ++c) {
                    int acc = 0, v = 0;
                    const int half = (count + 1) / 2;
                    for (v = 0; v < 256; ++v) {
                        acc += hist[c][v];
                        if (acc >= half)
                            break;
                    }
                    m[c] = std::min(v, 255);
                }
                QRgb res = qRgba(std::min(m[0], m[3]), std::min(m[1], m[3]), std::min(m[2], m[3]), m[3]);
                if (threshold > 0) {
                    const QRgb p = s[x];
                    const int d = std::abs(qRed(p) - qRed(res)) + std::abs(qGreen(p) - qGreen(res)) + std::abs(qBlue(p) - qBlue(res));
                    if (d < threshold * 3)
                        res = p;
                }
                o[x] = res;
                addPx(x - r, -1);
                addPx(x + r + 1, 1);
            }
        }
    }, 4);
    return out;
}

QImage minMax(const QImage &src, int radius, bool takeMax)
{
    const QImage in = premul(src);
    QImage tmp(in.size(), QImage::Format_ARGB32_Premultiplied), out(in.size(), QImage::Format_ARGB32_Premultiplied);
    const int w = in.width(), h = in.height();
    auto pick = [takeMax](QRgb a, QRgb b) {
        const int la = qRed(a) + qGreen(a) + qBlue(a), lb = qRed(b) + qGreen(b) + qBlue(b);
        return (takeMax ? lb > la : lb < la) ? b : a;
    };
    parallelRows(h, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            const auto *s = reinterpret_cast<const QRgb *>(in.constScanLine(y));
            auto *o = reinterpret_cast<QRgb *>(tmp.scanLine(y));
            for (int x = 0; x < w; ++x) {
                QRgb best = s[x];
                for (int k = std::max(0, x - radius); k <= std::min(w - 1, x + radius); ++k)
                    best = pick(best, s[k]);
                o[x] = best;
            }
        }
    });
    parallelRows(h, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x) {
                QRgb best = reinterpret_cast<const QRgb *>(tmp.constScanLine(y))[x];
                for (int k = std::max(0, y - radius); k <= std::min(h - 1, y + radius); ++k)
                    best = pick(best, reinterpret_cast<const QRgb *>(tmp.constScanLine(k))[x]);
                o[x] = best;
            }
        }
    });
    return out;
}

// Bruit de valeur fractal (nuages).
double valueNoise(double x, double y, quint32 seed)
{
    auto hash = [seed](int ix, int iy) {
        quint32 h = quint32(ix) * 374761393u + quint32(iy) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return double(h & 0xFFFFFF) / double(0xFFFFFF);
    };
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const double fx = x - x0, fy = y - y0;
    const double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const double a = hash(x0, y0), b = hash(x0 + 1, y0), c = hash(x0, y0 + 1), d = hash(x0 + 1, y0 + 1);
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

QImage autoLevels(const QImage &src, bool perChannel)
{
    const auto h = ops::histogram(src);
    int total = 0;
    for (int i = 0; i < 256; ++i)
        total += h[i];
    if (total == 0)
        return src;
    auto bounds = [&](int ch, int &lo, int &hi) {
        const int clip = total / 200; // 0,5 %
        int acc = 0;
        for (lo = 0; lo < 255; ++lo) {
            acc += h[ch * 256 + lo];
            if (acc > clip)
                break;
        }
        acc = 0;
        for (hi = 255; hi > 0; --hi) {
            acc += h[ch * 256 + hi];
            if (acc > clip)
                break;
        }
        if (hi <= lo)
            hi = lo + 1;
    };
    int lo[4], hi[4];
    for (int c = 0; c < 4; ++c)
        bounds(c, lo[c], hi[c]);
    return mapPixels(src, [&](QRgb p, int, int) {
        auto st = [&](int v, int ch) { return clamp255((v - lo[ch]) * 255.0 / (hi[ch] - lo[ch])); };
        if (perChannel)
            return qRgb(st(qRed(p), 1), st(qGreen(p), 2), st(qBlue(p), 3));
        return qRgb(st(qRed(p), 0), st(qGreen(p), 0), st(qBlue(p), 0));
    });
}

} // namespace

QVector<FilterInfo> filterKinds()
{
    const QString blur = tr("Flou"), sharpen = tr("Renforcement"), noise = tr("Bruit"), pixel = tr("Pixellisation"),
                  distort = tr("Déformation"), stylize = tr("Esthétiques"), render = tr("Rendu"), other = tr("Divers");
    return {
        {"gaussianBlur", tr("Flou gaussien…"), blur},
        {"boxBlur", tr("Flou de l'objectif (boîte)…"), blur},
        {"motionBlur", tr("Flou de mouvement…"), blur},
        {"radialBlur", tr("Flou radial (zoom)…"), blur},
        {"tiltShift", tr("Flou de décentrement (tilt-shift)…"), blur},
        {"sharpen", tr("Plus net…"), sharpen},
        {"unsharpMask", tr("Accentuation (masque flou)…"), sharpen},
        {"highPass", tr("Passe-haut…"), sharpen},
        {"addNoise", tr("Ajout de bruit…"), noise},
        {"median", tr("Médiane…"), noise},
        {"dustScratches", tr("Antipoussière…"), noise},
        {"mosaic", tr("Mosaïque…"), pixel},
        {"crystallize", tr("Cristallisation…"), pixel},
        {"halftone", tr("Demi-teintes couleur…"), pixel},
        {"twirl", tr("Tourbillon…"), distort},
        {"pinch", tr("Pincement…"), distort},
        {"spherize", tr("Sphérisation…"), distort},
        {"ripple", tr("Ondulation…"), distort},
        {"wave", tr("Onde…"), distort},
        {"polar", tr("Coordonnées polaires…"), distort},
        {"offset", tr("Décalage…"), distort},
        {"emboss", tr("Estampage…"), stylize},
        {"findEdges", tr("Tracé des contours"), stylize},
        {"glowingEdges", tr("Contours lumineux…"), stylize},
        {"solarize", tr("Solarisation"), stylize},
        {"oilPaint", tr("Peinture à l'huile…"), stylize},
        {"vignette", tr("Vignettage…"), render},
        {"clouds", tr("Nuages…"), render},
        {"lensFlare", tr("Halo lumineux…"), render},
        {"maximum", tr("Maximum…"), other},
        {"minimum", tr("Minimum…"), other},
        {"shadowsHighlights", tr("Tons foncés/Tons clairs…"), other},
    };
}

QString filterName(const QString &key)
{
    if (key == QLatin1String("autoTone"))
        return tr("Tons automatiques");
    if (key == QLatin1String("autoContrast"))
        return tr("Contraste automatique");
    if (key == QLatin1String("desaturate"))
        return tr("Désaturation");
    if (key == QLatin1String("equalize"))
        return tr("Égaliser");
    for (const auto &f : filterKinds())
        if (f.key == key) {
            QString n = f.name;
            if (n.endsWith(QStringLiteral("…")))
                n.chop(1);
            return n;
        }
    return key;
}

ParamList filterParams(const QString &key)
{
    using P = ParamDef;
    if (key == "gaussianBlur")
        return {P::real("radius", tr("Rayon"), 0.1, 250, 4, 1, " px")};
    if (key == "boxBlur")
        return {P::integer("radius", tr("Rayon"), 1, 100, 5, " px")};
    if (key == "motionBlur")
        return {P::integer("angle", tr("Angle"), -90, 90, 0, "°"), P::integer("distance", tr("Distance"), 1, 500, 20, " px")};
    if (key == "radialBlur")
        return {P::integer("amount", tr("Intensité"), 1, 100, 15), P::integer("cx", tr("Centre horizontal"), 0, 100, 50, " %"),
                P::integer("cy", tr("Centre vertical"), 0, 100, 50, " %")};
    if (key == "tiltShift")
        return {P::real("radius", tr("Flou"), 1, 100, 12, 1, " px"), P::integer("center", tr("Position de la zone nette"), 0, 100, 50, " %"),
                P::integer("height", tr("Hauteur de la zone nette"), 0, 100, 20, " %"),
                P::integer("transition", tr("Transition"), 1, 100, 25, " %")};
    if (key == "sharpen")
        return {P::integer("amount", tr("Intensité"), 1, 300, 60, " %")};
    if (key == "unsharpMask")
        return {P::integer("amount", tr("Gain"), 1, 500, 100, " %"), P::real("radius", tr("Rayon"), 0.1, 100, 1.5, 1, " px"),
                P::integer("threshold", tr("Seuil"), 0, 255, 0, tr(" niveaux"))};
    if (key == "highPass")
        return {P::real("radius", tr("Rayon"), 0.1, 250, 10, 1, " px")};
    if (key == "addNoise")
        return {P::real("amount", tr("Quantité"), 0.1, 100, 10, 1, " %"),
                P::choice("distribution", tr("Répartition"), {tr("Uniforme"), tr("Gaussienne")}, 1),
                P::boolean("mono", tr("Monochromatique"), false)};
    if (key == "median")
        return {P::integer("radius", tr("Rayon"), 1, 30, 2, " px")};
    if (key == "dustScratches")
        return {P::integer("radius", tr("Rayon"), 1, 30, 2, " px"), P::integer("threshold", tr("Seuil"), 0, 255, 10, tr(" niveaux"))};
    if (key == "mosaic")
        return {P::integer("size", tr("Taille de cellule"), 2, 200, 12, " px")};
    if (key == "crystallize")
        return {P::integer("size", tr("Taille de cellule"), 3, 300, 20, " px")};
    if (key == "halftone")
        return {P::integer("radius", tr("Rayon maximal"), 2, 60, 6, " px")};
    if (key == "twirl")
        return {P::integer("angle", tr("Angle"), -999, 999, 120, "°")};
    if (key == "pinch")
        return {P::integer("amount", tr("Intensité"), -100, 100, 50, " %")};
    if (key == "spherize")
        return {P::integer("amount", tr("Intensité"), -100, 100, 60, " %")};
    if (key == "ripple")
        return {P::integer("amount", tr("Intensité"), -999, 999, 100, " %"),
                P::choice("size", tr("Taille"), {tr("Petite"), tr("Moyenne"), tr("Grande")}, 1)};
    if (key == "wave")
        return {P::integer("amplitude", tr("Amplitude"), 1, 200, 12, " px"), P::integer("wavelength", tr("Longueur d'onde"), 2, 999, 80, " px"),
                P::choice("direction", tr("Direction"), {tr("Horizontale"), tr("Verticale"), tr("Les deux")})};
    if (key == "polar")
        return {P::choice("mode", tr("Conversion"), {tr("Rectangulaire vers polaire"), tr("Polaire vers rectangulaire")})};
    if (key == "offset")
        return {P::integer("dx", tr("Horizontal"), -5000, 5000, 100, " px"), P::integer("dy", tr("Vertical"), -5000, 5000, 0, " px"),
                P::choice("edges", tr("Zones non définies"), {tr("Répéter l'image (enroulement)"), tr("Transparent"), tr("Répéter les bords")})};
    if (key == "emboss")
        return {P::integer("angle", tr("Angle"), -180, 180, 135, "°"), P::integer("height", tr("Hauteur"), 1, 10, 3, " px"),
                P::integer("amount", tr("Quantité"), 1, 500, 100, " %"), P::boolean("color", tr("Garder les couleurs"), false)};
    if (key == "glowingEdges")
        return {P::integer("width", tr("Largeur des contours"), 1, 14, 2), P::integer("brightness", tr("Luminosité"), 0, 20, 8)};
    if (key == "oilPaint")
        return {P::integer("radius", tr("Rayon"), 1, 10, 4, " px"), P::integer("levels", tr("Niveaux"), 4, 64, 20)};
    if (key == "vignette")
        return {P::integer("amount", tr("Intensité"), -100, 100, -60), P::integer("size", tr("Taille"), 0, 100, 50, " %"),
                P::integer("roundness", tr("Rondeur"), -100, 100, 0), P::integer("feather", tr("Contour progressif"), 0, 100, 50, " %")};
    if (key == "clouds")
        return {P::integer("scale", tr("Échelle"), 5, 1000, 200, " px"), P::integer("detail", tr("Détail"), 1, 8, 6),
                P::integer("seed", tr("Variante"), 1, 9999, 1)};
    if (key == "lensFlare")
        return {P::integer("cx", tr("Centre horizontal"), 0, 100, 30, " %"), P::integer("cy", tr("Centre vertical"), 0, 100, 30, " %"),
                P::integer("brightness", tr("Luminosité"), 10, 300, 100, " %")};
    if (key == "maximum" || key == "minimum")
        return {P::integer("radius", tr("Rayon"), 1, 50, 2, " px")};
    if (key == "shadowsHighlights")
        return {P::integer("shadows", tr("Tons foncés"), 0, 100, 35, " %"), P::integer("highlights", tr("Tons clairs"), 0, 100, 0, " %"),
                P::real("radius", tr("Rayon"), 1, 200, 30, 0, " px")};
    return {};
}

bool filterIsInstant(const QString &key)
{
    return filterParams(key).isEmpty();
}

QImage applyFilter(const QString &key, const QImage &source, const QVariantMap &p, const FilterContext &ctx)
{
    const QImage src = premul(source);
    const int w = src.width(), h = src.height();
    if (src.isNull())
        return src;

    if (key == "gaussianBlur")
        return ops::gaussianBlur(src, num(p, "radius", 4));
    if (key == "boxBlur")
        return ops::boxBlur(src, int(num(p, "radius", 5)));
    if (key == "motionBlur") {
        const double a = qDegreesToRadians(num(p, "angle"));
        const double dist = num(p, "distance", 20);
        const int n = std::max(2, int(dist));
        const double dx = std::cos(a), dy = -std::sin(a);
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    int r = 0, g = 0, b = 0, al = 0;
                    for (int i = 0; i < n; ++i) {
                        const double t = (double(i) / (n - 1) - 0.5) * dist;
                        const int sx = std::clamp(int(x + dx * t + 0.5), 0, w - 1), sy = std::clamp(int(y + dy * t + 0.5), 0, h - 1);
                        const QRgb q = reinterpret_cast<const QRgb *>(src.constScanLine(sy))[sx];
                        r += qRed(q);
                        g += qGreen(q);
                        b += qBlue(q);
                        al += qAlpha(q);
                    }
                    o[x] = qRgba(r / n, g / n, b / n, al / n);
                }
            }
        });
        return out;
    }
    if (key == "radialBlur") {
        const double amount = num(p, "amount", 15) / 100.0;
        const QPointF c(w * num(p, "cx", 50) / 100.0, h * num(p, "cy", 50) / 100.0);
        const int n = 24;
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    int r = 0, g = 0, b = 0, al = 0;
                    for (int i = 0; i < n; ++i) {
                        const double s = 1.0 - amount * i / n * 0.5;
                        const QRgb q = ops::sampleBilinear(src, c.x() + (x + 0.5 - c.x()) * s, c.y() + (y + 0.5 - c.y()) * s);
                        r += qRed(q);
                        g += qGreen(q);
                        b += qBlue(q);
                        al += qAlpha(q);
                    }
                    o[x] = qRgba(r / n, g / n, b / n, al / n);
                }
            }
        });
        return out;
    }
    if (key == "tiltShift") {
        const QImage blurred = ops::gaussianBlur(src, num(p, "radius", 12));
        QImage mask(src.size(), QImage::Format_Grayscale8);
        const double center = h * num(p, "center", 50) / 100.0;
        const double half = h * num(p, "height", 20) / 200.0;
        const double trans = std::max(1.0, h * num(p, "transition", 25) / 100.0);
        for (int y = 0; y < h; ++y) {
            const double d = std::max(0.0, std::abs(y - center) - half);
            const double t = std::clamp(d / trans, 0.0, 1.0);
            std::memset(mask.scanLine(y), clamp255(t * t * (3 - 2 * t) * 255), size_t(w));
        }
        QImage out;
        ops::blendByMask(out, src, blurred, mask, {});
        return out;
    }
    if (key == "sharpen") {
        const float a = float(num(p, "amount", 60) / 100.0);
        const float k[9] = {0, -a, 0, -a, 1 + 4 * a, -a, 0, -a, 0};
        return convolve3(src, k);
    }
    if (key == "unsharpMask") {
        const double amount = num(p, "amount", 100) / 100.0;
        const int thr = int(num(p, "threshold"));
        const QImage blurred = ops::gaussianBlur(src, num(p, "radius", 1.5));
        QImage out = src.copy();
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                const auto *bl = reinterpret_cast<const QRgb *>(blurred.constScanLine(y));
                for (int x = 0; x < w; ++x) {
                    const QRgb s = qUnpremultiply(o[x]), b = qUnpremultiply(bl[x]);
                    auto ch = [&](int sv, int bv) {
                        const int d = sv - bv;
                        if (std::abs(d) < thr)
                            return sv;
                        return clamp255(sv + d * amount);
                    };
                    o[x] = qPremultiply(qRgba(ch(qRed(s), qRed(b)), ch(qGreen(s), qGreen(b)), ch(qBlue(s), qBlue(b)), qAlpha(o[x])));
                }
            }
        });
        return out;
    }
    if (key == "highPass") {
        const QImage blurred = ops::gaussianBlur(src, num(p, "radius", 10));
        QImage out = src.copy();
        for (int y = 0; y < h; ++y) {
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            const auto *bl = reinterpret_cast<const QRgb *>(blurred.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb s = qUnpremultiply(o[x]), b = qUnpremultiply(bl[x]);
                o[x] = qPremultiply(qRgba(clamp255(qRed(s) - qRed(b) + 128), clamp255(qGreen(s) - qGreen(b) + 128),
                                          clamp255(qBlue(s) - qBlue(b) + 128), qAlpha(o[x])));
            }
        }
        return out;
    }
    if (key == "addNoise") {
        const double amount = num(p, "amount", 10) / 100.0 * 255;
        const bool gaussian = int(num(p, "distribution", 1)) == 1;
        const bool mono = flag(p, "mono");
        const quint32 seed = ctx.seed;
        return mapPixels(src, [&](QRgb px, int x, int y) {
            QRandomGenerator rng(quint32(x) * 73856093u ^ quint32(y) * 19349663u ^ seed);
            auto sample = [&]() {
                if (!gaussian)
                    return (rng.generateDouble() * 2 - 1) * amount;
                const double u1 = std::max(1e-9, rng.generateDouble()), u2 = rng.generateDouble();
                return std::sqrt(-2 * std::log(u1)) * std::cos(2 * M_PI * u2) * amount * 0.5;
            };
            const double n0 = sample();
            const double nr = n0, ng = mono ? n0 : sample(), nb = mono ? n0 : sample();
            return qRgb(clamp255(qRed(px) + nr), clamp255(qGreen(px) + ng), clamp255(qBlue(px) + nb));
        });
    }
    if (key == "median")
        return median(src, int(num(p, "radius", 2)));
    if (key == "dustScratches")
        return median(src, int(num(p, "radius", 2)), int(num(p, "threshold", 10)));
    if (key == "mosaic") {
        const int s = std::max(2, int(num(p, "size", 12)));
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        for (int by = 0; by < h; by += s)
            for (int bx = 0; bx < w; bx += s) {
                qint64 r = 0, g = 0, b = 0, a = 0, n = 0;
                const int ex = std::min(w, bx + s), ey = std::min(h, by + s);
                for (int y = by; y < ey; ++y) {
                    const auto *row = reinterpret_cast<const QRgb *>(src.constScanLine(y));
                    for (int x = bx; x < ex; ++x) {
                        r += qRed(row[x]);
                        g += qGreen(row[x]);
                        b += qBlue(row[x]);
                        a += qAlpha(row[x]);
                        ++n;
                    }
                }
                const QRgb c = qRgba(int(r / n), int(g / n), int(b / n), int(a / n));
                for (int y = by; y < ey; ++y) {
                    auto *row = reinterpret_cast<QRgb *>(out.scanLine(y));
                    std::fill(row + bx, row + ex, c);
                }
            }
        return out;
    }
    if (key == "crystallize") {
        const int s = std::max(3, int(num(p, "size", 20)));
        const int gw = w / s + 2, gh = h / s + 2;
        QVector<QPointF> seeds(gw * gh);
        QRandomGenerator rng(ctx.seed * 7919u + 17u);
        for (int gy = 0; gy < gh; ++gy)
            for (int gx = 0; gx < gw; ++gx)
                seeds[gy * gw + gx] = QPointF((gx + rng.generateDouble()) * s, (gy + rng.generateDouble()) * s);
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    const int cx = x / s, cy = y / s;
                    double best = 1e18;
                    QPointF bp;
                    for (int j = std::max(0, cy - 1); j <= std::min(gh - 1, cy + 1); ++j)
                        for (int i = std::max(0, cx - 1); i <= std::min(gw - 1, cx + 1); ++i) {
                            const QPointF q = seeds[j * gw + i];
                            const double d = (q.x() - x) * (q.x() - x) + (q.y() - y) * (q.y() - y);
                            if (d < best) {
                                best = d;
                                bp = q;
                            }
                        }
                    const int sx = std::clamp(int(bp.x()), 0, w - 1), sy = std::clamp(int(bp.y()), 0, h - 1);
                    o[x] = reinterpret_cast<const QRgb *>(src.constScanLine(sy))[sx];
                }
            }
        });
        return out;
    }
    if (key == "halftone") {
        const double r = std::max(2.0, num(p, "radius", 6));
        const double cell = r * 2;
        const double angles[3] = {108, 162, 90}; // C, M, Y (sens trigonométrique)
        QImage out = src.copy();
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    if (qAlpha(o[x]) == 0)
                        continue;
                    int ch[3];
                    for (int c = 0; c < 3; ++c) {
                        const double a = qDegreesToRadians(angles[c]);
                        const double ca = std::cos(a), sa = std::sin(a);
                        const double u = x * ca + y * sa, v = -x * sa + y * ca;
                        const double cu = (std::floor(u / cell) + 0.5) * cell, cv = (std::floor(v / cell) + 0.5) * cell;
                        const double px = cu * ca - cv * sa, py = cu * sa + cv * ca;
                        const QRgb s = qUnpremultiply(ops::sampleBilinear(src, px, py));
                        const int val = c == 0 ? qRed(s) : (c == 1 ? qGreen(s) : qBlue(s));
                        const double ink = 1.0 - val / 255.0;
                        const double rad = std::sqrt(ink) * r * 1.414;
                        const double d = std::hypot(u - cu, v - cv);
                        ch[c] = clamp255(std::clamp(d - rad + 0.5, 0.0, 1.0) * 255);
                    }
                    o[x] = qPremultiply(qRgba(ch[0], ch[1], ch[2], qAlpha(o[x])));
                }
            }
        });
        return out;
    }
    if (key == "twirl") {
        const double angle = qDegreesToRadians(num(p, "angle", 120));
        const QPointF c(w / 2.0, h / 2.0);
        const double radius = std::min(w, h) / 2.0;
        return remap(src, [&](double x, double y) {
            const double dx = x - c.x(), dy = y - c.y();
            const double d = std::hypot(dx, dy);
            if (d >= radius)
                return QPointF(x, y);
            const double t = 1 - d / radius;
            const double a = std::atan2(dy, dx) + angle * t * t;
            return QPointF(c.x() + std::cos(a) * d, c.y() + std::sin(a) * d);
        });
    }
    if (key == "pinch" || key == "spherize") {
        const double amount = num(p, "amount", 50) / 100.0;
        const QPointF c(w / 2.0, h / 2.0);
        const double rx = w / 2.0, ry = h / 2.0;
        const bool sph = key == "spherize";
        return remap(src, [&](double x, double y) {
            const double nx = (x - c.x()) / rx, ny = (y - c.y()) / ry;
            const double d = std::hypot(nx, ny);
            if (d >= 1 || d < 1e-9)
                return QPointF(x, y);
            double f;
            if (sph) {
                // Sphérisation : grossit (> 0) ou creuse (< 0) le centre.
                const double e = amount >= 0 ? 1 + amount : 1 / (1 - amount);
                f = std::pow(d, e - 1);
            } else {
                f = std::pow(std::sin(M_PI / 2 * d), -amount);
            }
            return QPointF(c.x() + nx * f * rx, c.y() + ny * f * ry);
        });
    }
    if (key == "ripple") {
        const double amount = num(p, "amount", 100) / 100.0 * 6;
        const double wl = std::array<double, 3>{12, 24, 48}[std::clamp(int(num(p, "size", 1)), 0, 2)];
        return remap(src, [&](double x, double y) {
            return QPointF(x + amount * std::sin(2 * M_PI * y / wl), y + amount * std::sin(2 * M_PI * x / wl));
        });
    }
    if (key == "wave") {
        const double amp = num(p, "amplitude", 12), wl = std::max(2.0, num(p, "wavelength", 80));
        const int dir = int(num(p, "direction"));
        return remap(src, [&](double x, double y) {
            const double ox = dir != 1 ? amp * std::sin(2 * M_PI * y / wl) : 0;
            const double oy = dir != 0 ? amp * std::sin(2 * M_PI * x / wl) : 0;
            return QPointF(x + ox, y + oy);
        });
    }
    if (key == "polar") {
        const bool toPolar = int(num(p, "mode")) == 0;
        const QPointF c(w / 2.0, h / 2.0);
        const double maxR = std::min(w, h) / 2.0;
        return remap(src, [&](double x, double y) {
            if (toPolar) {
                const double dx = x - c.x(), dy = y - c.y();
                double a = std::atan2(dx, -dy);
                if (a < 0)
                    a += 2 * M_PI;
                const double r = std::hypot(dx, dy) / maxR;
                return QPointF(a / (2 * M_PI) * w, r * h);
            }
            const double a = x / w * 2 * M_PI;
            const double r = y / h * maxR;
            return QPointF(c.x() + std::sin(a) * r, c.y() - std::cos(a) * r);
        });
    }
    if (key == "offset") {
        const int dx = int(num(p, "dx", 100)), dy = int(num(p, "dy"));
        const int edges = int(num(p, "edges"));
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < h; ++y) {
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x) {
                int sx = x - dx, sy = y - dy;
                if (edges == 0) {
                    sx = ((sx % w) + w) % w;
                    sy = ((sy % h) + h) % h;
                } else if (edges == 2) {
                    sx = std::clamp(sx, 0, w - 1);
                    sy = std::clamp(sy, 0, h - 1);
                } else if (sx < 0 || sy < 0 || sx >= w || sy >= h) {
                    o[x] = 0;
                    continue;
                }
                o[x] = reinterpret_cast<const QRgb *>(src.constScanLine(sy))[sx];
            }
        }
        return out;
    }
    if (key == "emboss") {
        const double a = qDegreesToRadians(num(p, "angle", 135));
        const int hgt = int(num(p, "height", 3));
        const double amount = num(p, "amount", 100) / 100.0;
        const bool keepColor = flag(p, "color");
        const int ox = int(std::round(std::cos(a) * hgt)), oy = int(std::round(-std::sin(a) * hgt));
        QImage out = src.copy();
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                const auto *r1 = reinterpret_cast<const QRgb *>(src.constScanLine(std::clamp(y - oy, 0, h - 1)));
                const auto *r2 = reinterpret_cast<const QRgb *>(src.constScanLine(std::clamp(y + oy, 0, h - 1)));
                for (int x = 0; x < w; ++x) {
                    const QRgb p1 = qUnpremultiply(r1[std::clamp(x - ox, 0, w - 1)]);
                    const QRgb p2 = qUnpremultiply(r2[std::clamp(x + ox, 0, w - 1)]);
                    const double l1 = 0.299 * qRed(p1) + 0.587 * qGreen(p1) + 0.114 * qBlue(p1);
                    const double l2 = 0.299 * qRed(p2) + 0.587 * qGreen(p2) + 0.114 * qBlue(p2);
                    const double v = (l2 - l1) * amount;
                    if (keepColor) {
                        const QRgb s = qUnpremultiply(o[x]);
                        o[x] = qPremultiply(qRgba(clamp255(qRed(s) + v), clamp255(qGreen(s) + v), clamp255(qBlue(s) + v), qAlpha(o[x])));
                    } else {
                        const int g = clamp255(128 + v);
                        o[x] = qPremultiply(qRgba(g, g, g, qAlpha(o[x])));
                    }
                }
            }
        });
        return out;
    }
    if (key == "findEdges" || key == "glowingEdges") {
        const bool glow = key == "glowingEdges";
        const int width = glow ? int(num(p, "width", 2)) : 1;
        const double bright = glow ? num(p, "brightness", 8) / 4.0 : 1.0;
        const QImage base = width > 1 ? ops::gaussianBlur(src, width * 0.6) : src;
        QImage out = src.copy();
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                const QRgb *rows[3];
                for (int i = 0; i < 3; ++i)
                    rows[i] = reinterpret_cast<const QRgb *>(base.constScanLine(std::clamp(y - 1 + i, 0, h - 1)));
                for (int x = 0; x < w; ++x) {
                    int res[3];
                    for (int c = 0; c < 3; ++c) {
                        auto v = [&](int j, int i) {
                            const QRgb q = qUnpremultiply(rows[j][std::clamp(x - 1 + i, 0, w - 1)]);
                            return c == 0 ? qRed(q) : (c == 1 ? qGreen(q) : qBlue(q));
                        };
                        const double gx = -v(0, 0) - 2 * v(1, 0) - v(2, 0) + v(0, 2) + 2 * v(1, 2) + v(2, 2);
                        const double gy = -v(0, 0) - 2 * v(0, 1) - v(0, 2) + v(2, 0) + 2 * v(2, 1) + v(2, 2);
                        const double mag = std::hypot(gx, gy) / 4.0 * bright;
                        res[c] = glow ? clamp255(mag) : clamp255(255 - mag);
                    }
                    o[x] = qPremultiply(qRgba(res[0], res[1], res[2], qAlpha(o[x])));
                }
            }
        });
        return out;
    }
    if (key == "solarize")
        return mapPixels(src, [](QRgb px, int, int) {
            auto s = [](int v) { return v > 127 ? 255 - v : v; };
            return qRgb(std::min(255, s(qRed(px)) * 2), std::min(255, s(qGreen(px)) * 2), std::min(255, s(qBlue(px)) * 2));
        });
    if (key == "oilPaint") {
        const int r = std::max(1, int(num(p, "radius", 4)));
        const int levels = std::clamp(int(num(p, "levels", 20)), 2, 64);
        QImage out = src.copy();
        parallelRows(h, [&](int a0, int b0) {
            std::vector<int> cnt(levels), sr(levels), sg(levels), sb(levels);
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    std::fill(cnt.begin(), cnt.end(), 0);
                    std::fill(sr.begin(), sr.end(), 0);
                    std::fill(sg.begin(), sg.end(), 0);
                    std::fill(sb.begin(), sb.end(), 0);
                    for (int j = std::max(0, y - r); j <= std::min(h - 1, y + r); ++j) {
                        const auto *row = reinterpret_cast<const QRgb *>(src.constScanLine(j));
                        for (int i = std::max(0, x - r); i <= std::min(w - 1, x + r); ++i) {
                            const QRgb q = qUnpremultiply(row[i]);
                            const int l = std::min(levels - 1, (qRed(q) + qGreen(q) + qBlue(q)) * levels / 766);
                            cnt[l]++;
                            sr[l] += qRed(q);
                            sg[l] += qGreen(q);
                            sb[l] += qBlue(q);
                        }
                    }
                    const int best = int(std::max_element(cnt.begin(), cnt.end()) - cnt.begin());
                    const int n = std::max(1, cnt[best]);
                    o[x] = qPremultiply(qRgba(sr[best] / n, sg[best] / n, sb[best] / n, qAlpha(o[x])));
                }
            }
        }, 4);
        return out;
    }
    if (key == "vignette") {
        const double amount = num(p, "amount", -60) / 100.0;
        const double size = num(p, "size", 50) / 100.0;
        const double round = num(p, "roundness") / 100.0;
        const double feather = std::max(0.01, num(p, "feather", 50) / 100.0);
        const double aspect = double(w) / h;
        return mapPixels(src, [&](QRgb px, int x, int y) {
            double nx = (x + 0.5) / w * 2 - 1, ny = (y + 0.5) / h * 2 - 1;
            // Rondeur : 1 = cercle, -1 = suit le cadre.
            const double k = (round + 1) / 2;
            nx *= 1 + (aspect > 1 ? (aspect - 1) * k : 0);
            ny *= 1 + (aspect < 1 ? (1 / aspect - 1) * k : 0);
            const double d = std::hypot(nx, ny) / M_SQRT2;
            const double start = 1 - size;
            double t = std::clamp((d - start * 0.9) / (feather * 0.9 + 0.05), 0.0, 1.0);
            t = t * t * (3 - 2 * t);
            auto ch = [&](int v) { return amount < 0 ? clamp255(v * (1 + amount * t)) : clamp255(v + (255 - v) * amount * t); };
            return qRgb(ch(qRed(px)), ch(qGreen(px)), ch(qBlue(px)));
        });
    }
    if (key == "clouds") {
        const double scale = std::max(5.0, num(p, "scale", 200));
        const int oct = std::clamp(int(num(p, "detail", 6)), 1, 8);
        const quint32 seed = quint32(num(p, "seed", 1));
        const QColor a = ctx.foreground, b = ctx.background;
        QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
        parallelRows(h, [&](int a0, int b0) {
            for (int y = a0; y < b0; ++y) {
                auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    double v = 0, amp = 0.5, f = 1.0 / scale, norm = 0;
                    for (int i = 0; i < oct; ++i) {
                        v += valueNoise(x * f, y * f, seed + i * 31) * amp;
                        norm += amp;
                        amp *= 0.5;
                        f *= 2;
                    }
                    v /= norm;
                    o[x] = qRgb(clamp255(a.red() + (b.red() - a.red()) * v), clamp255(a.green() + (b.green() - a.green()) * v),
                                clamp255(a.blue() + (b.blue() - a.blue()) * v));
                }
            }
        });
        return out;
    }
    if (key == "lensFlare") {
        const QPointF c(w * num(p, "cx", 30) / 100.0, h * num(p, "cy", 30) / 100.0);
        const double bright = num(p, "brightness", 100) / 100.0;
        const QPointF center(w / 2.0, h / 2.0);
        const double diag = std::hypot(w, h);
        struct Ghost { double t, r; QColor col; double a; };
        const Ghost ghosts[] = {{0.5, 0.04, QColor(255, 200, 120), 0.25}, {0.8, 0.02, QColor(120, 200, 255), 0.3},
                                {1.2, 0.06, QColor(180, 255, 160), 0.15}, {1.5, 0.03, QColor(255, 140, 200), 0.2}};
        return mapPixels(src, [&](QRgb px, int x, int y) {
            double r = qRed(px), g = qGreen(px), b = qBlue(px);
            const double d = std::hypot(x - c.x(), y - c.y()) / diag;
            const double core = std::exp(-d * d * 900) * 255 * bright;
            const double halo = std::exp(-d * d * 40) * 90 * bright;
            const double ring = std::exp(-std::pow((d - 0.08) * 60, 2)) * 40 * bright;
            r += core + halo + ring;
            g += core + halo * 0.85 + ring * 0.7;
            b += core + halo * 0.6 + ring * 0.4;
            for (const Ghost &gh : ghosts) {
                const QPointF gp = c + (center - c) * gh.t * 2;
                const double gd = std::hypot(x - gp.x(), y - gp.y()) / diag;
                if (gd < gh.r) {
                    const double k = (1 - gd / gh.r) * gh.a * 255 * bright;
                    r += gh.col.redF() * k;
                    g += gh.col.greenF() * k;
                    b += gh.col.blueF() * k;
                }
            }
            return qRgb(clamp255(r), clamp255(g), clamp255(b));
        });
    }
    if (key == "maximum")
        return minMax(src, int(num(p, "radius", 2)), true);
    if (key == "minimum")
        return minMax(src, int(num(p, "radius", 2)), false);
    if (key == "shadowsHighlights") {
        const double sh = num(p, "shadows", 35) / 100.0, hi = num(p, "highlights") / 100.0;
        // Luminance locale floue : les zones sombres sont éclaircies, les claires assombries.
        QImage lumImg(src.size(), QImage::Format_Grayscale8);
        for (int y = 0; y < h; ++y) {
            const auto *s = reinterpret_cast<const QRgb *>(src.constScanLine(y));
            uchar *o = lumImg.scanLine(y);
            for (int x = 0; x < w; ++x) {
                const QRgb u = qUnpremultiply(s[x]);
                o[x] = uchar(clamp255(0.299 * qRed(u) + 0.587 * qGreen(u) + 0.114 * qBlue(u)));
            }
        }
        const QImage local = ops::gaussianBlur(lumImg, num(p, "radius", 30));
        return mapPixels(src, [&](QRgb px, int x, int y) {
            const double l = local.constScanLine(y)[x] / 255.0;
            const double ws = std::pow(1 - l, 2) * sh * 1.6;
            const double wh = std::pow(l, 2) * hi * 1.2;
            auto ch = [&](int v) {
                double c = v / 255.0;
                c = c + (1 - c) * c * ws * 1.5 + ws * 0.15 * (1 - c);
                c = c - c * (1 - c) * wh * 1.5 - wh * 0.15 * c;
                return clamp255(c * 255);
            };
            return qRgb(ch(qRed(px)), ch(qGreen(px)), ch(qBlue(px)));
        });
    }
    if (key == "autoTone")
        return autoLevels(src, true);
    if (key == "autoContrast")
        return autoLevels(src, false);
    if (key == "desaturate")
        return mapPixels(src, [](QRgb px, int, int) {
            const int l = clamp255(0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px));
            return qRgb(l, l, l);
        });
    if (key == "equalize") {
        const auto hist = ops::histogram(src);
        std::array<double, 256> cdf{};
        double total = 0;
        for (int i = 0; i < 256; ++i)
            total += hist[i];
        double acc = 0;
        for (int i = 0; i < 256; ++i) {
            acc += hist[i];
            cdf[i] = total > 0 ? acc / total : i / 255.0;
        }
        return mapPixels(src, [&](QRgb px, int, int) {
            const int l = clamp255(0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px));
            const double k = l > 0 ? cdf[l] * 255.0 / l : 1.0;
            return qRgb(clamp255(qRed(px) * k), clamp255(qGreen(px) * k), clamp255(qBlue(px) * k));
        });
    }
    return src;
}

} // namespace mt::photo
