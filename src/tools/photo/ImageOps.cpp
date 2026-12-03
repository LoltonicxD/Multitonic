#include "tools/photo/ImageOps.h"

#include "tools/photo/Parallel.h"

#include <QColor>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mt::photo::ops {

namespace {

// Flou boîte séparable, en place, sur « bpp » octets par pixel.
void boxPass(uchar *data, int w, int h, qsizetype stride, int bpp, int r, bool horizontal)
{
    if (r <= 0)
        return;
    const int lines = horizontal ? h : w;
    const int len = horizontal ? w : h;
    const qsizetype step = horizontal ? bpp : stride;
    parallelRows(lines, [&](int a, int b) {
        std::vector<int> buf(size_t(len) * bpp);
        const int win = 2 * r + 1;
        for (int line = a; line < b; ++line) {
            uchar *base = horizontal ? data + line * stride : data + line * bpp;
            for (int i = 0; i < len; ++i)
                for (int c = 0; c < bpp; ++c)
                    buf[size_t(i) * bpp + c] = base[i * step + c];
            for (int c = 0; c < bpp; ++c) {
                // Somme glissante, bords répétés.
                int sum = 0;
                for (int k = -r; k <= r; ++k)
                    sum += buf[size_t(std::clamp(k, 0, len - 1)) * bpp + c];
                for (int i = 0; i < len; ++i) {
                    base[i * step + c] = uchar((sum + win / 2) / win);
                    const int add = std::min(i + r + 1, len - 1);
                    const int sub = std::max(i - r, 0);
                    sum += buf[size_t(add) * bpp + c] - buf[size_t(sub) * bpp + c];
                }
            }
        }
    }, 8);
}

int bppOf(const QImage &img)
{
    return img.format() == QImage::Format_Grayscale8 || img.format() == QImage::Format_Alpha8 ? 1 : 4;
}

} // namespace

QImage boxBlur(const QImage &image, int radius)
{
    QImage out = image;
    if (out.format() != QImage::Format_Grayscale8 && out.format() != QImage::Format_ARGB32_Premultiplied)
        out = out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    out.detach();
    if (radius <= 0 || out.isNull())
        return out;
    const int bpp = bppOf(out);
    boxPass(out.bits(), out.width(), out.height(), out.bytesPerLine(), bpp, radius, true);
    boxPass(out.bits(), out.width(), out.height(), out.bytesPerLine(), bpp, radius, false);
    return out;
}

QImage gaussianBlur(const QImage &image, double radius)
{
    QImage out = image;
    if (out.format() != QImage::Format_Grayscale8 && out.format() != QImage::Format_ARGB32_Premultiplied)
        out = out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    out.detach();
    if (radius < 0.3 || out.isNull())
        return out;
    // Trois flous boîte successifs ≈ gaussienne de sigma = rayon / 2 (convention des éditeurs).
    const double sigma = std::max(0.3, radius / 2.0);
    const int n = 3;
    const double wIdeal = std::sqrt(12 * sigma * sigma / n + 1);
    int wl = int(std::floor(wIdeal));
    if (wl % 2 == 0)
        --wl;
    const int wu = wl + 2;
    const double mIdeal = (12 * sigma * sigma - n * wl * wl - 4 * n * wl - 3 * n) / (-4 * wl - 4);
    const int m = int(std::round(mIdeal));
    const int bpp = bppOf(out);
    for (int i = 0; i < n; ++i) {
        const int r = ((i < m ? wl : wu) - 1) / 2;
        boxPass(out.bits(), out.width(), out.height(), out.bytesPerLine(), bpp, r, true);
        boxPass(out.bits(), out.width(), out.height(), out.bytesPerLine(), bpp, r, false);
    }
    return out;
}

QImage alphaChannel(const QImage &image)
{
    QImage src = image.format() == QImage::Format_ARGB32_Premultiplied ? image
                                                                         : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage out(src.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < src.height(); ++y) {
        const auto *s = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        uchar *d = out.scanLine(y);
        for (int x = 0; x < src.width(); ++x)
            d[x] = uchar(qAlpha(s[x]));
    }
    return out;
}

namespace {

// Transformée de distance 1D (Felzenszwalb & Huttenlocher), distances au carré.
void edt1d(const float *f, float *d, int n, int *v, float *z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::infinity();
    z[1] = std::numeric_limits<float>::infinity();
    for (int q = 1; q < n; ++q) {
        auto inter = [&](int vk) { return ((f[q] + float(q) * q) - (f[vk] + float(vk) * vk)) / (2.f * q - 2.f * vk); };
        float s = inter(v[k]);
        while (s <= z[k]) {
            --k;
            s = inter(v[k]);
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = std::numeric_limits<float>::infinity();
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < q)
            ++k;
        const float dq = float(q - v[k]);
        d[q] = dq * dq + f[v[k]];
    }
}

} // namespace

std::vector<float> distanceToOn(const QImage &gray)
{
    const int w = gray.width(), h = gray.height();
    constexpr float inf = 1e20f;
    std::vector<float> grid(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const uchar *s = gray.constScanLine(y);
        for (int x = 0; x < w; ++x)
            grid[size_t(y) * w + x] = s[x] >= 128 ? 0.f : inf;
    }
    // Colonnes puis lignes.
    parallelRows(w, [&](int a, int b) {
        std::vector<float> f(h), d(h), z(h + 1);
        std::vector<int> v(h);
        for (int x = a; x < b; ++x) {
            for (int y = 0; y < h; ++y)
                f[y] = grid[size_t(y) * w + x];
            edt1d(f.data(), d.data(), h, v.data(), z.data());
            for (int y = 0; y < h; ++y)
                grid[size_t(y) * w + x] = d[y];
        }
    });
    parallelRows(h, [&](int a, int b) {
        std::vector<float> f(w), d(w), z(w + 1);
        std::vector<int> v(w);
        for (int y = a; y < b; ++y) {
            float *row = grid.data() + size_t(y) * w;
            std::copy(row, row + w, f.begin());
            edt1d(f.data(), d.data(), w, v.data(), z.data());
            for (int x = 0; x < w; ++x)
                row[x] = std::sqrt(d[x]);
        }
    });
    return grid;
}

QImage dilate(const QImage &gray, double radius)
{
    if (radius <= 0)
        return gray;
    const auto dist = distanceToOn(gray);
    QImage out(gray.size(), QImage::Format_Grayscale8);
    const int w = gray.width();
    for (int y = 0; y < gray.height(); ++y) {
        uchar *d = out.scanLine(y);
        const uchar *s = gray.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const float dd = dist[size_t(y) * w + x];
            const float v = std::clamp(float(radius) + 0.5f - dd, 0.f, 1.f);
            d[x] = std::max(s[x], uchar(v * 255.f + 0.5f));
        }
    }
    return out;
}

QImage erode(const QImage &gray, double radius)
{
    if (radius <= 0)
        return gray;
    QImage inv = gray;
    inv.invertPixels();
    QImage d = dilate(inv, radius);
    d.invertPixels();
    return d;
}

QRgb sampleBilinear(const QImage &img, double x, double y, bool clampEdges)
{
    const int w = img.width(), h = img.height();
    x -= 0.5;
    y -= 0.5;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const double fx = x - x0, fy = y - y0;
    auto px = [&](int xx, int yy) -> QRgb {
        if (clampEdges) {
            xx = std::clamp(xx, 0, w - 1);
            yy = std::clamp(yy, 0, h - 1);
        } else if (xx < 0 || yy < 0 || xx >= w || yy >= h) {
            return 0;
        }
        return reinterpret_cast<const QRgb *>(img.constScanLine(yy))[xx];
    };
    const QRgb a = px(x0, y0), b = px(x0 + 1, y0), c = px(x0, y0 + 1), d = px(x0 + 1, y0 + 1);
    auto mix = [&](int ca, int cb, int cc, int cd) {
        const double top = ca + (cb - ca) * fx, bot = cc + (cd - cc) * fx;
        return std::clamp(int(top + (bot - top) * fy + 0.5), 0, 255);
    };
    return qRgba(mix(qRed(a), qRed(b), qRed(c), qRed(d)), mix(qGreen(a), qGreen(b), qGreen(c), qGreen(d)),
                 mix(qBlue(a), qBlue(b), qBlue(c), qBlue(d)), mix(qAlpha(a), qAlpha(b), qAlpha(c), qAlpha(d)));
}

void blendByMask(QImage &target, const QImage &original, const QImage &filtered, const QImage &mask, const QPoint &offset)
{
    target = original.copy();
    const int w = target.width();
    parallelRows(target.height(), [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            auto *t = reinterpret_cast<QRgb *>(target.scanLine(y));
            const auto *f = reinterpret_cast<const QRgb *>(filtered.constScanLine(y));
            const int my = y + offset.y();
            const uchar *m = (my >= 0 && my < mask.height()) ? mask.constScanLine(my) : nullptr;
            for (int x = 0; x < w; ++x) {
                const int mx = x + offset.x();
                const int k = (m && mx >= 0 && mx < mask.width()) ? m[mx] : 0;
                if (k == 0)
                    continue;
                if (k == 255) {
                    t[x] = f[x];
                    continue;
                }
                const QRgb o = t[x], n = f[x];
                auto l = [k](int p, int q) { return p + ((q - p) * k + 127) / 255; };
                t[x] = qRgba(l(qRed(o), qRed(n)), l(qGreen(o), qGreen(n)), l(qBlue(o), qBlue(n)), l(qAlpha(o), qAlpha(n)));
            }
        }
    });
}

QImage tinted(const QImage &alpha, const QColor &color, double opacity)
{
    QImage out(alpha.size(), QImage::Format_ARGB32_Premultiplied);
    const int r = color.red(), g = color.green(), b = color.blue();
    const double k = std::clamp(opacity, 0.0, 1.0) * color.alphaF();
    for (int y = 0; y < alpha.height(); ++y) {
        const uchar *s = alpha.constScanLine(y);
        auto *d = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < alpha.width(); ++x) {
            const int a = int(s[x] * k + 0.5);
            d[x] = qPremultiply(qRgba(r, g, b, a));
        }
    }
    return out;
}

void multiplyAlpha(QImage &image, const QImage &mask, double opacity)
{
    if (image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int k = int(std::clamp(opacity, 0.0, 1.0) * 256);
    for (int y = 0; y < image.height(); ++y) {
        auto *d = reinterpret_cast<QRgb *>(image.scanLine(y));
        const uchar *m = mask.isNull() ? nullptr : mask.constScanLine(std::min(y, mask.height() - 1));
        for (int x = 0; x < image.width(); ++x) {
            const int mv = m ? (m[std::min(x, mask.width() - 1)] * k) >> 8 : k;
            if (mv >= 256)
                continue;
            const QRgb p = d[x];
            d[x] = qRgba((qRed(p) * mv) >> 8, (qGreen(p) * mv) >> 8, (qBlue(p) * mv) >> 8, (qAlpha(p) * mv) >> 8);
        }
    }
}

bool isEmpty(const QImage &image)
{
    return opaqueBounds(image).isEmpty();
}

QRect opaqueBounds(const QImage &image)
{
    int x0 = image.width(), y0 = image.height(), x1 = -1, y1 = -1;
    const bool gray = image.format() == QImage::Format_Grayscale8;
    for (int y = 0; y < image.height(); ++y) {
        if (gray) {
            const uchar *s = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x)
                if (s[x]) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        } else {
            const auto *s = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(s[x])) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        }
    }
    if (x1 < 0)
        return {};
    return QRect(QPoint(x0, y0), QPoint(x1, y1));
}

std::vector<int> histogram(const QImage &image)
{
    std::vector<int> h(4 * 256, 0);
    if (image.isNull())
        return h;
    const QImage src = image.format() == QImage::Format_ARGB32_Premultiplied
                           ? image
                           : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    // Échantillonnage d'un pixel sur « step » pour rester rapide sur les grandes images.
    const int step = std::max(1, int(std::sqrt(double(src.width()) * src.height() / 400000.0)));
    for (int y = 0; y < src.height(); y += step) {
        const auto *s = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < src.width(); x += step) {
            if (qAlpha(s[x]) == 0)
                continue;
            const QRgb u = qUnpremultiply(s[x]);
            const int r = qRed(u), g = qGreen(u), b = qBlue(u);
            h[std::clamp(int(0.299 * r + 0.587 * g + 0.114 * b + 0.5), 0, 255)]++;
            h[256 + r]++;
            h[512 + g]++;
            h[768 + b]++;
        }
    }
    return h;
}

} // namespace mt::photo::ops
