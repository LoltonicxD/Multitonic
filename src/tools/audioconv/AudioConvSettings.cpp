#include "tools/audioconv/AudioConvSettings.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>

namespace mt::audioconv {

QVector<Format> formats()
{
    return {
        {QStringLiteral("mp3"), QStringLiteral("MP3"), QStringLiteral("mp3"), QStringLiteral("libmp3lame"), false, true},
        {QStringLiteral("m4a"), QStringLiteral("M4A (AAC)"), QStringLiteral("m4a"), QStringLiteral("aac"), false, true},
        {QStringLiteral("opus"), QStringLiteral("Opus"), QStringLiteral("opus"), QStringLiteral("libopus"), false, false},
        {QStringLiteral("ogg"), QStringLiteral("OGG Vorbis"), QStringLiteral("ogg"), QStringLiteral("libvorbis"), false, false},
        {QStringLiteral("flac"), QObject::tr("FLAC (sans perte)"), QStringLiteral("flac"), QStringLiteral("flac"), true, true},
        {QStringLiteral("alac"), QObject::tr("ALAC / Apple Lossless (M4A)"), QStringLiteral("m4a"), QStringLiteral("alac"), true, true},
        {QStringLiteral("wav"), QObject::tr("WAV (non compressé)"), QStringLiteral("wav"), QStringLiteral("pcm"), true, false},
        {QStringLiteral("aiff"), QObject::tr("AIFF (non compressé)"), QStringLiteral("aiff"), QStringLiteral("pcm"), true, false},
    };
}

Format format(const QString &id)
{
    for (const Format &f : formats())
        if (f.id == id)
            return f;
    return formats().first();
}

QJsonObject Settings::toJson() const
{
    return {{"format", format},        {"bitrate", bitrateKbps},   {"vbr", vbrQuality},
            {"sampleRate", sampleRate}, {"channels", channels},     {"bitDepth", bitDepth},
            {"normalize", normalize},   {"metadata", keepMetadata}, {"cover", keepCover}};
}

Settings Settings::fromJson(const QJsonObject &o)
{
    Settings s;
    s.format = o.value("format").toString(s.format);
    s.bitrateKbps = o.value("bitrate").toInt(s.bitrateKbps);
    s.vbrQuality = o.value("vbr").toInt(s.vbrQuality);
    s.sampleRate = o.value("sampleRate").toInt(s.sampleRate);
    s.channels = o.value("channels").toInt(s.channels);
    s.bitDepth = o.value("bitDepth").toInt(s.bitDepth);
    s.normalize = o.value("normalize").toBool(s.normalize);
    s.keepMetadata = o.value("metadata").toBool(s.keepMetadata);
    s.keepCover = o.value("cover").toBool(s.keepCover);
    return s;
}

QStringList buildArguments(const Settings &s, const QString &input, const QString &output, int sourceSampleRate)
{
    const Format f = format(s.format);
    QStringList a{QStringLiteral("-hide_banner"), QStringLiteral("-nostdin"), QStringLiteral("-y"),
                  QStringLiteral("-i"), input};
    const bool cover = s.keepCover && f.cover;
    a << QStringLiteral("-map") << QStringLiteral("0:a:0");
    if (cover) {
        // Seulement les images attachées (pochettes), jamais une vraie piste vidéo :
        // « v » = toutes les vidéos, « V » = les vidéos qui ne sont pas des pochettes.
        a << QStringLiteral("-map") << QStringLiteral("0:v?") << QStringLiteral("-map") << QStringLiteral("-0:V?")
          << QStringLiteral("-c:v") << QStringLiteral("copy") << QStringLiteral("-disposition:v")
          << QStringLiteral("attached_pic");
    } else {
        a << QStringLiteral("-vn");
    }
    a << QStringLiteral("-sn") << QStringLiteral("-dn");
    a << QStringLiteral("-map_metadata") << (s.keepMetadata ? QStringLiteral("0") : QStringLiteral("-1"));
    a << QStringLiteral("-map_chapters") << QStringLiteral("-1");

    // Codec.
    if (f.id == QLatin1String("wav"))
        a << QStringLiteral("-c:a") << (s.bitDepth >= 24 ? QStringLiteral("pcm_s24le") : QStringLiteral("pcm_s16le"));
    else if (f.id == QLatin1String("aiff"))
        a << QStringLiteral("-c:a") << (s.bitDepth >= 24 ? QStringLiteral("pcm_s24be") : QStringLiteral("pcm_s16be"));
    else
        a << QStringLiteral("-c:a") << f.codec;

    if (f.id == QLatin1String("mp3")) {
        if (s.bitrateKbps > 0)
            a << QStringLiteral("-b:a") << QStringLiteral("%1k").arg(s.bitrateKbps);
        else
            a << QStringLiteral("-q:a") << QString::number(qBound(0, s.vbrQuality, 9));
        a << QStringLiteral("-id3v2_version") << QStringLiteral("3");
    } else if (f.id == QLatin1String("m4a") || f.id == QLatin1String("opus") || f.id == QLatin1String("ogg")) {
        const int kb = s.bitrateKbps > 0 ? s.bitrateKbps : (f.id == QLatin1String("opus") ? 160 : 256);
        a << QStringLiteral("-b:a") << QStringLiteral("%1k").arg(kb);
    } else if (f.id == QLatin1String("flac")) {
        a << QStringLiteral("-compression_level") << QStringLiteral("8");
    }
    if (f.extension == QLatin1String("m4a"))
        a << QStringLiteral("-movflags") << QStringLiteral("+faststart");

    // Fréquence : le MP3 s'arrête à 48 kHz, l'Opus travaille toujours à 48 kHz.
    int rate = s.sampleRate;
    if (rate == 0 && s.normalize)
        rate = sourceSampleRate > 0 ? sourceSampleRate : 48000; // loudnorm sortirait en 192 kHz
    if (f.id == QLatin1String("mp3") && (rate > 48000 || (rate == 0 && sourceSampleRate > 48000)))
        rate = 48000;
    if (f.id == QLatin1String("opus"))
        rate = 48000;
    if (rate > 0)
        a << QStringLiteral("-ar") << QString::number(rate);
    if (s.channels > 0)
        a << QStringLiteral("-ac") << QString::number(s.channels);
    if (s.normalize)
        a << QStringLiteral("-af") << QStringLiteral("loudnorm=I=-16:TP=-1.5:LRA=11");
    a << output;
    return a;
}

QString outputPath(const QString &input, const QString &dir, const QString &extension, const QStringList &reserved)
{
    const QFileInfo fi(input);
    const QString base = fi.completeBaseName();
    const QDir d(dir.isEmpty() ? fi.absolutePath() : dir);
    QString candidate = d.filePath(base + '.' + extension);
    int n = 2;
    auto taken = [&](const QString &p) {
        return QFileInfo::exists(p) || reserved.contains(p, Qt::CaseInsensitive)
               || QFileInfo(p).absoluteFilePath() == fi.absoluteFilePath();
    };
    while (taken(candidate))
        candidate = d.filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(n++).arg(extension));
    return candidate;
}

} // namespace mt::audioconv
