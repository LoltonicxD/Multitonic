#pragma once

#include <QImage>
#include <QJsonObject>
#include <QSize>
#include <QString>

// « Fill & Key » : les deux images qu'attendent les mélangeurs vidéo et serveurs de titrage
// (incrustation linéaire / « linear key ») :
//   - le FILL contient les couleurs, sans transparence ;
//   - le KEY contient la transparence en niveaux de gris (blanc = opaque, noir = transparent).
namespace mt::fillkey {

enum class FillMode {
    Premultiplied, // couleurs multipliées par l'alpha (fill « sur noir »), le plus courant en régie
    Straight,      // couleurs droites : les zones transparentes gardent leur couleur d'origine
};

// Cadre de sortie : la régie attend souvent une image plein format.
struct Raster
{
    QString id;
    QString label;
    QSize size; // invalide = taille d'origine
};
QList<Raster> rasters();

struct Settings
{
    FillMode fillMode = FillMode::Premultiplied;
    bool invertKey = false;
    int keyLow = 0;    // en dessous : noir (transparent)
    int keyHigh = 255; // au-dessus : blanc (opaque)
    QSize raster;      // invalide = taille d'origine
    bool sideBySide = false;
    QString format = QStringLiteral("png");
    // Sens inverse (Fill + Key → image transparente) : le fill fourni est-il prémultiplié ?
    bool fillIsPremultiplied = true;

    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject &o);
};

struct Pair
{
    QImage fill;
    QImage key;
};

// Applique les niveaux et l'inversion à une valeur de key (0-255).
int keyValue(int alpha, const Settings &s);
// Place l'image dans le cadre demandé (centrée, réduite si elle dépasse, jamais agrandie).
QImage placeInRaster(const QImage &image, const QSize &raster);
// Image transparente → Fill + Key.
Pair split(const QImage &source, const Settings &s);
// Fill + Key → image transparente (alpha = luminance du key).
QImage combine(const QImage &fill, const QImage &key, const Settings &s);
// Fill et key côte à côte dans une seule image (fill à gauche).
QImage sideBySide(const Pair &pair);
// L'image contient-elle de la transparence utile ?
bool hasTransparency(const QImage &image);

// Associe un fichier « fill » à son « key » par le nom : visuel_fill.png ↔ visuel_key.png,
// Titre-Fill.tga ↔ Titre-Key.tga, logo.png ↔ logo_key.png / logo_alpha.png / logo_mask.png…
QString findKeyFor(const QString &fillPath);
bool looksLikeKey(const QString &path);

} // namespace mt::fillkey
