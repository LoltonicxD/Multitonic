#pragma once

#include <QJsonObject>
#include <QString>

namespace mt {

// Métadonnées d'un fichier média, telles que renvoyées par ffprobe.
struct MediaInfo
{
    bool valid = false;
    QString container;      // ex. "mov,mp4,m4a,3gp,3g2,mj2"
    double duration = 0;    // secondes
    qint64 size = 0;        // octets
    qint64 bitrate = 0;     // bits/s

    bool hasVideo = false;
    QString videoCodec;     // ex. "h264"
    QString videoProfile;
    int width = 0;
    int height = 0;
    double fps = 0;         // images par seconde (pour de l'entrelacé : images, pas trames)
    QString pixelFormat;
    QString fieldOrder;     // "progressive", "tt", "bb", "tb", "bt" ou vide si inconnu

    bool hasAudio = false;
    QString audioCodec;
    int sampleRate = 0;
    int channels = 0;

    bool isInterlaced() const;
    // ex. "1080p", "1080i", "720p" — vide si pas de vidéo
    QString scanLabel() const;
    // ex. "1080i · 25 i/s"
    QString shortDescription() const;
    QString containerLabel() const;

    QJsonObject toJson() const;
    static MediaInfo fromJson(const QJsonObject &obj);
    // Analyse la sortie JSON de « ffprobe -show_format -show_streams »
    static MediaInfo fromProbeJson(const QByteArray &json);
};

// Libellés lisibles des codecs les plus courants (h264 → H.264)
QString prettyCodecName(const QString &codec);

} // namespace mt
