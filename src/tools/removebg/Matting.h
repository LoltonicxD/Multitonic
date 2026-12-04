#pragma once

#include <QColor>
#include <QImage>
#include <QRect>
#include <QString>
#include <QUrl>
#include <QVector>

#include <vector>

// Détourage : modèles, préparation des images, retouche du masque et composition finale.
namespace mt::matting {

struct Model
{
    QString id;
    QString label;
    QString description;
    QString file;          // nom du fichier .onnx
    QUrl url;
    qint64 bytes = 0;
    int size = 320;        // côté de l'image d'entrée du réseau
    float mean[3] = {0.485f, 0.456f, 0.406f};
    float std[3] = {0.229f, 0.224f, 0.225f};
    bool sigmoid = false;  // sortie à passer dans une sigmoïde
};
QVector<Model> models();
Model model(const QString &id);
QString modelsDirectory();
QString modelPath(const Model &m);
bool isInstalled(const Model &m);

// Image → tenseur NCHW (1×3×size×size), normalisé comme à l'entraînement du modèle.
std::vector<float> preprocess(const QImage &image, int width, int height, const float mean[3], const float std[3]);
// Sortie du réseau (h×w valeurs) → masque 8 bits à la taille voulue.
QImage maskFromOutput(const float *data, int width, int height, bool sigmoid, const QSize &target);

struct Refine
{
    int hardness = 30;      // 0 = bords doux tels que prédits, 100 = bords nets
    int shift = 0;          // px : < 0 rétrécit, > 0 élargit
    int feather = 0;        // px : adoucissement
    bool mainSubjectOnly = false; // supprime les petites taches isolées
};
// Applique les réglages ; « scale » adapte les rayons (aperçu réduit).
QImage refineMask(const QImage &mask, const Refine &r, double scale = 1.0);
// Retouches au pinceau : alpha = force de la retouche, rouge = valeur voulue (255 garder, 0 effacer).
QImage applyEdits(const QImage &mask, const QImage &edits);

// Filtres de base sur un masque 8 bits (exposés pour les tests).
QImage boxBlur(const QImage &gray, int radius);
QImage morphology(const QImage &gray, int radius, bool dilate);
QImage keepMainRegions(const QImage &gray, double minRatio = 0.05);

struct Background
{
    enum Kind { Transparent, Color, Picture, Blur };
    Kind kind = Transparent;
    QColor color = Qt::white;
    QImage picture;
    int blur = 24;
};
// Couleurs du premier plan débarrassées du reflet du fond, sur les bords semi-transparents.
QImage estimateForeground(const QImage &rgb, const QImage &mask, int radius = 8);
// Résultat final (ARGB32 non prémultiplié).
QImage composite(const QImage &source, const QImage &mask, const Background &bg, bool decontaminate);
// Rectangle englobant le sujet (pixels au-dessus du seuil), agrandi d'une marge.
QRect subjectBounds(const QImage &mask, int threshold = 16, int margin = 0);

} // namespace mt::matting
