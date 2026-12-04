#pragma once

#include "tools/editor/EditProject.h"

#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

namespace mt::editor {

// Réglages d'export d'un projet.
struct ExportSettings
{
    enum class Quality { Maximum, High, Balanced, Compact };

    int shortSide = 1080;                           // 720, 1080, 1440, 2160…
    double fps = 0;                                 // 0 = cadence du projet
    QString videoCodec = QStringLiteral("libx264"); // libx264, libx265, h264_nvenc
    Quality quality = Quality::High;
    QString container = QStringLiteral("mp4");      // mp4, mov, mkv
    int audioBitrateKbps = 192;

    int crf() const;
    QStringList encoderArguments() const;
};

// Graphe de filtres FFmpeg (« -filter_complex ») décrivant tout le montage.
struct RenderGraph
{
    QStringList inputs;     // arguments d'entrée (-ss … -i …)
    QString filter;         // graphe complet
    QString videoLabel;     // ex. "[vout]" (vide en mode audio seul)
    QString audioLabel;     // ex. "[aout]"
    double duration = 0;    // durée de la sortie
    QString error;

    bool isValid() const { return error.isEmpty(); }
};

struct GraphOptions
{
    QSize frame{1920, 1080};
    double fps = 30;
    bool video = true;          // false = audio seul (aperçu sonore)
    bool color = true;          // écrit des LUT .cube dans workDir
    bool texts = true;          // écrit des images PNG dans workDir
    QString workDir;            // dossier des fichiers temporaires (LUT, textes)
    double audioStart = 0;      // mode audio seul : commencer à cet instant
};

namespace render {

// Filtre de cadrage d'un clip (taille de l'image, bandes noires ou rognage, zoom).
QString geometryFilter(const VideoClip &clip, const QSize &frame);
// Chaîne « atempo » pour un facteur de vitesse quelconque (0.25 – 4).
QString atempoChain(double speed);
QString number(double v);

RenderGraph build(const EditProject &project, const GraphOptions &options);

// Commande d'export complète (sans le chemin de ffmpeg). La sortie est le dernier argument.
// Le processus doit être lancé avec workDir comme dossier de travail.
QStringList exportArguments(const EditProject &project, const ExportSettings &settings,
                            const QString &workDir, const QString &output, double *duration = nullptr,
                            QString *error = nullptr);

// Aperçu sonore : mixage complet à partir de « start », en PCM 16 bits stéréo 48 kHz sur la sortie standard.
QStringList audioPreviewArguments(const EditProject &project, double start, QString *error = nullptr,
                                  double maxSeconds = 0);

// Son de tout le montage pour la reconnaissance vocale : mono 16 kHz, flottants 32 bits, sur la sortie standard.
QStringList speechAudioArguments(const EditProject &project, QString *error = nullptr, double *duration = nullptr);

// Aperçu vidéo d'un clip : images brutes RGBA de taille « frame » sur la sortie standard.
// singleFrame = une seule image (déplacement de la tête de lecture), sinon un flux continu.
QStringList clipFrameArguments(const VideoClip &clip, const QSize &frame, double fps, double sourceTime,
                               bool singleFrame, double maxSeconds = 0);

constexpr int kAudioRate = 48000;

} // namespace render

} // namespace mt::editor
