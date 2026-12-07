#pragma once

#include <QHash>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace mt::studio {

constexpr int kAudioTracks = 6;

// Réglages d'encodage d'une sortie (diffusion ou enregistrement).
struct EncoderSettings
{
    QString encoder = QStringLiteral("x264");   // identifiant de EncoderCatalog
    QString rateControl = QStringLiteral("CBR"); // CBR, VBR, CQP (qualité constante), CRF
    int bitrateKbps = 6000;
    int maxBitrateKbps = 0;                      // VBR : 0 = 1,5 × débit
    int quality = 23;                            // CRF / CQ / QP
    int keyframeSec = 2;                         // 0 = automatique
    QString preset;                              // vide = préréglage par défaut de l'encodeur
    QString profile = QStringLiteral("high");
    QString tune;
    int bframes = 2;
    bool psychoVisual = true;                    // AQ (NVENC) / psy (x264)
    QString customOptions;                       // « -option valeur » ajoutées telles quelles

    QVariantMap toMap() const;
    static EncoderSettings fromMap(const QVariantMap &m);
};

// Une destination de diffusion (plateforme + clé). Le flux est encodé une seule fois puis
// envoyé à toutes les destinations actives (multi-diffusion).
struct StreamDestination
{
    QString name;                                // nom affiché (vide = nom du service)
    bool enabled = true;
    QString service = QStringLiteral("youtube");
    QString server;                              // vide = serveur par défaut du service
    QString key;
    bool useAuth = false;
    QString username;
    QString password;

    QString displayName() const;
    QVariantMap toMap() const;
    static StreamDestination fromMap(const QVariantMap &m);
};

struct StreamSettings
{
    QString service = QStringLiteral("twitch");
    QString server;                              // URL du serveur (vide = serveur par défaut du service)
    QString key;                                 // clé de flux
    bool useAuth = false;
    QString username;
    QString password;
    EncoderSettings video;
    int audioBitrate = 160;
    int audioTrack = 1;                          // 1..6
    bool primaryEnabled = true;                  // la destination ci-dessus (service/serveur/clé)
    QList<StreamDestination> extraDestinations;  // multi-diffusion : destinations supplémentaires

    // Destination principale (champs ci-dessus) sous forme de StreamDestination.
    StreamDestination primary() const;
    // Toutes les destinations actives, la principale en premier.
    QList<StreamDestination> activeDestinations() const;
};

struct RecordSettings
{
    QString folder;
    QString format = QStringLiteral("mkv");      // mkv, mp4, fmp4, mov, flv, ts
    QString filenamePattern = QStringLiteral("%Y-%m-%d %H-%M-%S");
    bool sameAsStream = false;                   // réutilise l'encodeur de la diffusion
    EncoderSettings video;
    QString audioEncoder = QStringLiteral("aac"); // aac, opus, flac, pcm
    int audioBitrate = 192;
    int tracksMask = 1;                          // bit 0 = piste 1
    bool remuxToMp4 = false;                     // MKV → MP4 sans réencodage à la fin
    bool replayBuffer = false;
    int replaySeconds = 30;
};

struct VideoSettings
{
    QSize base{1920, 1080};                      // canevas
    QSize output{1920, 1080};                    // sortie (mise à l'échelle)
    QString scaleFilter = QStringLiteral("bicubic"); // bilinear, bicubic, lanczos, area
    int fpsNum = 30;
    int fpsDen = 1;
    QString colorFormat = QStringLiteral("nv12"); // nv12, i420, i444
    QString colorSpace = QStringLiteral("709");   // 709, 601, 2100pq (non : SDR seulement)
    QString colorRange = QStringLiteral("partial"); // partial, full

    double fps() const { return fpsDen > 0 ? double(fpsNum) / fpsDen : 30.0; }
};

struct AudioSettings
{
    int sampleRate = 48000;
    int channels = 2;
    // Périphériques globaux (comme « Audio du bureau » / « Mic/Aux ») : « default », « disabled » ou id.
    QString desktop1 = QStringLiteral("default");
    QString desktop2 = QStringLiteral("disabled");
    QString mic1 = QStringLiteral("default");
    QString mic2 = QStringLiteral("disabled");
    QString mic3 = QStringLiteral("disabled");
    QString monitorDevice = QStringLiteral("default");
    QString meterDecay = QStringLiteral("fast");  // fast, medium, slow
    bool peakHold = true;
};

struct GeneralSettings
{
    bool confirmStartStream = true;
    bool confirmStopStream = true;
    bool confirmStopRecord = false;
    bool recordWhenStreaming = false;
    bool keepRecordingWhenStreamStops = true;
    bool snapping = true;
    int snapDistance = 10;
    bool swapScenesAfterTransition = true;       // mode studio : l'ancien programme passe en aperçu
    bool duplicateSceneOnStudio = false;
    bool showSafeAreas = false;
};

struct AdvancedSettings
{
    bool autoReconnect = true;
    int retryDelaySec = 5;
    int maxRetries = 20;
    int previewFps = 30;                         // cadence d'affichage de l'aperçu
    QString screenshotFolder;                    // vide = dossier d'enregistrement
    bool lowLatencyTcp = true;                   // TCP_NODELAY côté RTMP
};

struct StudioSettings
{
    GeneralSettings general;
    StreamSettings stream;
    RecordSettings record;
    VideoSettings video;
    AudioSettings audio;
    AdvancedSettings advanced;
    QHash<QString, QString> hotkeys;             // action → séquence (texte portable)

    static StudioSettings load();
    void save() const;
    static StudioSettings defaults();

    QVariantMap toMap() const;
    static StudioSettings fromMap(const QVariantMap &m);

    // Encodeur réellement utilisé par l'enregistrement.
    const EncoderSettings &recordEncoder() const { return record.sameAsStream ? stream.video : record.video; }
};

// Actions qui acceptent un raccourci clavier.
struct HotkeyAction
{
    QString id;
    QString label;
    QString defaultSequence;
};
QList<HotkeyAction> hotkeyActions();

// Résolutions courantes proposées dans les réglages vidéo.
QList<QSize> commonResolutions();
// Cadences courantes : (numérateur, dénominateur, libellé).
struct FpsPreset
{
    int num;
    int den;
    QString label;
};
QList<FpsPreset> commonFps();

// Nom de fichier d'enregistrement d'après le modèle (%Y %m %d %H %M %S, %CCYY etc.).
QString formatFilename(const QString &pattern, const QDateTime &when);

} // namespace mt::studio
