#pragma once

#include "tools/photo/Document.h"

#include <QByteArray>
#include <QString>

// Fichiers de l'éditeur photo : projet .mtphoto (calques complets) et images
// (PNG, JPEG, WebP, BMP, TIFF, GIF… ; le WebP passe par FFmpeg si Qt ne sait pas le lire).
namespace mt::photo::io {

QString projectExtension(); // « mtphoto »

QByteArray serialize(const Document &doc);
bool deserialize(const QByteArray &data, Document &doc, QString *error = nullptr);
bool saveProject(const Document &doc, const QString &path, QString *error = nullptr);
bool loadProject(const QString &path, Document &doc, QString *error = nullptr);

// Lit une image (orientation EXIF appliquée), au format ARGB32 prémultiplié.
QImage readImage(const QString &path, QString *error = nullptr);

struct ExportOptions
{
    QString format = QStringLiteral("png"); // png, jpg, webp, bmp, tiff
    int quality = 92;                        // JPEG / WebP
    double scale = 1.0;
    QColor matte = Qt::white;                // fond des formats sans transparence
    bool lossless = false;                   // WebP sans perte
};
bool writeImage(const QImage &image, const QString &path, const ExportOptions &opt, QString *error = nullptr);

QStringList openFilters();   // filtres du dialogue d'ouverture
QStringList imageSuffixes(); // extensions reconnues comme images
bool isProjectFile(const QString &path);
bool isImageFile(const QString &path);

} // namespace mt::photo::io
