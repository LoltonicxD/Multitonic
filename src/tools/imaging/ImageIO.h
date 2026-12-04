#pragma once

#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

// Lecture / écriture d'images partagées par les outils « Fill & Key » et « Redimensionneur ».
namespace mt::imageio {

// Extensions lisibles (selon les modules d'images de Qt présents).
QStringList readableExtensions();
bool isImageFile(const QString &path);
// Fichiers images d'une liste de chemins (dossiers parcourus récursivement).
QStringList collectImages(const QStringList &paths);
QString openFilter();

// Lit une image en appliquant l'orientation EXIF.
QImage read(const QString &path, QString *error = nullptr);
// Taille sans décoder l'image (invalide si illisible).
QSize peekSize(const QString &path);

// Formats d'écriture : "png", "jpg", "webp", "tiff", "bmp", "tga".
bool canWrite(const QString &format);
QString extensionFor(const QString &format);
bool formatHasAlpha(const QString &format);
// Écrit l'image. Pour un format sans transparence, l'image est aplatie sur `background`.
bool write(const QImage &image, const QString &path, const QString &format, int quality = 92,
           const QColor &background = Qt::white, QString *error = nullptr);
// TGA non compressé 24 ou 32 bits (Qt ne sait que le lire).
bool writeTga(const QImage &image, const QString &path, QString *error = nullptr);

// Chemin libre dans `dir` : « nom.ext », sinon « nom (2).ext », « nom (3).ext »…
QString uniquePath(const QString &dir, const QString &baseName, const QString &extension);

} // namespace mt::imageio
