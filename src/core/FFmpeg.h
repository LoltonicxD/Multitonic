#pragma once

#include <QString>
#include <QStringList>

namespace mt::ffmpeg {

// Dossier choisi par l'utilisateur (Paramètres) ; vide = détection automatique.
QString customDirectory();
void setCustomDirectory(const QString &dir);

// Chemin complet de « ffmpeg » ou « ffprobe », ou chaîne vide s'il est introuvable.
// Ordre de recherche : dossier personnalisé, dossier de l'application, PATH.
QString executable(const QString &name);
inline QString ffmpegPath() { return executable(QStringLiteral("ffmpeg")); }
inline QString ffprobePath() { return executable(QStringLiteral("ffprobe")); }
bool isAvailable();

QStringList probeArguments(const QString &file);
QStringList thumbnailArguments(const QString &input, const QString &output, double atSeconds);

} // namespace mt::ffmpeg
