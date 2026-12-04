#pragma once

#include "tools/removebg/Matting.h"

#include <QImage>
#include <QString>

namespace mt::removebg {

struct Prediction
{
    QImage mask;      // masque brut à la taille de l'image (Grayscale8)
    QString error;
    qint64 milliseconds = 0;
};

// Détoure une image avec un modèle (appel bloquant : à lancer hors du fil de l'interface).
// modelFile : chemin du .onnx ; la session est gardée en cache entre deux appels.
Prediction predict(const QImage &image, const matting::Model &model, const QString &modelFile);

// Libère le modèle gardé en mémoire.
void releaseModel();

} // namespace mt::removebg
