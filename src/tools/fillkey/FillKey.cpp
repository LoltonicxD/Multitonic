#include "tools/fillkey/FillKey.h"

#include "tools/imaging/ImageIO.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QPainter>
#include <QRegularExpression>

namespace mt::fillkey {

QList<Raster> rasters()
{
    return {
        {QStringLiteral("source"), QObject::tr("Taille d'origine"), QSize()},
        {QStringLiteral("hd1080"), QObject::tr("Full HD 1920 × 1080"), QSize(1920, 1080)},
        {QStringLiteral("hd720"), QObject::tr("HD 1280 × 720"), QSize(1280, 720)},
        {QStringLiteral("uhd"), QObject::tr("4K UHD 3840 × 2160"), QSize(3840, 2160)},
        {QStringLiteral("pal"), QObject::tr("SD 720 × 576 (PAL)"), QSize(720, 576)},
    };
}

QJsonObject Settings::toJson() const
{
    return QJsonObject{
        {"fillMode", fillMode == FillMode::Straight ? "straight" : "premultiplied"},
        {"invertKey", invertKey},
        {"keyLow", keyLow},
        {"keyHigh", keyHigh},
        {"rasterW", raster.width()},
        {"rasterH", raster.height()},
        {"sideBySide", sideBySide},
        {"format", format},
        {"fillIsPremultiplied", fillIsPremultiplied},
    };
}

Settings Settings::fromJson(const QJsonObject &o)
{
    Settings s;
    s.fillMode = o.value("fillMode").toString() == QLatin1String("straight") ? FillMode::Straight
                                                                              : FillMode::Premultiplied;
    s.invertKey = o.value("invertKey").toBool(false);
    s.keyLow = qBound(0, o.value("keyLow").toInt(0), 254);
    s.keyHigh = qBound(s.keyLow + 1, o.value("keyHigh").toInt(255), 255);
    s.raster = QSize(o.value("rasterW").toInt(-1), o.value("rasterH").toInt(-1));
    s.sideBySide = o.value("sideBySide").toBool(false);
    s.format = o.value("format").toString(QStringLiteral("png"));
    s.fillIsPremultiplied = o.value("fillIsPremultiplied").toBool(true);
    return s;
}

int keyValue(int alpha, const Settings &s)
{
    const int lo = qBound(0, s.keyLow, 254);
    const int hi = qBound(lo + 1, s.keyHigh, 255);
    int v;
    if (alpha <= lo)
        v = 0;
    else if (alpha >= hi)
        v = 255;
    else
        v = ((alpha - lo) * 255 + (hi - lo) / 2) / (hi - lo);
    return s.invertKey ? 255 - v : v;
}

QImage placeInRaster(const QImage &image, const QSize &raster)
{
    if (!raster.isValid() || raster == image.size())
        return image;
    QImage src = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (src.width() > raster.width() || src.height() > raster.height())
        src = src.scaled(raster, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QImage out(raster, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.drawImage((raster.width() - src.width()) / 2, (raster.height() - src.height()) / 2, src);
    p.end();
    return out.convertToFormat(QImage::Format_ARGB32);
}

Pair split(const QImage &source, const Settings &s)
{
    QImage src = placeInRaster(source, s.raster).convertToFormat(QImage::Format_ARGB32);
    const int w = src.width(), h = src.height();
    Pair out;
    out.fill = QImage(w, h, QImage::Format_RGB32);
    out.key = QImage(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        QRgb *f = reinterpret_cast<QRgb *>(out.fill.scanLine(y));
        QRgb *k = reinterpret_cast<QRgb *>(out.key.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb p = in[x];
            const int a = qAlpha(p);
            if (s.fillMode == FillMode::Premultiplied)
                f[x] = qRgb((qRed(p) * a + 127) / 255, (qGreen(p) * a + 127) / 255, (qBlue(p) * a + 127) / 255);
            else
                f[x] = qRgb(qRed(p), qGreen(p), qBlue(p));
            const int v = keyValue(a, s);
            k[x] = qRgb(v, v, v);
        }
    }
    out.fill.setDotsPerMeterX(source.dotsPerMeterX());
    out.fill.setDotsPerMeterY(source.dotsPerMeterY());
    out.key.setDotsPerMeterX(source.dotsPerMeterX());
    out.key.setDotsPerMeterY(source.dotsPerMeterY());
    return out;
}

QImage combine(const QImage &fillIn, const QImage &keyIn, const Settings &s)
{
    const QImage fill = fillIn.convertToFormat(QImage::Format_RGB32);
    QImage key = keyIn;
    if (key.size() != fill.size())
        key = key.scaled(fill.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    key = key.convertToFormat(QImage::Format_RGB32);
    const int w = fill.width(), h = fill.height();
    QImage out(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        const QRgb *f = reinterpret_cast<const QRgb *>(fill.constScanLine(y));
        const QRgb *k = reinterpret_cast<const QRgb *>(key.constScanLine(y));
        QRgb *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            // Luminance Rec. 709 du key (un key est normalement déjà gris).
            const QRgb kp = k[x];
            const int luma = (qRed(kp) * 2126 + qGreen(kp) * 7152 + qBlue(kp) * 722 + 5000) / 10000;
            const int a = keyValue(luma, s);
            int r = qRed(f[x]), g = qGreen(f[x]), b = qBlue(f[x]);
            if (s.fillIsPremultiplied) {
                if (a == 0) {
                    r = g = b = 0;
                } else {
                    r = qMin(255, (r * 255 + a / 2) / a);
                    g = qMin(255, (g * 255 + a / 2) / a);
                    b = qMin(255, (b * 255 + a / 2) / a);
                }
            }
            o[x] = qRgba(r, g, b, a);
        }
    }
    return out;
}

QImage sideBySide(const Pair &pair)
{
    const int w = pair.fill.width(), h = pair.fill.height();
    QImage out(w * 2, h, QImage::Format_RGB32);
    QPainter p(&out);
    p.drawImage(0, 0, pair.fill);
    p.drawImage(w, 0, pair.key);
    p.end();
    return out;
}

bool hasTransparency(const QImage &image)
{
    if (!image.hasAlphaChannel())
        return false;
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(line[x]) < 255)
                return true;
    }
    return false;
}

namespace {
const QRegularExpression kFillToken(QStringLiteral("(?<![a-z])(fill)(?![a-z])"),
                                    QRegularExpression::CaseInsensitiveOption);
const QRegularExpression kKeyToken(QStringLiteral("(?<![a-z])(key|alpha|mask|masque|matte)(?![a-z])"),
                                   QRegularExpression::CaseInsensitiveOption);

QString withCase(const QString &word, const QString &model)
{
    if (model == model.toUpper())
        return word.toUpper();
    if (model.at(0).isUpper())
        return word.at(0).toUpper() + word.mid(1);
    return word;
}
} // namespace

bool looksLikeKey(const QString &path)
{
    return kKeyToken.match(QFileInfo(path).completeBaseName()).hasMatch();
}

QString findKeyFor(const QString &fillPath)
{
    const QFileInfo fi(fillPath);
    const QDir dir = fi.absoluteDir();
    const QString base = fi.completeBaseName();
    QStringList candidates;
    const QRegularExpressionMatch m = kFillToken.match(base);
    if (m.hasMatch()) {
        const QString token = m.captured(1);
        for (const QString &word : {QStringLiteral("key"), QStringLiteral("alpha"), QStringLiteral("matte")})
            candidates << base.left(m.capturedStart(1)) + withCase(word, token) + base.mid(m.capturedEnd(1));
    }
    for (const QString &suffix : {QStringLiteral("_key"), QStringLiteral("-key"), QStringLiteral(" key"),
                                  QStringLiteral("_alpha"), QStringLiteral("_mask"), QStringLiteral("_masque"),
                                  QStringLiteral("_matte"), QStringLiteral("_Key"), QStringLiteral("_KEY")})
        candidates << base + suffix;

    // Extensions : même extension d'abord, puis n'importe quelle image.
    const QStringList files = dir.entryList(QDir::Files);
    for (const QString &c : candidates) {
        const QString same = c + '.' + fi.suffix();
        if (files.contains(same))
            return dir.filePath(same);
        for (const QString &f : files)
            if (QFileInfo(f).completeBaseName().compare(c, Qt::CaseInsensitive) == 0 && imageio::isImageFile(f))
                return dir.filePath(f);
    }
    return {};
}

} // namespace mt::fillkey
