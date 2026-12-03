#include "tools/converter/ConversionSettings.h"

#include "core/Format.h"

#include <QFileInfo>
#include <QJsonObject>
#include <QHash>
#include <QObject>

namespace mt {

namespace {

bool isOneOf(const QString &v, std::initializer_list<const char *> list)
{
    for (const char *s : list)
        if (v == QLatin1String(s))
            return true;
    return false;
}

QString rateArg(double fps)
{
    // Cadences NTSC exactes : ffmpeg préfère les fractions.
    if (qAbs(fps - 23.976) < 0.01)
        return QStringLiteral("24000/1001");
    if (qAbs(fps - 29.97) < 0.01)
        return QStringLiteral("30000/1001");
    if (qAbs(fps - 59.94) < 0.01)
        return QStringLiteral("60000/1001");
    return fmt::rate(fps);
}

int pick(ConversionSettings::Quality q, int maximum, int high, int balanced, int compact)
{
    switch (q) {
    case ConversionSettings::Quality::Maximum: return maximum;
    case ConversionSettings::Quality::High: return high;
    case ConversionSettings::Quality::Balanced: return balanced;
    case ConversionSettings::Quality::Compact: return compact;
    }
    return high;
}

QString pick(ConversionSettings::Speed s, const char *slow, const char *medium, const char *fast)
{
    switch (s) {
    case ConversionSettings::Speed::Slow: return QString::fromLatin1(slow);
    case ConversionSettings::Speed::Medium: return QString::fromLatin1(medium);
    case ConversionSettings::Speed::Fast: return QString::fromLatin1(fast);
    }
    return QString::fromLatin1(medium);
}

} // namespace

bool ConversionSettings::reencodesVideo() const
{
    return videoCodec != QLatin1String("copy") && videoCodec != QLatin1String("none")
        && !isAudioOnlyContainer();
}

bool ConversionSettings::isAudioOnlyContainer() const
{
    return isOneOf(container, {"mp3", "m4a"});
}

bool ConversionSettings::supportsTargetSize() const
{
    return isOneOf(videoCodec, {"libx264", "libx265", "libsvtav1", "libvpx-vp9", "h264_nvenc", "hevc_nvenc", "mpeg2video"});
}

int ConversionSettings::targetVideoBitrateKbps(const MediaInfo &source) const
{
    if (targetSizeMB <= 0 || source.duration <= 0)
        return 0;
    // Taille totale en kilobits, moins l'audio, avec 3 % de marge pour le conteneur.
    const double totalKbits = targetSizeMB * 1024.0 * 1024.0 * 8.0 / 1000.0;
    const bool lossyAudio = isOneOf(audioCodec, {"aac", "libmp3lame", "libopus", "ac3"});
    const double audioKbps = audioCodec == QLatin1String("none") ? 0 : (lossyAudio ? audioBitrateKbps : 256);
    const double video = totalKbits / source.duration * 0.97 - audioKbps;
    return qMax(50, int(video));
}

QJsonObject ConversionSettings::toJson() const
{
    return QJsonObject{
        {"container", container}, {"videoCodec", videoCodec}, {"audioCodec", audioCodec},
        {"audioBitrateKbps", audioBitrateKbps}, {"targetHeight", targetHeight},
        {"customWidth", customWidth}, {"scan", int(scan)}, {"frameRate", frameRate},
        {"fpsMethod", int(fpsMethod)}, {"quality", int(quality)}, {"speed", int(speed)},
        {"targetSizeMB", targetSizeMB},
    };
}

ConversionSettings ConversionSettings::fromJson(const QJsonObject &o)
{
    ConversionSettings s;
    s.container = o.value("container").toString(s.container);
    s.videoCodec = o.value("videoCodec").toString(s.videoCodec);
    s.audioCodec = o.value("audioCodec").toString(s.audioCodec);
    s.audioBitrateKbps = o.value("audioBitrateKbps").toInt(s.audioBitrateKbps);
    s.targetHeight = o.value("targetHeight").toInt();
    s.customWidth = o.value("customWidth").toInt();
    s.scan = ScanMode(qBound(0, o.value("scan").toInt(), 3));
    s.frameRate = o.value("frameRate").toDouble();
    s.fpsMethod = FpsMethod(qBound(0, o.value("fpsMethod").toInt(), 2));
    s.quality = Quality(qBound(0, o.value("quality").toInt(1), 3));
    s.speed = Speed(qBound(0, o.value("speed").toInt(1), 2));
    s.targetSizeMB = o.value("targetSizeMB").toDouble();
    return s;
}

bool ConversionSettings::changesImage() const
{
    return targetHeight > 0 || frameRate > 0 || scan != ScanMode::Keep;
}

QStringList ConversionSettings::videoFilters(const MediaInfo &source) const
{
    QStringList f;
    if (!reencodesVideo())
        return f;

    // 1. Désentrelacement (i → p) : bwdif, meilleur compromis qualité/vitesse de ffmpeg.
    if (scan == ScanMode::Progressive)
        f << QStringLiteral("bwdif=mode=send_frame:parity=auto:deint=all");
    else if (scan == ScanMode::ProgressiveDouble)
        f << QStringLiteral("bwdif=mode=send_field:parity=auto:deint=all");

    // 2. Cadence d'images. Pour un entrelacement, la cadence choisie est celle des
    //    images progressives d'entrée de l'entrelaceur (2 × cadence finale).
    if (frameRate > 0) {
        const double rate = scan == ScanMode::Interlaced ? frameRate * 2 : frameRate;
        const QString r = rateArg(rate);
        switch (fpsMethod) {
        case FpsMethod::DropDuplicate:
            f << QStringLiteral("fps=%1").arg(r);
            break;
        case FpsMethod::Blend:
            f << QStringLiteral("framerate=fps=%1").arg(r);
            break;
        case FpsMethod::Interpolate:
            f << QStringLiteral("minterpolate=fps=%1:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:vsbmc=1").arg(r);
            break;
        }
    }

    // 3. Résolution.
    const bool keepsInterlacing = scan == ScanMode::Keep && source.isInterlaced();
    const QString interl = keepsInterlacing ? QStringLiteral(":interl=1") : QString();
    if (targetHeight > 0 && customWidth > 0) {
        f << QStringLiteral("scale=%1:%2:flags=lanczos:force_original_aspect_ratio=decrease%3")
                 .arg(customWidth).arg(targetHeight).arg(interl)
          << QStringLiteral("pad=%1:%2:(ow-iw)/2:(oh-ih)/2").arg(customWidth).arg(targetHeight)
          << QStringLiteral("setsar=1");
    } else if (targetHeight > 0) {
        f << QStringLiteral("scale=-2:%1:flags=lanczos%2").arg(targetHeight).arg(interl);
    }

    // 4. Entrelacement (p → i) : deux images progressives forment une image entrelacée.
    if (scan == ScanMode::Interlaced)
        f << QStringLiteral("interlace=scan=tff:lowpass=complex");

    // 5. Format de pixels compatible avec les lecteurs courants.
    if (videoCodec == QLatin1String("prores_ks"))
        f << QStringLiteral("format=yuv422p10le");
    else
        f << QStringLiteral("format=yuv420p");
    return f;
}

QStringList ConversionSettings::buildArguments(const QString &input, const QString &output,
                                               const MediaInfo &source) const
{
    QStringList a{"-hide_banner", "-nostdin", "-y", "-i", input};

    // ----- Vidéo -----
    if (videoCodec == QLatin1String("none") || isAudioOnlyContainer()) {
        a << "-vn";
    } else if (videoCodec == QLatin1String("copy")) {
        a << "-c:v" << "copy";
    } else {
        const QStringList filters = videoFilters(source);
        if (!filters.isEmpty())
            a << "-vf" << filters.join(',');

        a << "-c:v" << videoCodec;
        const int targetKbps = supportsTargetSize() ? targetVideoBitrateKbps(source) : 0;
        if (targetKbps > 0) {
            // Taille cible : débit moyen plafonné (un seul passage).
            a << "-b:v" << QStringLiteral("%1k").arg(targetKbps)
              << "-maxrate" << QStringLiteral("%1k").arg(int(targetKbps * 1.5))
              << "-bufsize" << QStringLiteral("%1k").arg(targetKbps * 2);
            if (videoCodec == QLatin1String("libx264"))
                a << "-preset" << pick(speed, "slow", "medium", "veryfast");
            else if (videoCodec == QLatin1String("libx265"))
                a << "-preset" << pick(speed, "slow", "medium", "fast");
            else if (videoCodec == QLatin1String("libsvtav1"))
                a << "-preset" << pick(speed, "4", "7", "10");
            else if (videoCodec == QLatin1String("libvpx-vp9"))
                a << "-deadline" << "good" << "-cpu-used" << pick(speed, "1", "3", "5") << "-row-mt" << "1";
            else if (videoCodec.endsWith(QLatin1String("_nvenc")))
                a << "-preset" << pick(speed, "p7", "p5", "p2");
            if (isOneOf(videoCodec, {"libx265"}) && isOneOf(container, {"mp4", "mov"}))
                a << "-tag:v" << "hvc1";
        } else if (videoCodec == QLatin1String("libx264")) {
            a << "-crf" << QString::number(pick(quality, 17, 20, 23, 28))
              << "-preset" << pick(speed, "slow", "medium", "veryfast");
        } else if (videoCodec == QLatin1String("libx265")) {
            a << "-crf" << QString::number(pick(quality, 19, 22, 26, 30))
              << "-preset" << pick(speed, "slow", "medium", "fast");
            if (isOneOf(container, {"mp4", "mov"}))
                a << "-tag:v" << "hvc1"; // lecture sur appareils Apple
        } else if (videoCodec == QLatin1String("libsvtav1")) {
            a << "-crf" << QString::number(pick(quality, 22, 28, 34, 42))
              << "-preset" << pick(speed, "4", "7", "10");
        } else if (videoCodec == QLatin1String("libvpx-vp9")) {
            a << "-crf" << QString::number(pick(quality, 18, 26, 32, 40)) << "-b:v" << "0"
              << "-deadline" << "good" << "-cpu-used" << pick(speed, "1", "3", "5")
              << "-row-mt" << "1";
        } else if (isOneOf(videoCodec, {"h264_nvenc", "hevc_nvenc"})) {
            a << "-rc" << "vbr" << "-cq" << QString::number(pick(quality, 18, 22, 27, 32))
              << "-b:v" << "0" << "-preset" << pick(speed, "p7", "p5", "p2");
        } else if (videoCodec == QLatin1String("prores_ks")) {
            // 3 = HQ, 2 = Standard, 1 = LT, 0 = Proxy
            a << "-profile:v" << QString::number(pick(quality, 3, 2, 1, 0)) << "-vendor" << "apl0";
        } else if (videoCodec == QLatin1String("mpeg2video")) {
            a << "-q:v" << QString::number(pick(quality, 2, 3, 5, 8)) << "-maxrate" << "40M"
              << "-bufsize" << "8M";
        }

        const bool interlacedOut = scan == ScanMode::Interlaced
            || (scan == ScanMode::Keep && source.isInterlaced());
        if (interlacedOut) {
            a << "-flags" << "+ilme+ildct" << "-field_order" << "tt";
            if (videoCodec == QLatin1String("libx264"))
                a << "-x264-params" << "tff=1";
        }
    }

    // ----- Audio -----
    if (audioCodec == QLatin1String("none")) {
        a << "-an";
    } else if (audioCodec == QLatin1String("copy")) {
        a << "-c:a" << "copy";
    } else {
        a << "-c:a" << audioCodec;
        if (isOneOf(audioCodec, {"aac", "libmp3lame", "libopus", "ac3"}))
            a << "-b:a" << QStringLiteral("%1k").arg(audioBitrateKbps);
        // ProRes/montage : audio PCM 48 kHz classique
        if (audioCodec.startsWith(QLatin1String("pcm_")))
            a << "-ar" << "48000";
    }

    // Conserver métadonnées et chapitres, sous-titres ignorés (souvent incompatibles).
    a << "-map_metadata" << "0" << "-sn";
    if (isOneOf(container, {"mp4", "mov"}))
        a << "-movflags" << "+faststart";

    a << output;
    return a;
}

QStringList ConversionSettings::warnings(const MediaInfo &source) const
{
    QStringList w;
    if (container == QLatin1String("webm")) {
        if (!isOneOf(videoCodec, {"libvpx-vp9", "libsvtav1", "none"}))
            w << QObject::tr("Le WebM n'accepte que les vidéos VP9 ou AV1.");
        if (!isOneOf(audioCodec, {"libopus", "none"}))
            w << QObject::tr("Le WebM n'accepte que l'audio Opus.");
    }
    if (container == QLatin1String("mp4")) {
        if (videoCodec == QLatin1String("prores_ks") || videoCodec == QLatin1String("mpeg2video"))
            w << QObject::tr("ProRes et MPEG-2 se placent plutôt dans un fichier MOV ou MKV.");
        if (audioCodec == QLatin1String("flac") || audioCodec.startsWith(QLatin1String("pcm_")))
            w << QObject::tr("L'audio FLAC/PCM est mal pris en charge en MP4 : préférez MKV ou MOV.");
    }
    if (container == QLatin1String("mp3") && !isOneOf(audioCodec, {"libmp3lame", "copy"}))
        w << QObject::tr("Un fichier MP3 doit contenir de l'audio MP3.");
    if (container == QLatin1String("m4a") && !isOneOf(audioCodec, {"aac", "copy"}))
        w << QObject::tr("Un fichier M4A doit contenir de l'audio AAC.");
    if (isAudioOnlyContainer() && audioCodec == QLatin1String("none"))
        w << QObject::tr("Ce format est audio uniquement : ne désactivez pas l'audio.");
    if (videoCodec == QLatin1String("copy") && changesImage())
        w << QObject::tr("En mode « copie », la vidéo n'est pas réencodée : résolution, balayage et cadence sont ignorés.");
    if (scan == ScanMode::Interlaced
        && !isOneOf(videoCodec, {"libx264", "mpeg2video", "prores_ks", "h264_nvenc"}))
        w << QObject::tr("La sortie entrelacée n'est fiable qu'en H.264, MPEG-2 ou ProRes.");
    if (scan == ScanMode::Interlaced && source.isInterlaced())
        w << QObject::tr("La source est déjà entrelacée.");
    if ((scan == ScanMode::Progressive || scan == ScanMode::ProgressiveDouble) && source.valid
        && source.hasVideo && !source.isInterlaced())
        w << QObject::tr("La source semble déjà progressive : le désentrelacement n'aura que peu d'effet.");
    if (targetSizeMB > 0 && reencodesVideo()) {
        if (!supportsTargetSize())
            w << QObject::tr("La taille cible n'est pas disponible avec ce codec (qualité « Haute » utilisée).");
        else if (source.valid && source.duration <= 0)
            w << QObject::tr("Durée inconnue : impossible de viser une taille, qualité « Haute » utilisée.");
        else if (source.duration > 0 && targetVideoBitrateKbps(source) < 300)
            w << QObject::tr("Taille cible très petite pour cette durée : l'image sera très dégradée.");
    }
    if (frameRate > 0 && fpsMethod == FpsMethod::Interpolate)
        w << QObject::tr("L'interpolation de mouvement est très lente (souvent plus lente que le temps réel).");
    if (targetHeight > 0 && source.height > 0 && targetHeight > source.height)
        w << QObject::tr("La résolution choisie est supérieure à celle de la source (agrandissement).");
    return w;
}

QString ConversionSettings::suggestedFileName(const QString &input, const MediaInfo &source) const
{
    const QFileInfo fi(input);
    QString suffix;
    if (reencodesVideo()) {
        const int h = targetHeight > 0 ? targetHeight : source.height;
        if (h > 0) {
            bool interlaced = source.isInterlaced();
            if (scan == ScanMode::Interlaced)
                interlaced = true;
            else if (scan != ScanMode::Keep)
                interlaced = false;
            suffix = QString::number(h) + (interlaced ? 'i' : 'p');
            // Convention broadcast : en entrelacé on indique les trames (1080i50 = 25 images/s).
            const double rate = conversion::outputFrameRate(*this, source) * (interlaced ? 2 : 1);
            if (rate > 0)
                suffix += fmt::rate(rate);
        }
    }
    const bool noVideo = videoCodec == QLatin1String("none") || isAudioOnlyContainer();
    const QString codec = conversion::shortCodecName(noVideo ? audioCodec : videoCodec);
    QStringList parts{fi.completeBaseName()};
    if (!suffix.isEmpty())
        parts << suffix;
    if (!codec.isEmpty())
        parts << codec;
    return parts.join('_') + '.' + container;
}

namespace conversion {

QVector<Choice> containers()
{
    return {
        {QObject::tr("MP4 — universel"), "mp4"},
        {QObject::tr("MKV — Matroska, très flexible"), "mkv"},
        {QObject::tr("MOV — QuickTime / montage"), "mov"},
        {QObject::tr("WebM — web ouvert"), "webm"},
        {QObject::tr("M4A — audio seul (AAC)"), "m4a"},
        {QObject::tr("MP3 — audio seul"), "mp3"},
    };
}

QVector<Choice> videoCodecs()
{
    return {
        {QObject::tr("H.264 / AVC — compatible partout"), "libx264"},
        {QObject::tr("H.265 / HEVC — 2× plus compact"), "libx265"},
        {QObject::tr("AV1 — nouvelle génération"), "libsvtav1"},
        {QObject::tr("VP9 — web (YouTube)"), "libvpx-vp9"},
        {QObject::tr("H.264 NVIDIA (NVENC, rapide)"), "h264_nvenc"},
        {QObject::tr("H.265 NVIDIA (NVENC, rapide)"), "hevc_nvenc"},
        {QObject::tr("Apple ProRes 422 — montage"), "prores_ks"},
        {QObject::tr("MPEG-2 — DVD / diffusion"), "mpeg2video"},
        {QObject::tr("Copier sans réencoder"), "copy"},
        {QObject::tr("Aucune vidéo (audio seul)"), "none"},
    };
}

QVector<Choice> audioCodecs()
{
    return {
        {QObject::tr("AAC"), "aac"},
        {QObject::tr("MP3"), "libmp3lame"},
        {QObject::tr("Opus"), "libopus"},
        {QObject::tr("AC-3 (Dolby Digital)"), "ac3"},
        {QObject::tr("FLAC — sans perte"), "flac"},
        {QObject::tr("PCM 16 bits — non compressé"), "pcm_s16le"},
        {QObject::tr("Copier sans réencoder"), "copy"},
        {QObject::tr("Aucun audio"), "none"},
    };
}

QString shortCodecName(const QString &encoder)
{
    static const QHash<QString, QString> names{
        {"libx264", "h264"}, {"h264_nvenc", "h264"}, {"libx265", "h265"}, {"hevc_nvenc", "h265"},
        {"libsvtav1", "av1"}, {"libvpx-vp9", "vp9"}, {"prores_ks", "prores"},
        {"mpeg2video", "mpeg2"}, {"aac", "aac"}, {"libmp3lame", "mp3"}, {"libopus", "opus"},
        {"ac3", "ac3"}, {"flac", "flac"}, {"pcm_s16le", "pcm"},
    };
    return names.value(encoder);
}

double outputFrameRate(const ConversionSettings &s, const MediaInfo &source)
{
    if (s.frameRate > 0)
        return s.frameRate;
    if (source.fps <= 0)
        return 0;
    switch (s.scan) {
    case ConversionSettings::ScanMode::ProgressiveDouble:
        return source.isInterlaced() ? source.fps * 2 : source.fps;
    case ConversionSettings::ScanMode::Interlaced:
        return source.isInterlaced() ? source.fps : source.fps / 2;
    default:
        return source.fps;
    }
}

} // namespace conversion

} // namespace mt
