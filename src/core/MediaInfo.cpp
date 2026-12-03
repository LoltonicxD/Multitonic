#include "core/MediaInfo.h"

#include "core/Format.h"

#include <QJsonArray>
#include <QHash>
#include <QJsonDocument>

namespace mt {

namespace {

double parseRational(const QString &value)
{
    const QStringList parts = value.split('/');
    if (parts.size() == 2) {
        const double num = parts[0].toDouble();
        const double den = parts[1].toDouble();
        return den > 0 ? num / den : 0;
    }
    return value.toDouble();
}

} // namespace

bool MediaInfo::isInterlaced() const
{
    return fieldOrder == QLatin1String("tt") || fieldOrder == QLatin1String("bb")
        || fieldOrder == QLatin1String("tb") || fieldOrder == QLatin1String("bt");
}

QString MediaInfo::scanLabel() const
{
    if (!hasVideo || height <= 0)
        return {};
    return QString::number(height) + (isInterlaced() ? QLatin1Char('i') : QLatin1Char('p'));
}

QString MediaInfo::shortDescription() const
{
    QStringList parts;
    if (hasVideo) {
        parts << scanLabel();
        if (fps > 0)
            parts << fmt::rate(fps) + QStringLiteral(" i/s");
        parts << prettyCodecName(videoCodec);
    } else if (hasAudio) {
        parts << QStringLiteral("Audio") << prettyCodecName(audioCodec);
    }
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

QString MediaInfo::containerLabel() const
{
    const QString first = container.section(',', 0, 0);
    if (first == QLatin1String("mov"))
        return QStringLiteral("MP4 / MOV");
    if (first == QLatin1String("matroska"))
        return QStringLiteral("Matroska (MKV/WebM)");
    return first.toUpper();
}

QJsonObject MediaInfo::toJson() const
{
    return QJsonObject{
        {"valid", valid}, {"container", container}, {"duration", duration},
        {"size", double(size)}, {"bitrate", double(bitrate)},
        {"hasVideo", hasVideo}, {"videoCodec", videoCodec}, {"videoProfile", videoProfile},
        {"width", width}, {"height", height}, {"fps", fps},
        {"pixelFormat", pixelFormat}, {"fieldOrder", fieldOrder},
        {"hasAudio", hasAudio}, {"audioCodec", audioCodec},
        {"sampleRate", sampleRate}, {"channels", channels},
    };
}

MediaInfo MediaInfo::fromJson(const QJsonObject &o)
{
    MediaInfo m;
    m.valid = o.value("valid").toBool();
    m.container = o.value("container").toString();
    m.duration = o.value("duration").toDouble();
    m.size = qint64(o.value("size").toDouble());
    m.bitrate = qint64(o.value("bitrate").toDouble());
    m.hasVideo = o.value("hasVideo").toBool();
    m.videoCodec = o.value("videoCodec").toString();
    m.videoProfile = o.value("videoProfile").toString();
    m.width = o.value("width").toInt();
    m.height = o.value("height").toInt();
    m.fps = o.value("fps").toDouble();
    m.pixelFormat = o.value("pixelFormat").toString();
    m.fieldOrder = o.value("fieldOrder").toString();
    m.hasAudio = o.value("hasAudio").toBool();
    m.audioCodec = o.value("audioCodec").toString();
    m.sampleRate = o.value("sampleRate").toInt();
    m.channels = o.value("channels").toInt();
    return m;
}

MediaInfo MediaInfo::fromProbeJson(const QByteArray &json)
{
    MediaInfo m;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.isEmpty())
        return m;

    const QJsonObject format = root.value("format").toObject();
    m.container = format.value("format_name").toString();
    m.duration = format.value("duration").toString().toDouble();
    m.size = format.value("size").toString().toLongLong();
    m.bitrate = format.value("bit_rate").toString().toLongLong();

    const QJsonArray streams = root.value("streams").toArray();
    for (const QJsonValue &v : streams) {
        const QJsonObject s = v.toObject();
        const QString type = s.value("codec_type").toString();
        const bool attachedPic = s.value("disposition").toObject().value("attached_pic").toInt() == 1;
        if (type == QLatin1String("video") && !m.hasVideo && !attachedPic) {
            m.hasVideo = true;
            m.videoCodec = s.value("codec_name").toString();
            m.videoProfile = s.value("profile").toString();
            m.width = s.value("width").toInt();
            m.height = s.value("height").toInt();
            m.pixelFormat = s.value("pix_fmt").toString();
            m.fieldOrder = s.value("field_order").toString();
            double fps = parseRational(s.value("avg_frame_rate").toString());
            if (fps <= 0 || fps > 1000)
                fps = parseRational(s.value("r_frame_rate").toString());
            m.fps = fps;
            if (m.duration <= 0)
                m.duration = s.value("duration").toString().toDouble();
        } else if (type == QLatin1String("audio") && !m.hasAudio) {
            m.hasAudio = true;
            m.audioCodec = s.value("codec_name").toString();
            m.sampleRate = s.value("sample_rate").toString().toInt();
            m.channels = s.value("channels").toInt();
        }
    }
    m.valid = m.hasVideo || m.hasAudio;
    return m;
}

QString prettyCodecName(const QString &codec)
{
    static const QHash<QString, QString> names{
        {"h264", "H.264"}, {"hevc", "H.265"}, {"av1", "AV1"}, {"vp9", "VP9"}, {"vp8", "VP8"},
        {"prores", "ProRes"}, {"mpeg2video", "MPEG-2"}, {"mpeg4", "MPEG-4"}, {"dnxhd", "DNxHD"},
        {"mjpeg", "MJPEG"}, {"aac", "AAC"}, {"mp3", "MP3"}, {"opus", "Opus"}, {"vorbis", "Vorbis"},
        {"flac", "FLAC"}, {"ac3", "AC-3"}, {"eac3", "E-AC-3"}, {"pcm_s16le", "PCM 16 bits"},
        {"pcm_s24le", "PCM 24 bits"},
    };
    if (codec.isEmpty())
        return {};
    return names.value(codec, codec.toUpper());
}

} // namespace mt
