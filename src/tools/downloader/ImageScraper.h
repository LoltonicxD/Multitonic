#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

// Repérage des images d'une page web (HTML), sans navigateur.
namespace mt::images {

struct Candidate
{
    QUrl url;
    QString origin;   // « img », « srcset », « og:image », « lien », « css »…
};

// Adresses des images d'une page, dans l'ordre d'apparition, sans doublons.
QVector<Candidate> extractImageUrls(const QString &html, const QUrl &pageUrl);
// Plus grande variante d'un attribut srcset (« a.jpg 480w, b.jpg 1080w » → b.jpg).
QString bestFromSrcset(const QString &srcset);
QString decodeEntities(const QString &s);
bool looksLikeImagePath(const QString &path);

// Nom de fichier sûr pour une image (extension déduite du type MIME si besoin).
QString fileNameFor(const QUrl &url, const QByteArray &mimeType, const QByteArray &data);
// Extension d'après le contenu (signature) ou le type MIME ; vide si inconnue.
QString detectExtension(const QByteArray &data, const QByteArray &mimeType);
// « photo.jpg » déjà pris → « photo (2).jpg ».
QString uniqueName(const QString &dir, const QString &name, const QStringList &reserved = {});

} // namespace mt::images
