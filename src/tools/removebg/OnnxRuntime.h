#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <memory>
#include <vector>

// Accès à ONNX Runtime (Microsoft, licence MIT), chargé dynamiquement : Multitonic se lance
// même sans la bibliothèque, qui est livrée avec l'installeur Windows ou téléchargée au
// premier usage du détourage.
namespace mt::onnx {

// Nom de la bibliothèque sur ce système (onnxruntime.dll, libonnxruntime.so…).
QString libraryName();
// Dossier où Multitonic installe sa copie téléchargée.
QString installDirectory();
// Emplacements essayés, dans l'ordre.
QStringList candidatePaths();
// Paquet officiel (NuGet Microsoft.ML.OnnxRuntime) et chemin de la bibliothèque dedans.
QUrl packageUrl();
QString packageEntry();
// Extrait la bibliothèque du paquet téléchargé vers installDirectory().
bool installFromPackage(const QString &packagePath, QString *error);

bool isAvailable();                 // bibliothèque trouvée (sans la charger)
bool load(QString *error = nullptr); // charge une fois pour toutes
QString loadedPath();
QString version();

// Une session d'inférence sur un modèle .onnx (une entrée et une sortie en float).
class Session
{
public:
    Session();
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    bool open(const QString &modelPath, int threads, QString *error);
    bool isOpen() const;
    QString modelPath() const { return m_path; }
    // Dimensions de l'entrée (-1 pour une dimension libre).
    QVector<qint64> inputShape() const { return m_inputShape; }
    bool run(const std::vector<float> &input, const QVector<qint64> &shape, std::vector<float> *output,
             QVector<qint64> *outputShape, QString *error);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    QString m_path;
    QVector<qint64> m_inputShape;
};

} // namespace mt::onnx
