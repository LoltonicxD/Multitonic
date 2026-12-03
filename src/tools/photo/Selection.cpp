#include "tools/photo/Selection.h"

#include "tools/photo/ImageOps.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <vector>

namespace mt::photo::sel {

QImage empty(const QSize &size)
{
    QImage m(size, QImage::Format_Grayscale8);
    m.fill(0);
    return m;
}

QImage full(const QSize &size)
{
    QImage m(size, QImage::Format_Grayscale8);
    m.fill(255);
    return m;
}

QImage fromPath(const QSize &size, const QPainterPath &path, bool antialias)
{
    // Rendu en ARGB puis conversion : l'antialiasing de QPainter sur Grayscale8 n'est pas garanti.
    QImage tmp(size, QImage::Format_ARGB32_Premultiplied);
    tmp.fill(0);
    QPainter p(&tmp);
    p.setRenderHint(QPainter::Antialiasing, antialias);
    p.fillPath(path, Qt::white);
    p.end();
    return ops::alphaChannel(tmp);
}

QImage combine(const QImage &current, const QImage &shape, Mode mode)
{
    if (mode == Mode::Replace || (current.isNull() && mode == Mode::Add))
        return shape;
    QImage base = current.isNull() ? (mode == Mode::Subtract || mode == Mode::Intersect ? full(shape.size()) : empty(shape.size()))
                                   : current.copy();
    for (int y = 0; y < base.height(); ++y) {
        uchar *b = base.scanLine(y);
        const uchar *s = shape.constScanLine(y);
        for (int x = 0; x < base.width(); ++x) {
            switch (mode) {
            case Mode::Add: b[x] = std::max(b[x], s[x]); break;
            case Mode::Subtract: b[x] = uchar(b[x] * (255 - s[x]) / 255); break;
            case Mode::Intersect: b[x] = std::min(b[x], s[x]); break;
            case Mode::Replace: break;
            }
        }
    }
    return base;
}

QImage colorRange(const QImage &src, const QPoint &seed, int tolerance, bool contiguous, bool antialias)
{
    const QImage img = src.format() == QImage::Format_ARGB32_Premultiplied ? src : src.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width(), h = img.height();
    QImage mask = empty(img.size());
    if (!QRect(0, 0, w, h).contains(seed))
        return mask;
    const QRgb ref = qUnpremultiply(reinterpret_cast<const QRgb *>(img.constScanLine(seed.y()))[seed.x()]);
    auto close = [&](QRgb p) {
        const QRgb u = qUnpremultiply(p);
        const int d = std::max({std::abs(qRed(u) - qRed(ref)), std::abs(qGreen(u) - qGreen(ref)), std::abs(qBlue(u) - qBlue(ref)),
                                std::abs(qAlpha(u) - qAlpha(ref))});
        return d <= tolerance;
    };
    if (!contiguous) {
        for (int y = 0; y < h; ++y) {
            const auto *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            uchar *m = mask.scanLine(y);
            for (int x = 0; x < w; ++x)
                m[x] = close(s[x]) ? 255 : 0;
        }
    } else {
        // Remplissage par segments (scanline flood fill).
        std::vector<QPoint> stack{seed};
        while (!stack.empty()) {
            QPoint p = stack.back();
            stack.pop_back();
            int x = p.x();
            const int y = p.y();
            uchar *m = mask.scanLine(y);
            const auto *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            if (m[x] || !close(s[x]))
                continue;
            while (x > 0 && !m[x - 1] && close(s[x - 1]))
                --x;
            bool up = false, down = false;
            for (; x < w && !m[x] && close(s[x]); ++x) {
                m[x] = 255;
                if (y > 0) {
                    const bool c = !mask.constScanLine(y - 1)[x] && close(reinterpret_cast<const QRgb *>(img.constScanLine(y - 1))[x]);
                    if (c && !up)
                        stack.emplace_back(x, y - 1);
                    up = c;
                }
                if (y < h - 1) {
                    const bool c = !mask.constScanLine(y + 1)[x] && close(reinterpret_cast<const QRgb *>(img.constScanLine(y + 1))[x]);
                    if (c && !down)
                        stack.emplace_back(x, y + 1);
                    down = c;
                }
            }
        }
    }
    if (antialias)
        mask = ops::gaussianBlur(mask, 1.0);
    return mask;
}

QImage feather(const QImage &mask, double radius)
{
    return radius > 0 ? ops::gaussianBlur(mask, radius) : mask;
}

QImage expand(const QImage &mask, double radius)
{
    return ops::dilate(mask, radius);
}

QImage contract(const QImage &mask, double radius)
{
    return ops::erode(mask, radius);
}

QImage border(const QImage &mask, double width)
{
    const QImage outer = ops::dilate(mask, width / 2), inner = ops::erode(mask, width / 2);
    QImage out(mask.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < mask.height(); ++y) {
        const uchar *o = outer.constScanLine(y), *i = inner.constScanLine(y);
        uchar *d = out.scanLine(y);
        for (int x = 0; x < mask.width(); ++x)
            d[x] = uchar(std::max(0, o[x] - i[x]));
    }
    return out;
}

QImage smooth(const QImage &mask, double radius)
{
    QImage b = ops::gaussianBlur(mask, radius);
    for (int y = 0; y < b.height(); ++y) {
        uchar *d = b.scanLine(y);
        for (int x = 0; x < b.width(); ++x)
            d[x] = uchar(std::clamp((d[x] - 128) * 4 + 128, 0, 255));
    }
    return b;
}

QImage invert(const QImage &mask)
{
    QImage m = mask.copy();
    m.invertPixels();
    return m;
}

QImage fromAlpha(const QImage &premul)
{
    return ops::alphaChannel(premul);
}

bool isEmpty(const QImage &mask)
{
    return mask.isNull() || ops::isEmpty(mask);
}

QRect bounds(const QImage &mask)
{
    return mask.isNull() ? QRect() : ops::opaqueBounds(mask);
}

QVector<QLineF> outline(const QImage &mask)
{
    QVector<QLineF> lines;
    if (mask.isNull())
        return lines;
    const int w = mask.width(), h = mask.height();
    auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask.constScanLine(y)[x] >= 128; };
    // Bords horizontaux : entre la ligne y-1 et y.
    for (int y = 0; y <= h; ++y) {
        int start = -1;
        for (int x = 0; x <= w; ++x) {
            const bool edge = x < w && on(x, y - 1) != on(x, y);
            if (edge && start < 0)
                start = x;
            else if (!edge && start >= 0) {
                lines << QLineF(start, y, x, y);
                start = -1;
            }
        }
    }
    // Bords verticaux : entre la colonne x-1 et x.
    for (int x = 0; x <= w; ++x) {
        int start = -1;
        for (int y = 0; y <= h; ++y) {
            const bool edge = y < h && on(x - 1, y) != on(x, y);
            if (edge && start < 0)
                start = y;
            else if (!edge && start >= 0) {
                lines << QLineF(x, start, x, y);
                start = -1;
            }
        }
    }
    return lines;
}

} // namespace mt::photo::sel
