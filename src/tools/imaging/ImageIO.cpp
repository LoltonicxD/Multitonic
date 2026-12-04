#include "tools/imaging/ImageIO.h"

#include <QColor>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QObject>
#include <QPainter>
#include <QSaveFile>

namespace mt::imageio {

QStringList readableExtensions()
{
    static const QStringList exts = [] {
        QStringList out = {"png", "jpg", "jpeg", "jfif", "bmp", "gif", "webp", "tif", "tiff", "tga",
                           "avif", "heic", "heif", "ico", "ppm", "pgm", "pbm", "xpm"};
        // On ne garde que ce que Qt sait réellement décoder sur cette machine.
        const QList<QByteArray> supported = QImageReader::supportedImageFormats();
        QStringList kept;
        for (const QString &e : out) {
            const QByteArray key = e == QLatin1String("jfif") ? QByteArray("jpeg")
                                 : e == QLatin1String("heif") ? QByteArray("heic")
                                                              : e.toLatin1();
            if (supported.contains(key) || supported.contains(e.toLatin1()))
                kept << e;
        }
        if (!kept.contains("jfif") && kept.contains("jpg"))
            kept << "jfif";
        return kept;
    }();
    return exts;
}

bool isImageFile(const QString &path)
{
    return readableExtensions().contains(QFileInfo(path).suffix().toLower());
}

QStringList collectImages(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                if (isImageFile(f))
                    out << QFileInfo(f).absoluteFilePath();
            }
        } else if (fi.isFile() && isImageFile(p)) {
            out << fi.absoluteFilePath();
        }
    }
    out.removeDuplicates();
    return out;
}

QString openFilter()
{
    return QObject::tr("Images (%1);;Tous les fichiers (*)")
        .arg(QStringLiteral("*.") + readableExtensions().join(QStringLiteral(" *.")));
}

QImage read(const QString &path, QString *error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    // Les très grandes images (scans, panoramas) dépassent la limite par défaut de 256 Mo.
    QImageReader::setAllocationLimit(2048);
    QImage img = reader.read();
    if (img.isNull() && error)
        *error = reader.errorString();
    return img;
}

QSize peekSize(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize s = reader.size();
    // L'orientation EXIF peut échanger largeur et hauteur.
    if (s.isValid() && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
        s.transpose();
    return s;
}

static QByteArray qtFormat(const QString &format)
{
    const QString f = format.toLower();
    if (f == QLatin1String("jpg") || f == QLatin1String("jpeg"))
        return "jpeg";
    if (f == QLatin1String("tif"))
        return "tiff";
    return f.toLatin1();
}

bool canWrite(const QString &format)
{
    const QString f = format.toLower();
    if (f == QLatin1String("tga"))
        return true;
    return QImageWriter::supportedImageFormats().contains(qtFormat(f));
}

QString extensionFor(const QString &format)
{
    const QString f = format.toLower();
    if (f == QLatin1String("jpeg"))
        return QStringLiteral("jpg");
    if (f == QLatin1String("tiff"))
        return QStringLiteral("tif");
    return f;
}

bool formatHasAlpha(const QString &format)
{
    const QString f = format.toLower();
    return f == QLatin1String("png") || f == QLatin1String("webp") || f == QLatin1String("tiff")
        || f == QLatin1String("tif") || f == QLatin1String("tga");
}

bool writeTga(const QImage &image, const QString &path, QString *error)
{
    if (image.isNull()) {
        if (error)
            *error = QObject::tr("Image vide");
        return false;
    }
    const bool alpha = image.hasAlphaChannel();
    const QImage img = image.convertToFormat(alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    const int w = img.width(), h = img.height();
    if (w > 0xFFFF || h > 0xFFFF) {
        if (error)
            *error = QObject::tr("Image trop grande pour le format TGA (65 535 pixels maximum)");
        return false;
    }
    QByteArray header(18, '\0');
    header[2] = 2; // couleurs vraies, non compressé
    header[12] = char(w & 0xFF);
    header[13] = char((w >> 8) & 0xFF);
    header[14] = char(h & 0xFF);
    header[15] = char((h >> 8) & 0xFF);
    header[16] = char(alpha ? 32 : 24);
    // Bit 5 : origine en haut à gauche ; bits 0-3 : nombre de bits alpha.
    header[17] = char(0x20 | (alpha ? 8 : 0));

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(header);
    const int bpp = alpha ? 4 : 3;
    QByteArray line(w * bpp, '\0');
    for (int y = 0; y < h; ++y) {
        const QRgb *src = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        char *d = line.data();
        for (int x = 0; x < w; ++x) {
            const QRgb p = src[x];
            *d++ = char(qBlue(p));
            *d++ = char(qGreen(p));
            *d++ = char(qRed(p));
            if (alpha)
                *d++ = char(qAlpha(p));
        }
        f.write(line);
    }
    // Pied TGA 2.0 : permet aux logiciels de reconnaître un alpha « droit » (non prémultiplié).
    QByteArray footer(8, '\0');
    footer.append("TRUEVISION-XFILE.");
    footer.append('\0');
    f.write(footer);
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool write(const QImage &image, const QString &path, const QString &format, int quality,
           const QColor &background, QString *error)
{
    const QString f = format.toLower();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QImage img = image;
    if (!formatHasAlpha(f) && img.hasAlphaChannel()) {
        QImage flat(img.size(), QImage::Format_RGB32);
        flat.setDotsPerMeterX(img.dotsPerMeterX());
        flat.setDotsPerMeterY(img.dotsPerMeterY());
        flat.fill(background);
        QPainter p(&flat);
        p.drawImage(0, 0, img);
        p.end();
        img = flat;
    }
    if (f == QLatin1String("tga"))
        return writeTga(img, path, error);
    QImageWriter writer(path, qtFormat(f));
    if (f == QLatin1String("jpg") || f == QLatin1String("jpeg") || f == QLatin1String("webp"))
        writer.setQuality(qBound(1, quality, 100));
    if (f == QLatin1String("png"))
        writer.setCompression(6);
    if (f == QLatin1String("tiff") || f == QLatin1String("tif"))
        writer.setCompression(1); // LZW, sans perte
    if (f == QLatin1String("jpg") || f == QLatin1String("jpeg"))
        writer.setOptimizedWrite(true);
    if (!writer.write(img)) {
        if (error)
            *error = writer.errorString();
        return false;
    }
    return true;
}

QString uniquePath(const QString &dir, const QString &baseName, const QString &extension)
{
    const QDir d(dir);
    QString candidate = d.filePath(baseName + '.' + extension);
    int n = 2;
    while (QFileInfo::exists(candidate))
        candidate = d.filePath(QStringLiteral("%1 (%2).%3").arg(baseName).arg(n++).arg(extension));
    return candidate;
}

} // namespace mt::imageio
