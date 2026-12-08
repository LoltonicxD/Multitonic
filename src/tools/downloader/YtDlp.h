#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

// yt-dlp (licence Unlicense) : outil en ligne de commande qui récupère les vidéos de
// YouTube et de centaines d'autres sites. Il n'est pas livré avec Multitonic : il est
// téléchargé au premier usage (sa version doit suivre les changements des sites).
namespace mt::ytdlp {

QString binaryName();
QUrl downloadUrl();
// Emplacement où Multitonic installe sa propre copie.
QString installedPath();
// Exécutable choisi dans les Paramètres (vide = détection automatique).
QString customPath();
void setCustomPath(const QString &path);
// Chemin de l'exécutable à utiliser, ou chaîne vide s'il est introuvable.
QString executable();
// Environnement des processus yt-dlp (sortie en UTF-8).
QStringList environment();

enum class Kind { Video, Audio };

struct Options
{
    Kind kind = Kind::Video;
    int maxHeight = 1080;          // 0 = meilleure qualité disponible
    bool preferH264 = true;        // compatibilité maximale (lecteurs, montage)
    QString audioFormat = QStringLiteral("mp3");   // mp3, m4a, opus, flac, wav
    int audioKbps = 192;           // 0 = meilleure qualité (VBR)
    QString outputDir;
    bool playlist = false;
    bool embedThumbnail = true;
    bool embedMetadata = true;
    bool subtitles = false;
    QString subtitleLanguages = QStringLiteral("fr.*,en.*");
    QString cookiesBrowser;        // chrome, edge, firefox… (vide = aucun)
    QString ffmpegLocation;        // chemin de ffmpeg (vide = laisser yt-dlp chercher)
};

QStringList downloadArguments(const Options &o, const QString &url);
QStringList infoArguments(const QString &url, bool playlist);
// Liste d'adresses saisies (une par ligne, ou séparées par des espaces).
QStringList splitUrls(const QString &text);

struct Progress
{
    bool valid = false;
    qint64 downloaded = 0;
    qint64 total = 0;      // 0 si inconnu
    double speed = 0;      // octets/s
    double eta = -1;       // secondes
    double ratio() const { return total > 0 ? qBound(0.0, double(downloaded) / double(total), 1.0) : -1; }
};

// Lignes émises par les gabarits passés à yt-dlp.
Progress parseProgressLine(const QString &line);
QString parseTag(const QString &line, const QString &tag); // "[mt-file]chemin" → chemin

struct Info
{
    bool valid = false;
    QString id;
    QString title;
    QString uploader;
    QString thumbnail;
    QString extractor;
    double duration = 0;
    bool playlist = false;
    int entries = 0;
    QList<int> heights;     // hauteurs vidéo disponibles, décroissantes
    bool hasAudioOnly = false;
};
Info parseInfo(const QByteArray &json);

// Message compréhensible à partir de la sortie d'erreur de yt-dlp.
QString friendlyError(const QString &stderrText);

} // namespace mt::ytdlp
