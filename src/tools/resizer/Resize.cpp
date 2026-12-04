#include "tools/resizer/Resize.h"

#include <QObject>
#include <QPainter>
#include <QtConcurrent/QtConcurrentMap>
#include <cmath>
#include <vector>

namespace mt::resize {

QList<Preset> presets()
{
    const QString video = QObject::tr("Vidéo");
    const QString social = QObject::tr("Réseaux sociaux");
    const QString web = QObject::tr("Web et e-mail");
    return {
        {"hd720", video, QObject::tr("HD 720p"), {1280, 720}},
        {"hd1080", video, QObject::tr("Full HD 1080p"), {1920, 1080}},
        {"qhd", video, QObject::tr("QHD 1440p"), {2560, 1440}},
        {"uhd", video, QObject::tr("4K UHD"), {3840, 2160}},
        {"ig-square", social, QObject::tr("Instagram carré"), {1080, 1080}},
        {"ig-portrait", social, QObject::tr("Instagram portrait 4:5"), {1080, 1350}},
        {"story", social, QObject::tr("Story / Reels / TikTok / Shorts"), {1080, 1920}},
        {"yt-thumb", social, QObject::tr("Miniature YouTube"), {1280, 720}},
        {"yt-banner", social, QObject::tr("Bannière YouTube"), {2560, 1440}},
        {"fb-post", social, QObject::tr("Facebook / LinkedIn (lien)"), {1200, 630}},
        {"fb-cover", social, QObject::tr("Couverture Facebook"), {1640, 624}},
        {"x-post", social, QObject::tr("X (Twitter)"), {1600, 900}},
        {"web-large", web, QObject::tr("Web grand (2000 px)"), {2000, 2000}},
        {"web", web, QObject::tr("Web moyen (1200 px)"), {1200, 1200}},
        {"mail", web, QObject::tr("E-mail (800 px)"), {800, 800}},
        {"thumb", web, QObject::tr("Vignette (300 px)"), {300, 300}},
    };
}

QJsonObject Spec::toJson() const
{
    return QJsonObject{
        {"mode", int(mode)},
        {"percent", percent},
        {"width", size.width()},
        {"height", size.height()},
        {"fit", int(fit)},
        {"pad", padColor.name(QColor::HexArgb)},
        {"noUpscale", noUpscale},
        {"quality", int(quality)},
    };
}

Spec Spec::fromJson(const QJsonObject &o)
{
    Spec s;
    s.mode = Mode(qBound(0, o.value("mode").toInt(0), 4));
    s.percent = qBound(1.0, o.value("percent").toDouble(50), 1000.0);
    s.size = QSize(qBound(1, o.value("width").toInt(1920), 30000), qBound(1, o.value("height").toInt(1080), 30000));
    s.fit = Fit(qBound(0, o.value("fit").toInt(0), 3));
    s.padColor = QColor(o.value("pad").toString(QStringLiteral("#ff000000")));
    s.noUpscale = o.value("noUpscale").toBool(true);
    s.quality = Quality(qBound(0, o.value("quality").toInt(2), 2));
    return s;
}

namespace {
int roundPos(double v)
{
    return qMax(1, int(std::lround(v)));
}
} // namespace

Geometry compute(const QSize &src, const Spec &spec)
{
    Geometry g;
    if (!src.isValid() || src.isEmpty())
        return g;
    const double sw = src.width(), sh = src.height();
    auto uniform = [&](double factor) {
        if (spec.noUpscale)
            factor = qMin(factor, 1.0);
        g.scaled = QSize(roundPos(sw * factor), roundPos(sh * factor));
        g.crop = QRect(QPoint(0, 0), g.scaled);
        g.canvas = g.scaled;
    };
    switch (spec.mode) {
    case Mode::Percent:
        uniform(spec.percent / 100.0);
        return g;
    case Mode::Width:
        uniform(spec.size.width() / sw);
        return g;
    case Mode::Height:
        uniform(spec.size.height() / sh);
        return g;
    case Mode::LongEdge:
        uniform(spec.size.width() / qMax(sw, sh));
        return g;
    case Mode::Exact:
        break;
    }

    const QSize box(qMax(1, spec.size.width()), qMax(1, spec.size.height()));
    switch (spec.fit) {
    case Fit::Stretch: {
        QSize s = box;
        if (spec.noUpscale)
            s = QSize(qMin(box.width(), src.width()), qMin(box.height(), src.height()));
        g.scaled = s;
        g.crop = QRect(QPoint(0, 0), s);
        g.canvas = s;
        return g;
    }
    case Fit::Contain:
        uniform(qMin(box.width() / sw, box.height() / sh));
        return g;
    case Fit::Pad: {
        double f = qMin(box.width() / sw, box.height() / sh);
        if (spec.noUpscale)
            f = qMin(f, 1.0);
        g.scaled = QSize(qMin(box.width(), roundPos(sw * f)), qMin(box.height(), roundPos(sh * f)));
        g.crop = QRect(QPoint(0, 0), g.scaled);
        g.canvas = box;
        g.offset = QPoint((box.width() - g.scaled.width()) / 2, (box.height() - g.scaled.height()) / 2);
        return g;
    }
    case Fit::Cover: {
        double f = qMax(box.width() / sw, box.height() / sh);
        QSize target = box;
        if (spec.noUpscale && f > 1.0) {
            // On ne grossit pas : on recadre la source au ratio demandé, à sa taille maximale.
            f = 1.0;
            const double ratio = double(box.width()) / box.height();
            target = sw / sh > ratio ? QSize(roundPos(sh * ratio), src.height())
                                     : QSize(src.width(), roundPos(sw / ratio));
            target = target.boundedTo(src);
        }
        g.scaled = QSize(qMax(target.width(), roundPos(sw * f)), qMax(target.height(), roundPos(sh * f)));
        g.crop = QRect((g.scaled.width() - target.width()) / 2, (g.scaled.height() - target.height()) / 2,
                       target.width(), target.height());
        g.canvas = target;
        return g;
    }
    }
    return g;
}

QImage lanczos(const QImage &source, const QSize &size)
{
    if (source.isNull() || size.isEmpty())
        return {};
    const QImage src = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (src.size() == size)
        return src;
    constexpr double kA = 3.0;
    auto kernel = [](double x) {
        x = std::fabs(x);
        if (x < 1e-8)
            return 1.0;
        if (x >= kA)
            return 0.0;
        const double px = 3.14159265358979323846 * x;
        return kA * std::sin(px) * std::sin(px / kA) / (px * px);
    };
    struct Taps
    {
        int start = 0;
        std::vector<float> w;
    };
    auto weights = [&](int inSize, int outSize) {
        std::vector<Taps> taps(outSize);
        const double scale = double(inSize) / outSize;
        const double support = scale > 1 ? kA * scale : kA;
        const double filterScale = scale > 1 ? 1.0 / scale : 1.0;
        for (int i = 0; i < outSize; ++i) {
            const double center = (i + 0.5) * scale;
            const int lo = qMax(0, int(std::floor(center - support)));
            const int hi = qMin(inSize - 1, int(std::ceil(center + support)));
            Taps &t = taps[i];
            t.start = lo;
            double sum = 0;
            for (int j = lo; j <= hi; ++j) {
                const double w = kernel((j + 0.5 - center) * filterScale);
                t.w.push_back(float(w));
                sum += w;
            }
            if (sum != 0)
                for (float &w : t.w)
                    w = float(w / sum);
        }
        return taps;
    };
    const int sw = src.width(), sh = src.height(), dw = size.width(), dh = size.height();
    const std::vector<Taps> hx = weights(sw, dw);
    const std::vector<Taps> vy = weights(sh, dh);

    // Passe horizontale : sh lignes × dw colonnes, en flottants (4 canaux).
    std::vector<float> mid(size_t(sh) * dw * 4);
    std::vector<int> rows(sh);
    for (int i = 0; i < sh; ++i)
        rows[i] = i;
    QtConcurrent::blockingMap(rows, [&](int y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        float *out = mid.data() + size_t(y) * dw * 4;
        for (int x = 0; x < dw; ++x) {
            const Taps &t = hx[x];
            float a = 0, r = 0, g = 0, b = 0;
            for (size_t k = 0; k < t.w.size(); ++k) {
                const QRgb p = in[t.start + int(k)];
                const float w = t.w[k];
                a += w * qAlpha(p);
                r += w * qRed(p);
                g += w * qGreen(p);
                b += w * qBlue(p);
            }
            out[x * 4] = a;
            out[x * 4 + 1] = r;
            out[x * 4 + 2] = g;
            out[x * 4 + 3] = b;
        }
    });

    QImage dst(size, QImage::Format_ARGB32_Premultiplied);
    std::vector<int> outRows(dh);
    for (int i = 0; i < dh; ++i)
        outRows[i] = i;
    QtConcurrent::blockingMap(outRows, [&](int y) {
        const Taps &t = vy[y];
        QRgb *line = reinterpret_cast<QRgb *>(dst.scanLine(y));
        for (int x = 0; x < dw; ++x) {
            float a = 0, r = 0, g = 0, b = 0;
            for (size_t k = 0; k < t.w.size(); ++k) {
                const float *p = mid.data() + (size_t(t.start + int(k)) * dw + x) * 4;
                const float w = t.w[k];
                a += w * p[0];
                r += w * p[1];
                g += w * p[2];
                b += w * p[3];
            }
            const int ia = qBound(0, int(std::lround(a)), 255);
            // En prémultiplié, aucune composante ne doit dépasser l'alpha.
            line[x] = qRgba(qBound(0, int(std::lround(r)), ia), qBound(0, int(std::lround(g)), ia),
                            qBound(0, int(std::lround(b)), ia), ia);
        }
    });
    return dst;
}

QImage resample(const QImage &source, const QSize &size, Quality quality)
{
    if (source.size() == size)
        return source;
    switch (quality) {
    case Quality::Fast:
        return source.scaled(size, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    case Quality::Smooth: {
        // Réduction par paliers de moitié : évite le crénelage du bilinéaire sur les fortes réductions.
        QImage img = source;
        while (img.width() / 2 >= size.width() && img.height() / 2 >= size.height())
            img = img.scaled(img.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return img.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    case Quality::Lanczos:
        return lanczos(source, size);
    }
    return source;
}

QImage apply(const QImage &source, const Spec &spec)
{
    const Geometry g = compute(source.size(), spec);
    if (!g.valid())
        return {};
    const bool alpha = source.hasAlphaChannel() || (g.canvas != g.crop.size() && spec.padColor.alpha() < 255);
    QImage scaled = resample(source, g.scaled, spec.quality);
    if (g.crop != QRect(QPoint(0, 0), g.scaled))
        scaled = scaled.copy(g.crop);
    QImage out;
    if (g.canvas == scaled.size()) {
        out = scaled;
    } else {
        out = QImage(g.canvas, QImage::Format_ARGB32_Premultiplied);
        out.fill(spec.padColor);
        QPainter p(&out);
        p.drawImage(g.offset, scaled);
        p.end();
    }
    out = out.convertToFormat(alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    out.setDotsPerMeterX(source.dotsPerMeterX());
    out.setDotsPerMeterY(source.dotsPerMeterY());
    return out;
}

QString outputName(const QString &pattern, const QString &baseName, const QSize &size, double percent)
{
    QString p = pattern.trimmed().isEmpty() ? QStringLiteral("{nom}") : pattern;
    p.replace(QLatin1String("{nom}"), baseName)
        .replace(QLatin1String("{l}"), QString::number(size.width()))
        .replace(QLatin1String("{h}"), QString::number(size.height()))
        .replace(QLatin1String("{pct}"), QString::number(qRound(percent)));
    // Caractères interdits dans un nom de fichier Windows.
    static const QString forbidden = QStringLiteral("\\/:*?\"<>|");
    for (QChar c : forbidden)
        p.replace(c, QLatin1Char('_'));
    return p;
}

} // namespace mt::resize
