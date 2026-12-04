#include "tools/editor/ImageFx.h"

#include <QVector>
#include <QtConcurrent/QtConcurrentMap>

#include <numeric>

namespace mt::editor::fx {

namespace {

// Flou en boîte d'une ligne de pixels (4 canaux), avec répétition des bords.
void boxLine(const uchar *src, uchar *dst, int count, int stride, int radius)
{
    if (radius <= 0 || count <= 1) {
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 4; ++c)
                dst[i * stride + c] = src[i * stride + c];
        return;
    }
    const int window = 2 * radius + 1;
    int sum[4] = {0, 0, 0, 0};
    auto at = [&](int i, int c) { return int(src[std::clamp(i, 0, count - 1) * stride + c]); };
    for (int c = 0; c < 4; ++c)
        for (int k = -radius; k <= radius; ++k)
            sum[c] += at(k, c);
    for (int i = 0; i < count; ++i) {
        for (int c = 0; c < 4; ++c) {
            dst[i * stride + c] = uchar((sum[c] + window / 2) / window);
            sum[c] += at(i + radius + 1, c) - at(i - radius, c);
        }
    }
}

void boxPassHorizontal(QImage &image, int radius)
{
    const int w = image.width(), h = image.height();
    const qsizetype bpl = image.bytesPerLine();
    uchar *bits = image.bits();
    QVector<int> idx(h);
    std::iota(idx.begin(), idx.end(), 0);
    QtConcurrent::blockingMap(idx, [&](int y) {
        QVector<uchar> out(w * 4);
        uchar *row = bits + y * bpl;
        boxLine(row, out.data(), w, 4, radius);
        std::copy(out.cbegin(), out.cend(), row);
    });
}

void boxPassVertical(QImage &image, int radius)
{
    const int w = image.width(), h = image.height();
    const qsizetype bpl = image.bytesPerLine();
    uchar *bits = image.bits();
    QVector<int> idx(w);
    std::iota(idx.begin(), idx.end(), 0);
    QtConcurrent::blockingMap(idx, [&](int x) {
        QVector<uchar> col(h * 4), out(h * 4);
        for (int y = 0; y < h; ++y)
            for (int c = 0; c < 4; ++c)
                col[y * 4 + c] = bits[y * bpl + x * 4 + c];
        boxLine(col.data(), out.data(), h, 4, radius);
        for (int y = 0; y < h; ++y)
            for (int c = 0; c < 4; ++c)
                bits[y * bpl + x * 4 + c] = out[y * 4 + c];
    });
}

} // namespace

int boxRadiusForSigma(double sigma)
{
    // Trois flous en boîte de largeur w : variance = 3 (w² − 1) / 12.
    return std::max(0, int(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
}

void blur(QImage &image, double sigma)
{
    if (image.isNull() || image.depth() != 32 || sigma < 0.3)
        return;
    const int r = boxRadiusForSigma(sigma);
    if (r <= 0)
        return;
    for (int pass = 0; pass < 3; ++pass) {
        boxPassHorizontal(image, r);
        boxPassVertical(image, r);
    }
}

void boxBlurHorizontal(QImage &image, int size)
{
    if (image.isNull() || image.depth() != 32 || size <= 1)
        return;
    boxPassHorizontal(image, size / 2);
}

} // namespace mt::editor::fx
