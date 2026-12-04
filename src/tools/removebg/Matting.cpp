#include "tools/removebg/Matting.h"

#include "core/Download.h"

#include <QDir>
#include <QFileInfo>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <queue>

namespace mt::matting {

QVector<Model> models()
{
    const QString base = QStringLiteral("https://github.com/danielgatis/rembg/releases/download/v0.0.0/");
    QVector<Model> list;
    auto add = [&](const char *id, const QString &label, const QString &desc, const char *file, qint64 bytes, int size,
                   std::initializer_list<float> mean, std::initializer_list<float> std, bool sigmoid) {
        Model m;
        m.id = QString::fromLatin1(id);
        m.label = label;
        m.description = desc;
        m.file = QString::fromLatin1(file);
        m.url = QUrl(base + m.file);
        m.bytes = bytes;
        m.size = size;
        std::copy(mean.begin(), mean.end(), m.mean);
        std::copy(std.begin(), std.end(), m.std);
        m.sigmoid = sigmoid;
        list << m;
    };
    add("isnet", QObject::tr("Polyvalent — IS-Net (recommandé)"),
        QObject::tr("Objets, produits, animaux et personnes. Bords précis. 170 Mo."), "isnet-general-use.onnx",
        178648008, 1024, {0.485f, 0.456f, 0.406f}, {1.0f, 1.0f, 1.0f}, false);
    add("birefnet", QObject::tr("Haute précision — BiRefNet léger"),
        QObject::tr("Cheveux et détails fins mieux conservés, plus lent. 214 Mo."),
        "BiRefNet-general-bb_swin_v1_tiny-epoch_232.onnx", 224005088, 1024, {0.485f, 0.456f, 0.406f},
        {0.229f, 0.224f, 0.225f}, true);
    add("u2net_human_seg", QObject::tr("Portraits — U²-Net personnes"),
        QObject::tr("Spécialisé dans les silhouettes humaines. 168 Mo."), "u2net_human_seg.onnx", 175997641, 320,
        {0.485f, 0.456f, 0.406f}, {0.229f, 0.224f, 0.225f}, false);
    add("silueta", QObject::tr("Équilibré — Silueta"),
        QObject::tr("Bon compromis taille / qualité. 42 Mo."), "silueta.onnx", 44173029, 320,
        {0.485f, 0.456f, 0.406f}, {0.229f, 0.224f, 0.225f}, false);
    add("u2netp", QObject::tr("Express — U²-Net léger"),
        QObject::tr("Très rapide et minuscule (4 Mo), bords moins fins."), "u2netp.onnx", 4574861, 320,
        {0.485f, 0.456f, 0.406f}, {0.229f, 0.224f, 0.225f}, false);
    return list;
}

Model model(const QString &id)
{
    for (const Model &m : models())
        if (m.id == id)
            return m;
    return models().first();
}

QString modelsDirectory()
{
    return QDir(toolsDirectory()).filePath(QStringLiteral("removebg-models"));
}

QString modelPath(const Model &m)
{
    return QDir(modelsDirectory()).filePath(m.file);
}

bool isInstalled(const Model &m)
{
    const QFileInfo fi(modelPath(m));
    return fi.isFile() && (m.bytes <= 0 || fi.size() == m.bytes);
}

// ---------------------------------------------------------------------------
// Entrée / sortie du réseau
// ---------------------------------------------------------------------------

std::vector<float> preprocess(const QImage &image, int width, int height, const float mean[3], const float std[3])
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888)
                           .scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    int maxValue = 1;
    for (int y = 0; y < height; ++y) {
        const uchar *line = rgb.constScanLine(y);
        for (int x = 0; x < width * 3; ++x)
            maxValue = std::max(maxValue, int(line[x]));
    }
    const size_t plane = size_t(width) * height;
    std::vector<float> out(plane * 3);
    for (int y = 0; y < height; ++y) {
        const uchar *line = rgb.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            const size_t i = size_t(y) * width + x;
            for (int c = 0; c < 3; ++c)
                out[plane * c + i] = (float(line[x * 3 + c]) / float(maxValue) - mean[c]) / std[c];
        }
    }
    return out;
}

QImage maskFromOutput(const float *data, int width, int height, bool sigmoid, const QSize &target)
{
    const size_t n = size_t(width) * height;
    std::vector<float> v(data, data + n);
    if (sigmoid)
        for (float &f : v)
            f = 1.0f / (1.0f + std::exp(-f));
    const auto [mn, mx] = std::minmax_element(v.begin(), v.end());
    const float lo = *mn, range = std::max(1e-6f, *mx - *mn);
    QImage mask(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        uchar *line = mask.scanLine(y);
        for (int x = 0; x < width; ++x)
            line[x] = uchar(std::clamp(std::lround((v[size_t(y) * width + x] - lo) / range * 255.0f), 0L, 255L));
    }
    if (target.isValid() && target != mask.size())
        return mask.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return mask;
}

// ---------------------------------------------------------------------------
// Filtres
// ---------------------------------------------------------------------------

namespace {

// Moyenne glissante 1D (bords prolongés), en O(n).
template<typename T, typename Acc>
void boxLine(const T *in, T *out, int n, int stride, int r, std::vector<Acc> &tmp)
{
    tmp.resize(size_t(n));
    for (int i = 0; i < n; ++i)
        tmp[size_t(i)] = Acc(in[size_t(i) * stride]);
    const Acc norm = Acc(2 * r + 1);
    Acc sum = tmp[0] * Acc(r + 1);
    for (int i = 1; i <= r; ++i)
        sum += tmp[size_t(std::min(i, n - 1))];
    for (int i = 0; i < n; ++i) {
        if constexpr (std::is_integral_v<T>)
            out[size_t(i) * stride] = T((sum + norm / 2) / norm);
        else
            out[size_t(i) * stride] = T(sum / norm);
        const int add = std::min(i + r + 1, n - 1);
        const int sub = std::max(i - r, 0);
        sum += tmp[size_t(add)] - tmp[size_t(sub)];
    }
}

void blurPlane(std::vector<float> &p, int w, int h, int r)
{
    if (r <= 0)
        return;
    std::vector<double> tmp;
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y)
            boxLine<float, double>(p.data() + size_t(y) * w, p.data() + size_t(y) * w, w, 1, r, tmp);
        for (int x = 0; x < w; ++x)
            boxLine<float, double>(p.data() + x, p.data() + x, h, w, r, tmp);
    }
}

// Maximum (ou minimum) glissant en O(n) : algorithme de van Herk / Gil-Werman.
void extremumLine(const uchar *in, uchar *out, int n, int stride, int r, bool takeMax, std::vector<uchar> &pad,
                  std::vector<uchar> &left, std::vector<uchar> &right)
{
    const int k = 2 * r + 1;
    const int m = n + 2 * r;
    pad.resize(size_t(m));
    left.resize(size_t(m));
    right.resize(size_t(m));
    for (int i = 0; i < m; ++i)
        pad[size_t(i)] = in[size_t(std::clamp(i - r, 0, n - 1)) * stride];
    auto pick = [takeMax](uchar a, uchar b) { return takeMax ? std::max(a, b) : std::min(a, b); };
    for (int i = 0; i < m; ++i)
        left[size_t(i)] = (i % k == 0) ? pad[size_t(i)] : pick(left[size_t(i - 1)], pad[size_t(i)]);
    for (int i = m - 1; i >= 0; --i)
        right[size_t(i)] = (i == m - 1 || (i + 1) % k == 0) ? pad[size_t(i)] : pick(right[size_t(i + 1)], pad[size_t(i)]);
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = pick(right[size_t(i)], left[size_t(i + k - 1)]); // sortie contiguë
}

QImage toGray(const QImage &img)
{
    return img.format() == QImage::Format_Grayscale8 ? img : img.convertToFormat(QImage::Format_Grayscale8);
}

} // namespace

QImage boxBlur(const QImage &gray, int radius)
{
    QImage out = toGray(gray).copy();
    if (radius <= 0 || out.isNull())
        return out;
    const int w = out.width(), h = out.height();
    std::vector<int> tmp;
    std::vector<uchar> buf(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        std::copy_n(out.constScanLine(y), w, buf.data() + size_t(y) * w);
    // Trois passes de rayon r/√3 ≈ un flou gaussien de rayon r.
    const int r = std::max(1, int(std::lround(radius / 1.7)));
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y)
            boxLine<uchar, int>(buf.data() + size_t(y) * w, buf.data() + size_t(y) * w, w, 1, r, tmp);
        for (int x = 0; x < w; ++x)
            boxLine<uchar, int>(buf.data() + x, buf.data() + x, h, w, r, tmp);
    }
    for (int y = 0; y < h; ++y)
        std::copy_n(buf.data() + size_t(y) * w, w, out.scanLine(y));
    return out;
}

QImage morphology(const QImage &gray, int radius, bool dilate)
{
    QImage out = toGray(gray).copy();
    if (radius <= 0 || out.isNull())
        return out;
    const int w = out.width(), h = out.height();
    std::vector<uchar> buf(size_t(w) * h), line(size_t(std::max(w, h))), pad, left, right;
    for (int y = 0; y < h; ++y)
        std::copy_n(out.constScanLine(y), w, buf.data() + size_t(y) * w);
    for (int y = 0; y < h; ++y) {
        extremumLine(buf.data() + size_t(y) * w, line.data(), w, 1, radius, dilate, pad, left, right);
        std::copy_n(line.data(), w, buf.data() + size_t(y) * w);
    }
    for (int x = 0; x < w; ++x) {
        extremumLine(buf.data() + x, line.data(), h, w, radius, dilate, pad, left, right);
        for (int y = 0; y < h; ++y)
            buf[size_t(y) * w + x] = line[size_t(y)];
    }
    for (int y = 0; y < h; ++y)
        std::copy_n(buf.data() + size_t(y) * w, w, out.scanLine(y));
    return out;
}

QImage keepMainRegions(const QImage &gray, double minRatio)
{
    const QImage src = toGray(gray);
    if (src.isNull())
        return src;
    // Travail sur une version réduite : les taches à supprimer sont grossières.
    const double scale = std::min(1.0, 1024.0 / std::max(src.width(), src.height()));
    const QImage small = scale < 1.0 ? src.scaled(src.size() * scale, Qt::KeepAspectRatio, Qt::SmoothTransformation) : src;
    const int w = small.width(), h = small.height();
    std::vector<int> label(size_t(w) * h, 0);
    std::vector<int> areas{0};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (label[i] || small.constScanLine(y)[x] < 128)
                continue;
            const int id = int(areas.size());
            int area = 0;
            std::queue<std::pair<int, int>> q;
            q.push({x, y});
            label[i] = id;
            while (!q.empty()) {
                const auto [cx, cy] = q.front();
                q.pop();
                ++area;
                const int nx[4] = {cx - 1, cx + 1, cx, cx};
                const int ny[4] = {cy, cy, cy - 1, cy + 1};
                for (int k = 0; k < 4; ++k) {
                    if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h)
                        continue;
                    const size_t j = size_t(ny[k]) * w + nx[k];
                    if (!label[j] && small.constScanLine(ny[k])[nx[k]] >= 128) {
                        label[j] = id;
                        q.push({nx[k], ny[k]});
                    }
                }
            }
            areas.push_back(area);
        }
    }
    if (areas.size() <= 2)
        return src; // une seule région (ou aucune) : rien à nettoyer
    const int largest = *std::max_element(areas.begin() + 1, areas.end());
    QImage keep(w, h, QImage::Format_Grayscale8);
    for (int y = 0; y < h; ++y) {
        uchar *line = keep.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const int id = label[size_t(y) * w + x];
            line[x] = id && areas[size_t(id)] >= largest * minRatio ? 255 : 0;
        }
    }
    // Un peu de marge autour des régions gardées pour conserver leurs bords doux.
    keep = boxBlur(morphology(keep, 3, true), 2).scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage out = src.copy();
    for (int y = 0; y < out.height(); ++y) {
        uchar *o = out.scanLine(y);
        const uchar *k = keep.constScanLine(y);
        for (int x = 0; x < out.width(); ++x)
            o[x] = uchar((int(o[x]) * k[x] + 127) / 255);
    }
    return out;
}

QImage refineMask(const QImage &mask, const Refine &r, double scale)
{
    QImage out = toGray(mask).copy();
    if (out.isNull())
        return out;
    if (r.hardness > 0) {
        const double lo = std::clamp(r.hardness, 0, 100) / 100.0 * 0.47;
        const double hi = 1.0 - lo;
        uchar lut[256];
        for (int i = 0; i < 256; ++i)
            lut[i] = uchar(std::clamp(std::lround((i / 255.0 - lo) / (hi - lo) * 255.0), 0L, 255L));
        for (int y = 0; y < out.height(); ++y) {
            uchar *line = out.scanLine(y);
            for (int x = 0; x < out.width(); ++x)
                line[x] = lut[line[x]];
        }
    }
    if (r.mainSubjectOnly)
        out = keepMainRegions(out);
    const int shift = int(std::lround(r.shift * scale));
    if (shift != 0)
        out = morphology(out, std::abs(shift), shift > 0);
    const int feather = int(std::lround(r.feather * scale));
    if (feather > 0)
        out = boxBlur(out, feather);
    return out;
}

QImage applyEdits(const QImage &mask, const QImage &edits)
{
    QImage out = toGray(mask).copy();
    if (edits.isNull())
        return out;
    const QImage e = (edits.size() == out.size() ? edits : edits.scaled(out.size(), Qt::IgnoreAspectRatio,
                                                                         Qt::SmoothTransformation))
                         .convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); ++y) {
        uchar *o = out.scanLine(y);
        const QRgb *ed = reinterpret_cast<const QRgb *>(e.constScanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const int a = qAlpha(ed[x]);
            if (a == 0)
                continue;
            o[x] = uchar((int(o[x]) * (255 - a) + qRed(ed[x]) * a + 127) / 255);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Couleurs et composition
// ---------------------------------------------------------------------------

QImage estimateForeground(const QImage &rgb, const QImage &mask, int radius)
{
    // Estimation rapide du premier plan par « fusion de flous » (Germer et al., 2020) :
    //   F = F̂ + α (I − α F̂ − (1 − α) B̂), où F̂ et B̂ sont des moyennes floues pondérées.
    // F̂ et B̂ étant très lisses, on les calcule sur une image réduite.
    const QImage src = rgb.convertToFormat(QImage::Format_RGB32);
    const QImage alpha = toGray(mask).scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const double scale = std::min(1.0, 1024.0 / std::max(src.width(), src.height()));
    const QSize smallSize = (QSizeF(src.size()) * scale).toSize().expandedTo(QSize(1, 1));
    const QImage s = src.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage sa = alpha.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int w = smallSize.width(), h = smallSize.height();
    const size_t n = size_t(w) * h;
    std::vector<float> wf(n), wb(n), fc[3], bc[3];
    for (int c = 0; c < 3; ++c) {
        fc[c].resize(n);
        bc[c].resize(n);
    }
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(s.constScanLine(y));
        const uchar *al = sa.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            const float a = al[x] / 255.0f;
            const float col[3] = {float(qRed(line[x])), float(qGreen(line[x])), float(qBlue(line[x]))};
            wf[i] = a;
            wb[i] = 1.0f - a;
            for (int c = 0; c < 3; ++c) {
                fc[c][i] = col[c] * a;
                bc[c][i] = col[c] * (1.0f - a);
            }
        }
    }
    const int r = std::max(2, int(std::lround(radius * scale * 2)));
    blurPlane(wf, w, h, r);
    blurPlane(wb, w, h, r);
    QImage fhat(w, h, QImage::Format_RGB32), bhat(w, h, QImage::Format_RGB32);
    for (int c = 0; c < 3; ++c) {
        blurPlane(fc[c], w, h, r);
        blurPlane(bc[c], w, h, r);
    }
    for (int y = 0; y < h; ++y) {
        QRgb *fl = reinterpret_cast<QRgb *>(fhat.scanLine(y));
        QRgb *bl = reinterpret_cast<QRgb *>(bhat.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            int f[3], b[3];
            for (int c = 0; c < 3; ++c) {
                f[c] = std::clamp(int(fc[c][i] / std::max(wf[i], 1e-4f)), 0, 255);
                b[c] = std::clamp(int(bc[c][i] / std::max(wb[i], 1e-4f)), 0, 255);
            }
            fl[x] = qRgb(f[0], f[1], f[2]);
            bl[x] = qRgb(b[0], b[1], b[2]);
        }
    }
    const QImage F = fhat.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage B = bhat.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage out(src.size(), QImage::Format_RGB32);
    for (int y = 0; y < src.height(); ++y) {
        const QRgb *I = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        const QRgb *fl = reinterpret_cast<const QRgb *>(F.constScanLine(y));
        const QRgb *bl = reinterpret_cast<const QRgb *>(B.constScanLine(y));
        const uchar *al = alpha.constScanLine(y);
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < src.width(); ++x) {
            const float a = al[x] / 255.0f;
            if (a >= 0.995f) {
                o[x] = I[x];
                continue;
            }
            auto ch = [&](int iv, int fv, int bv) {
                return std::clamp(int(std::lround(fv + a * (iv - a * fv - (1 - a) * bv))), 0, 255);
            };
            o[x] = qRgb(ch(qRed(I[x]), qRed(fl[x]), qRed(bl[x])), ch(qGreen(I[x]), qGreen(fl[x]), qGreen(bl[x])),
                        ch(qBlue(I[x]), qBlue(fl[x]), qBlue(bl[x])));
        }
    }
    return out;
}

QImage composite(const QImage &source, const QImage &mask, const Background &bg, bool decontaminate)
{
    const QImage src = source.convertToFormat(QImage::Format_RGB32);
    const QImage alpha = toGray(mask).scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage fg = decontaminate ? estimateForeground(src, alpha) : src;

    QImage back;
    if (bg.kind == Background::Picture && !bg.picture.isNull()) {
        const QImage scaled = bg.picture.convertToFormat(QImage::Format_RGB32)
                                  .scaled(src.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        back = scaled.copy((scaled.width() - src.width()) / 2, (scaled.height() - src.height()) / 2, src.width(),
                           src.height());
    } else if (bg.kind == Background::Blur) {
        // Flou fort et rapide : réduction, flou, agrandissement.
        const int factor = std::max(2, bg.blur / 3);
        QImage small = src.scaled(std::max(1, src.width() / factor), std::max(1, src.height() / factor),
                                  Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        for (int i = 0; i < 2; ++i)
            small = small.scaled(small.size() / 2 + QSize(1, 1), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .scaled(small.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        back = small.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    QImage out(src.size(), QImage::Format_ARGB32);
    const QRgb solid = bg.color.rgb();
    for (int y = 0; y < src.height(); ++y) {
        const QRgb *f = reinterpret_cast<const QRgb *>(fg.constScanLine(y));
        const uchar *a = alpha.constScanLine(y);
        const QRgb *b = back.isNull() ? nullptr : reinterpret_cast<const QRgb *>(back.constScanLine(y));
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < src.width(); ++x) {
            if (bg.kind == Background::Transparent || (bg.kind == Background::Picture && !b)) {
                o[x] = qRgba(qRed(f[x]), qGreen(f[x]), qBlue(f[x]), a[x]);
                continue;
            }
            const QRgb under = b ? b[x] : solid;
            const int al = a[x];
            auto mix = [al](int fv, int bv) { return (fv * al + bv * (255 - al) + 127) / 255; };
            o[x] = qRgb(mix(qRed(f[x]), qRed(under)), mix(qGreen(f[x]), qGreen(under)), mix(qBlue(f[x]), qBlue(under)));
        }
    }
    return out;
}

QRect subjectBounds(const QImage &mask, int threshold, int margin)
{
    const QImage m = toGray(mask);
    int x0 = m.width(), y0 = m.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < m.height(); ++y) {
        const uchar *line = m.constScanLine(y);
        for (int x = 0; x < m.width(); ++x) {
            if (line[x] < threshold)
                continue;
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
        }
    }
    if (x1 < 0)
        return {};
    return QRect(QPoint(x0, y0), QPoint(x1, y1)).adjusted(-margin, -margin, margin, margin) & m.rect();
}

} // namespace mt::matting
