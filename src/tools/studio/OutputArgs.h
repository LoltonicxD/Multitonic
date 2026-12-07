#pragma once

#include "tools/studio/StudioSettings.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

namespace mt::studio {

// ---------------------------------------------------------------------------
// Encodeurs vidéo (logiciels et GPU) pilotés via FFmpeg
// ---------------------------------------------------------------------------
struct EncoderInfo
{
    QString id;          // identifiant stable enregistré dans les réglages
    QString label;       // nom affiché
    QString ffmpegName;  // nom de l'encodeur FFmpeg
    QString codec;       // h264, hevc, av1
    QString family;      // x264, x265, svt, nvenc, amf, qsv
    bool hardware = false;
    QList<QPair<QString, QString>> presets; // valeur FFmpeg, libellé
    QString defaultPreset;
    QStringList rateControls;              // CBR, VBR, CRF, CQP
    QStringList profiles;
    QStringList tunes;
    int qualityMin = 0;
    int qualityMax = 51;
    bool streamable() const { return codec == QLatin1String("h264"); }
};

class EncoderCatalog
{
public:
    static const QList<EncoderInfo> &all();
    static const EncoderInfo *find(const QString &id);
    static QList<EncoderInfo> forStreaming();

    // Disponibilité : renseignée par probe() (liste « ffmpeg -encoders » + essai d'encodage GPU).
    static bool probed();
    static bool isAvailable(const QString &id);
    static void setAvailable(const QSet<QString> &ids); // pour les tests
    // Bloquant (à lancer hors du fil de l'interface). Retourne les identifiants utilisables.
    static QSet<QString> probe(const QString &ffmpeg);
    // Encodeurs présents dans la sortie de « ffmpeg -encoders ».
    static QSet<QString> parseEncoderList(const QByteArray &output);
};

// ---------------------------------------------------------------------------
// Services de diffusion
// ---------------------------------------------------------------------------
struct StreamServer
{
    QString name;
    QString url;
};

struct StreamService
{
    QString id;
    QString name;
    QList<StreamServer> servers;
    QString keyUrl;       // page où l'on trouve sa clé de flux
    QString help;
    bool customServer = false; // l'utilisateur saisit l'URL
    int maxVideoKbps = 0;      // recommandation du service (0 = aucune)
    int maxAudioKbps = 0;
};

QList<StreamService> streamServices();
const StreamService *findService(const QString &id);
// URL complète à publier (serveur + clé, gabarit {stream_key}, identifiants éventuels).
QString streamUrl(const StreamSettings &stream);
// Même URL avec la clé masquée, pour les journaux et l'interface.
QString maskedStreamUrl(const StreamSettings &stream);
// Mêmes fonctions pour une destination de multi-diffusion.
QString destinationUrl(const StreamDestination &d);
QString maskedDestinationUrl(const StreamDestination &d);
// Vérifie une destination ; renvoie un message d'erreur ou une chaîne vide.
QString checkDestination(const StreamDestination &d);
// Échappe une URL pour la liste de sorties du muxer FFmpeg « tee » (séparateur « | »).
QString teeEscape(const QString &url);
// Serveurs d'ingestion Twitch renvoyés par https://ingest.twitch.tv/ingests.
QList<StreamServer> parseTwitchIngests(const QByteArray &json);

// ---------------------------------------------------------------------------
// Lignes de commande FFmpeg des sorties
// ---------------------------------------------------------------------------
enum class OutputKind { Stream, Record, Replay };

// Une destination effectivement envoyée par une diffusion.
struct PlannedDestination
{
    QString name;
    QString url;         // URL complète (avec la clé)
    QString displayUrl;  // clé masquée
};

struct OutputPlan
{
    OutputKind kind = OutputKind::Record;
    QStringList args;       // arguments FFmpeg (sans le programme)
    QList<int> tracks;      // pistes audio (1..6) à envoyer, dans l'ordre des entrées
    QString target;         // fichier, dossier ou URL
    QString displayTarget;  // cible affichable (clé masquée)
    QString error;          // non vide : configuration invalide
    QList<PlannedDestination> destinations; // diffusion : une entrée par plateforme, dans l'ordre du « tee »
    bool ok() const { return error.isEmpty(); }
};

// Encodage vidéo (codec, débit, préréglage…) pour un encodeur donné.
QStringList videoEncoderArgs(const EncoderSettings &enc, const VideoSettings &video, bool streaming);
// Chaîne de filtres : mise à l'échelle + conversion couleur vers le format de l'encodeur.
QString videoFilter(const EncoderSettings &enc, const VideoSettings &video);
QString pixelFormatFor(const EncoderInfo &info, const VideoSettings &video);
QStringList colorTagArgs(const VideoSettings &video);

// Entrées : images brutes BGRA sur l'entrée standard + une entrée PCM float par piste
// lue sur « audioInputUrl » (ex. tcp://127.0.0.1:port).
QStringList inputArgs(const StudioSettings &s, const QString &audioInputUrl, int trackCount);

OutputPlan planStream(const StudioSettings &s, const QString &audioInputUrl);
OutputPlan planRecord(const StudioSettings &s, const QString &audioInputUrl, const QString &file);
OutputPlan planReplay(const StudioSettings &s, const QString &audioInputUrl, const QString &folder);
// Chemin complet du prochain enregistrement (dossier + modèle + extension).
QString recordingPath(const StudioSettings &s, const QDateTime &when);
QString recordingExtension(const QString &format);
// Concatène des segments MPEG-TS sans réencodage (sauvegarde de la relecture / remux).
QStringList concatArgs(const QStringList &segments, const QString &output);
QStringList remuxArgs(const QString &input, const QString &output);

// Ligne d'erreur du muxer « tee » signalant qu'une destination a décroché
// (« Slave muxer #1 failed: …, continuing with 2/3 slaves. ») : renvoie son indice (0…) ou -1.
int parseTeeFailure(const QString &line, QString *reason = nullptr);

// Une ligne de « -progress » : clé=valeur.
struct OutputStats
{
    qint64 frames = 0;
    double fps = 0;
    double bitrateKbps = 0;
    qint64 totalBytes = 0;
    double outTimeSec = 0;
    qint64 dupFrames = 0;
    qint64 dropFrames = 0;
    double speed = 0;
};
// Met à jour « stats » avec une ligne de progression ; renvoie vrai à la fin d'un bloc (progress=…).
bool parseProgressLine(const QByteArray &line, OutputStats &stats);

} // namespace mt::studio
