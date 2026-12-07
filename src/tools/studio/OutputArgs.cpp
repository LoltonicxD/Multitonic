#include "tools/studio/OutputArgs.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>

#include <cmath>

namespace mt::studio {

namespace {

QList<QPair<QString, QString>> x26xPresets()
{
    return {{"ultrafast", QObject::tr("ultrafast (le plus léger)")},
            {"superfast", "superfast"},
            {"veryfast", QObject::tr("veryfast (recommandé)")},
            {"faster", "faster"},
            {"fast", "fast"},
            {"medium", "medium"},
            {"slow", "slow"},
            {"slower", "slower"},
            {"veryslow", QObject::tr("veryslow (meilleure qualité)")}};
}

QList<QPair<QString, QString>> nvencPresets()
{
    return {{"p1", QObject::tr("P1 : le plus rapide")}, {"p2", QObject::tr("P2 : plus rapide")},
            {"p3", QObject::tr("P3 : rapide")},         {"p4", QObject::tr("P4 : moyen")},
            {"p5", QObject::tr("P5 : lent (bonne qualité)")}, {"p6", QObject::tr("P6 : plus lent")},
            {"p7", QObject::tr("P7 : qualité maximale")}};
}

QList<QPair<QString, QString>> amfPresets()
{
    return {{"speed", QObject::tr("Vitesse")}, {"balanced", QObject::tr("Équilibré")}, {"quality", QObject::tr("Qualité")}};
}

QList<QPair<QString, QString>> qsvPresets()
{
    return {{"veryfast", "veryfast"}, {"faster", "faster"}, {"fast", "fast"}, {"medium", "medium"},
            {"slow", "slow"},         {"slower", "slower"}, {"veryslow", "veryslow"}};
}

QList<QPair<QString, QString>> svtPresets()
{
    QList<QPair<QString, QString>> p;
    for (int i = 4; i <= 12; ++i)
        p.append({QString::number(i), i == 8 ? QObject::tr("%1 (recommandé)").arg(i) : QString::number(i)});
    return p;
}

QList<EncoderInfo> buildCatalog()
{
    const QStringList allRc{"CBR", "VBR", "CRF", "CQP"};
    QList<EncoderInfo> l;
    auto add = [&](EncoderInfo e) { l.append(std::move(e)); };

    add({"x264", QObject::tr("x264 (logiciel, H.264)"), "libx264", "h264", "x264", false, x26xPresets(), "veryfast",
         allRc, {"baseline", "main", "high"}, {"film", "animation", "grain", "stillimage", "zerolatency"}, 0, 51});
    add({"nvenc_h264", QObject::tr("NVIDIA NVENC H.264"), "h264_nvenc", "h264", "nvenc", true, nvencPresets(), "p5",
         allRc, {"baseline", "main", "high"}, {"hq", "ll", "ull"}, 0, 51});
    add({"amf_h264", QObject::tr("AMD AMF H.264"), "h264_amf", "h264", "amf", true, amfPresets(), "balanced",
         allRc, {"main", "high"}, {}, 0, 51});
    add({"qsv_h264", QObject::tr("Intel Quick Sync H.264"), "h264_qsv", "h264", "qsv", true, qsvPresets(), "faster",
         allRc, {"main", "high"}, {}, 1, 51});
    add({"x265", QObject::tr("x265 (logiciel, HEVC)"), "libx265", "hevc", "x265", false, x26xPresets(), "veryfast",
         allRc, {"main", "main10"}, {"grain", "animation", "zerolatency"}, 0, 51});
    add({"nvenc_hevc", QObject::tr("NVIDIA NVENC HEVC"), "hevc_nvenc", "hevc", "nvenc", true, nvencPresets(), "p5",
         allRc, {"main", "main10"}, {"hq", "ll", "ull"}, 0, 51});
    add({"amf_hevc", QObject::tr("AMD AMF HEVC"), "hevc_amf", "hevc", "amf", true, amfPresets(), "balanced",
         allRc, {"main"}, {}, 0, 51});
    add({"qsv_hevc", QObject::tr("Intel Quick Sync HEVC"), "hevc_qsv", "hevc", "qsv", true, qsvPresets(), "faster",
         allRc, {"main"}, {}, 1, 51});
    add({"svt_av1", QObject::tr("SVT-AV1 (logiciel, AV1)"), "libsvtav1", "av1", "svt", false, svtPresets(), "8",
         {"VBR", "CRF", "CQP"}, {}, {}, 1, 63});
    add({"nvenc_av1", QObject::tr("NVIDIA NVENC AV1 (RTX 40+)"), "av1_nvenc", "av1", "nvenc", true, nvencPresets(), "p5",
         allRc, {}, {"hq", "ll", "ull"}, 0, 255});
    add({"amf_av1", QObject::tr("AMD AMF AV1 (RX 7000+)"), "av1_amf", "av1", "amf", true, amfPresets(), "balanced",
         {"CBR", "VBR", "CQP"}, {}, {}, 0, 255});
    add({"qsv_av1", QObject::tr("Intel Quick Sync AV1 (Arc)"), "av1_qsv", "av1", "qsv", true, qsvPresets(), "faster",
         allRc, {}, {}, 1, 51});
    return l;
}

QMutex g_availMutex;
QSet<QString> g_available;
bool g_probed = false;

QString num(double v)
{
    return QString::number(v, 'g', 10);
}

// Découpe des options libres (« -a 1 -b "x y" ») en arguments.
QStringList splitOptions(const QString &text)
{
    return QProcess::splitCommand(text.trimmed());
}

} // namespace

// ---------------------------------------------------------------------------

const QList<EncoderInfo> &EncoderCatalog::all()
{
    static const QList<EncoderInfo> catalog = buildCatalog();
    return catalog;
}

const EncoderInfo *EncoderCatalog::find(const QString &id)
{
    for (const EncoderInfo &e : all())
        if (e.id == id)
            return &e;
    return nullptr;
}

QList<EncoderInfo> EncoderCatalog::forStreaming()
{
    QList<EncoderInfo> out;
    for (const EncoderInfo &e : all())
        if (e.streamable())
            out.append(e);
    return out;
}

bool EncoderCatalog::probed()
{
    QMutexLocker lock(&g_availMutex);
    return g_probed;
}

bool EncoderCatalog::isAvailable(const QString &id)
{
    QMutexLocker lock(&g_availMutex);
    if (!g_probed)
        return id == QLatin1String("x264"); // hypothèse prudente tant que rien n'est sondé
    return g_available.contains(id);
}

void EncoderCatalog::setAvailable(const QSet<QString> &ids)
{
    QMutexLocker lock(&g_availMutex);
    g_available = ids;
    g_probed = true;
}

QSet<QString> EncoderCatalog::parseEncoderList(const QByteArray &output)
{
    // Lignes du type « V....D libx264   libx264 H.264 / AVC… ».
    QSet<QString> names;
    static const QRegularExpression re(QStringLiteral("^\\s*V[A-Z.]{5}\\s+(\\S+)"));
    for (const QByteArray &line : output.split('\n')) {
        const auto m = re.match(QString::fromUtf8(line));
        if (m.hasMatch())
            names.insert(m.captured(1));
    }
    QSet<QString> ids;
    for (const EncoderInfo &e : all())
        if (names.contains(e.ffmpegName))
            ids.insert(e.id);
    return ids;
}

QSet<QString> EncoderCatalog::probe(const QString &ffmpeg)
{
    QSet<QString> ids;
    if (!ffmpeg.isEmpty()) {
        QProcess p;
        p.start(ffmpeg, {"-hide_banner", "-encoders"});
        if (p.waitForFinished(15000))
            ids = parseEncoderList(p.readAllStandardOutput());
        // Les encodeurs GPU sont compilés dans FFmpeg même sans carte : on vérifie par un essai.
        const QSet<QString> listed = ids;
        for (const QString &id : listed) {
            const EncoderInfo *e = find(id);
            if (!e || !e->hardware)
                continue;
            QProcess t;
            t.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                             "color=c=black:s=640x360:r=30", "-frames:v", "5", "-pix_fmt", "nv12",
                             "-c:v", e->ffmpegName, "-f", "null", "-"});
            if (!t.waitForFinished(15000) || t.exitStatus() != QProcess::NormalExit || t.exitCode() != 0) {
                t.kill();
                ids.remove(id);
            }
        }
    }
    setAvailable(ids);
    return ids;
}

// ---------------------------------------------------------------------------

QList<StreamService> streamServices()
{
    QList<StreamService> l;
    l.append({"twitch", "Twitch",
              {{QObject::tr("Automatique (recommandé)"), "rtmp://live.twitch.tv/app"}},
              "https://dashboard.twitch.tv/settings/stream",
              QObject::tr("Clé dans Tableau de bord ▸ Paramètres ▸ Stream. « Actualiser » charge les serveurs les plus proches."),
              false, 6000, 160});
    l.append({"youtube", "YouTube",
              {{QObject::tr("Principal (RTMPS, chiffré)"), "rtmps://a.rtmps.youtube.com:443/live2"},
               {QObject::tr("Principal (RTMP)"), "rtmp://a.rtmp.youtube.com/live2"},
               {QObject::tr("Secours (RTMP)"), "rtmp://b.rtmp.youtube.com/live2?backup=1"}},
              "https://studio.youtube.com/channel/UC/livestreaming",
              QObject::tr("Clé dans YouTube Studio ▸ Passer au direct ▸ Clé de diffusion."), false, 51000, 384});
    l.append({"kick", "Kick",
              {{QObject::tr("Global (RTMPS)"), "rtmps://fa723fc1b171.global-contribute.live-video.net/app"}},
              "https://kick.com/dashboard/settings/stream",
              QObject::tr("Copiez l'URL du flux et la clé depuis le tableau de bord Kick ; l'URL peut être remplacée."),
              true, 8000, 160});
    l.append({"facebook", "Facebook Live",
              {{QObject::tr("Par défaut (RTMPS)"), "rtmps://live-api-s.facebook.com:443/rtmp/"}},
              "https://www.facebook.com/live/producer",
              QObject::tr("Clé persistante dans Live Producer ▸ Configuration du logiciel de streaming."), false, 9000, 128});
    l.append({"trovo", "Trovo",
              {{QObject::tr("Par défaut"), "rtmp://livepush.trovo.live/live/"}},
              "https://studio.trovo.live/stream", QString(), false, 9000, 160});
    l.append({"tiktok", "TikTok Live",
              {},
              "https://livecenter.tiktok.com/producer",
              QObject::tr("TikTok fournit une URL de serveur et une clé à chaque direct (accès LIVE requis)."), true, 6000, 160});
    l.append({"custom", QObject::tr("Personnalisé (RTMP, RTMPS, SRT…)"),
              {},
              QString(),
              QObject::tr("Saisissez l'URL complète du serveur. Pour SRT, mettez les paramètres dans l'URL "
                          "(ex. srt://hote:9000?streamid=…) et laissez la clé vide."),
              true, 0, 0});
    return l;
}

const StreamService *findService(const QString &id)
{
    static const QList<StreamService> services = streamServices();
    for (const StreamService &s : services)
        if (s.id == id)
            return &s;
    return nullptr;
}

namespace {

QString composeUrl(const StreamDestination &stream, const QString &key)
{
    QString server = stream.server.trimmed();
    if (server.isEmpty()) {
        if (const StreamService *svc = findService(stream.service); svc && !svc->servers.isEmpty())
            server = svc->servers.first().url;
    }
    if (server.isEmpty())
        return {};
    QString url;
    if (server.contains(QLatin1String("{stream_key}")))
        url = QString(server).replace(QLatin1String("{stream_key}"), key);
    else if (key.isEmpty())
        url = server;
    else
        url = server.endsWith(QLatin1Char('/')) ? server + key : server + QLatin1Char('/') + key;

    if (stream.useAuth && !stream.username.isEmpty()) {
        QUrl u(url);
        if (u.isValid() && !u.host().isEmpty()) {
            u.setUserName(stream.username);
            u.setPassword(stream.password);
            url = u.toString(QUrl::FullyEncoded);
        }
    }
    return url;
}

bool isSrt(const QString &url)
{
    return url.startsWith(QLatin1String("srt://"), Qt::CaseInsensitive);
}

} // namespace

QString destinationUrl(const StreamDestination &d)
{
    return composeUrl(d, d.key.trimmed());
}

QString maskedDestinationUrl(const StreamDestination &d)
{
    StreamDestination s = d;
    s.password = s.password.isEmpty() ? QString() : QStringLiteral("****");
    const QString key = d.key.trimmed();
    return composeUrl(s, key.isEmpty() ? QString() : key.left(3) + QStringLiteral("••••••"));
}

QString streamUrl(const StreamSettings &stream)
{
    return destinationUrl(stream.primary());
}

QString maskedStreamUrl(const StreamSettings &stream)
{
    return maskedDestinationUrl(stream.primary());
}

QString checkDestination(const StreamDestination &d)
{
    const QString url = destinationUrl(d);
    if (url.isEmpty())
        return QObject::tr("%1 : aucun serveur de diffusion, renseignez-le dans Paramètres ▸ Diffusion.")
            .arg(d.displayName());
    const bool needsKey = !isSrt(url) && d.service != QLatin1String("custom");
    if (needsKey && d.key.trimmed().isEmpty() && !d.server.contains(QLatin1String("{stream_key}")))
        return QObject::tr("%1 : clé de flux manquante, collez-la dans Paramètres ▸ Diffusion.").arg(d.displayName());
    return {};
}

int parseTeeFailure(const QString &line, QString *reason)
{
    static const QRegularExpression re(QStringLiteral("Slave muxer #(\\d+) failed(?::\\s*(.*?))?(?:, continuing with|, aborting|\\.?\\s*$)"));
    const QRegularExpressionMatch m = re.match(line);
    if (!m.hasMatch())
        return -1;
    if (reason)
        *reason = m.captured(2).trimmed();
    return m.captured(1).toInt();
}

QString teeEscape(const QString &url)
{
    // Le muxer « tee » découpe sa liste avec av_get_token : « \ », « ' » et « | » doivent être échappés.
    QString out;
    out.reserve(url.size() + 8);
    for (const QChar c : url) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('\'') || c == QLatin1Char('|'))
            out += QLatin1Char('\\');
        out += c;
    }
    return out;
}

QList<StreamServer> parseTwitchIngests(const QByteArray &json)
{
    QList<StreamServer> out;
    const QJsonArray ingests = QJsonDocument::fromJson(json).object().value(QStringLiteral("ingests")).toArray();
    for (const QJsonValue &v : ingests) {
        const QJsonObject o = v.toObject();
        QString url = o.value(QStringLiteral("url_template")).toString();
        if (url.isEmpty())
            continue;
        // On garde le gabarit pour que la clé soit insérée au bon endroit.
        out.append({o.value(QStringLiteral("name")).toString(), url});
    }
    return out;
}

// ---------------------------------------------------------------------------

QString pixelFormatFor(const EncoderInfo &info, const VideoSettings &video)
{
    const bool want444 = video.colorFormat == QLatin1String("i444");
    if (info.family == QLatin1String("qsv") || info.family == QLatin1String("amf"))
        return QStringLiteral("nv12");
    if (info.family == QLatin1String("nvenc"))
        return want444 && info.codec != QLatin1String("av1") ? QStringLiteral("yuv444p") : QStringLiteral("nv12");
    if (info.family == QLatin1String("svt"))
        return QStringLiteral("yuv420p");
    if (want444)
        return QStringLiteral("yuv444p");
    return video.colorFormat == QLatin1String("nv12") && info.family == QLatin1String("x264") ? QStringLiteral("nv12")
                                                                                               : QStringLiteral("yuv420p");
}

QStringList colorTagArgs(const VideoSettings &video)
{
    const bool bt601 = video.colorSpace == QLatin1String("601");
    const QString matrix = bt601 ? QStringLiteral("smpte170m") : QStringLiteral("bt709");
    return {"-colorspace", matrix, "-color_primaries", matrix, "-color_trc", matrix,
            "-color_range", video.colorRange == QLatin1String("full") ? QStringLiteral("pc") : QStringLiteral("tv")};
}

QString videoFilter(const EncoderSettings &enc, const VideoSettings &video)
{
    const EncoderInfo *info = EncoderCatalog::find(enc.encoder);
    const EncoderInfo fallback = *EncoderCatalog::find(QStringLiteral("x264"));
    const QString pix = pixelFormatFor(info ? *info : fallback, video);
    const QSize out = video.output.isValid() ? video.output : video.base;
    // Dimensions paires (exigées par le 4:2:0).
    const int w = qMax(2, out.width() & ~1);
    const int h = qMax(2, out.height() & ~1);
    QString flags = video.scaleFilter;
    if (flags != QLatin1String("bilinear") && flags != QLatin1String("bicubic") && flags != QLatin1String("lanczos")
        && flags != QLatin1String("area"))
        flags = QStringLiteral("bicubic");
    const QString matrix = video.colorSpace == QLatin1String("601") ? QStringLiteral("bt601") : QStringLiteral("bt709");
    const QString range = video.colorRange == QLatin1String("full") ? QStringLiteral("pc") : QStringLiteral("tv");
    return QStringLiteral("scale=%1:%2:flags=%3:out_color_matrix=%4:out_range=%5,format=%6")
        .arg(w).arg(h).arg(flags, matrix, range, pix);
}

QStringList videoEncoderArgs(const EncoderSettings &enc, const VideoSettings &video, bool streaming)
{
    const EncoderInfo *info = EncoderCatalog::find(enc.encoder);
    if (!info)
        info = EncoderCatalog::find(QStringLiteral("x264"));
    QStringList a{"-c:v", info->ffmpegName};

    QString rc = enc.rateControl.toUpper();
    if (!info->rateControls.contains(rc))
        rc = info->rateControls.contains(QStringLiteral("CBR")) ? QStringLiteral("CBR") : info->rateControls.first();
    if (streaming && (rc == QLatin1String("CRF") || rc == QLatin1String("CQP")))
        rc = QStringLiteral("CBR"); // les plateformes attendent un débit maîtrisé

    const int b = qMax(100, enc.bitrateKbps);
    const int maxb = enc.maxBitrateKbps > 0 ? qMax(b, enc.maxBitrateKbps) : int(b * 1.5);
    const QString bk = QString::number(b) + QLatin1Char('k');
    const int q = qBound(info->qualityMin, enc.quality, info->qualityMax);
    const QString preset = enc.preset.isEmpty() ? info->defaultPreset : enc.preset;
    const QString &fam = info->family;

    // Intervalle d'images clés : en secondes × cadence.
    const int keySec = enc.keyframeSec > 0 ? enc.keyframeSec : (streaming ? 2 : 0);
    const int gop = keySec > 0 ? qMax(1, int(std::lround(keySec * video.fps()))) : 0;

    auto bitrateBlock = [&](bool cbr) {
        if (cbr)
            a << "-b:v" << bk << "-minrate" << bk << "-maxrate" << bk << "-bufsize" << QString::number(b * 2) + "k";
        else
            a << "-b:v" << bk << "-maxrate" << QString::number(maxb) + "k" << "-bufsize" << QString::number(maxb * 2) + "k";
    };

    if (fam == QLatin1String("x264") || fam == QLatin1String("x265")) {
        a << "-preset" << preset;
        if (!enc.tune.isEmpty())
            a << "-tune" << enc.tune;
        if (!enc.profile.isEmpty() && info->profiles.contains(enc.profile)) {
            // 4:4:4 exige le profil « high444 » (x264) / « main444-8 » (x265).
            if (video.colorFormat == QLatin1String("i444"))
                a << "-profile:v" << (fam == QLatin1String("x264") ? QStringLiteral("high444") : QStringLiteral("main444-8"));
            else
                a << "-profile:v" << enc.profile;
        }
        if (rc == QLatin1String("CBR")) {
            bitrateBlock(true);
            if (fam == QLatin1String("x264"))
                a << "-x264-params" << "nal-hrd=cbr";
        } else if (rc == QLatin1String("VBR")) {
            bitrateBlock(false);
        } else if (rc == QLatin1String("CRF")) {
            a << "-crf" << QString::number(q);
        } else {
            if (fam == QLatin1String("x264"))
                a << "-qp" << QString::number(q);
            else
                a << "-x265-params" << QStringLiteral("qp=%1").arg(q);
        }
        a << "-bf" << QString::number(qBound(0, enc.bframes, 16));
        if (fam == QLatin1String("x264") && !enc.psychoVisual)
            a << "-psy" << "0";
    } else if (fam == QLatin1String("nvenc")) {
        a << "-preset" << preset;
        if (!enc.tune.isEmpty())
            a << "-tune" << enc.tune;
        else
            a << "-tune" << (streaming ? QStringLiteral("ll") : QStringLiteral("hq"));
        if (!enc.profile.isEmpty() && info->profiles.contains(enc.profile))
            a << "-profile:v" << enc.profile;
        if (rc == QLatin1String("CBR")) {
            a << "-rc" << "cbr";
            bitrateBlock(true);
        } else if (rc == QLatin1String("VBR")) {
            a << "-rc" << "vbr";
            bitrateBlock(false);
        } else if (rc == QLatin1String("CRF")) {
            a << "-rc" << "vbr" << "-cq" << QString::number(q) << "-b:v" << "0";
        } else {
            a << "-rc" << "constqp" << "-qp" << QString::number(q);
        }
        if (enc.psychoVisual) {
            a << "-spatial-aq" << "1";
            if (info->codec != QLatin1String("av1"))
                a << "-temporal-aq" << "1";
        }
        a << "-bf" << QString::number(qBound(0, enc.bframes, 4));
    } else if (fam == QLatin1String("amf")) {
        a << "-quality" << preset;
        if (!enc.profile.isEmpty() && info->profiles.contains(enc.profile))
            a << "-profile:v" << enc.profile;
        if (rc == QLatin1String("CBR")) {
            a << "-rc" << "cbr";
            bitrateBlock(true);
        } else if (rc == QLatin1String("VBR")) {
            a << "-rc" << "vbr_peak";
            bitrateBlock(false);
        } else if (rc == QLatin1String("CRF") && info->codec != QLatin1String("av1")) {
            a << "-rc" << "qvbr" << "-qvbr_quality_level" << QString::number(q) << "-b:v" << bk;
        } else {
            a << "-rc" << "cqp" << "-qp_i" << QString::number(q) << "-qp_p" << QString::number(q);
            if (info->codec == QLatin1String("h264"))
                a << "-qp_b" << QString::number(q);
        }
        if (info->codec == QLatin1String("h264"))
            a << "-bf" << QString::number(qBound(0, enc.bframes, 3));
    } else if (fam == QLatin1String("qsv")) {
        a << "-preset" << preset;
        if (!enc.profile.isEmpty() && info->profiles.contains(enc.profile))
            a << "-profile:v" << enc.profile;
        if (rc == QLatin1String("CBR")) {
            bitrateBlock(true);
        } else if (rc == QLatin1String("VBR")) {
            bitrateBlock(false);
        } else {
            a << "-global_quality" << QString::number(q);
        }
        a << "-bf" << QString::number(qBound(0, enc.bframes, 4));
    } else if (fam == QLatin1String("svt")) {
        a << "-preset" << preset;
        if (rc == QLatin1String("VBR") || rc == QLatin1String("CBR")) {
            a << "-b:v" << bk;
        } else if (rc == QLatin1String("CRF")) {
            a << "-crf" << QString::number(q);
        } else {
            a << "-qp" << QString::number(q);
        }
    }

    if (gop > 0) {
        a << "-g" << QString::number(gop);
        if (fam == QLatin1String("x264") || fam == QLatin1String("x265"))
            a << "-keyint_min" << QString::number(gop);
    }
    a << colorTagArgs(video);
    if (!enc.customOptions.trimmed().isEmpty())
        a << splitOptions(enc.customOptions);
    return a;
}

QStringList inputArgs(const StudioSettings &s, const QString &audioInputUrl, int trackCount)
{
    const QSize base = s.video.base;
    QStringList a{"-hide_banner", "-loglevel", "warning", "-y",
                  "-progress", "pipe:1", "-stats_period", "0.5",
                  "-f", "rawvideo", "-pix_fmt", "bgra",
                  "-s", QStringLiteral("%1x%2").arg(base.width()).arg(base.height()),
                  "-framerate", QStringLiteral("%1/%2").arg(s.video.fpsNum).arg(s.video.fpsDen),
                  "-thread_queue_size", "512", "-i", "pipe:0"};
    for (int i = 0; i < trackCount; ++i)
        a << "-f" << "f32le" << "-ar" << QString::number(s.audio.sampleRate)
          << "-ac" << QString::number(s.audio.channels) << "-thread_queue_size" << "1024" << "-i" << audioInputUrl;
    return a;
}

namespace {

void mapStreams(QStringList &a, int trackCount)
{
    a << "-map" << "0:v";
    for (int i = 0; i < trackCount; ++i)
        a << "-map" << QStringLiteral("%1:a").arg(i + 1);
}

void audioCodecArgs(QStringList &a, const QString &codec, int bitrate, const StudioSettings &s, const QString &format)
{
    if (codec == QLatin1String("opus")) {
        a << "-c:a" << "libopus" << "-b:a" << QString::number(bitrate) + "k";
        // Opus fonctionne en 48 kHz.
        a << "-ar" << "48000";
        return;
    }
    if (codec == QLatin1String("flac")) {
        a << "-c:a" << "flac";
    } else if (codec == QLatin1String("pcm")) {
        a << "-c:a" << (format == QLatin1String("mov") ? QStringLiteral("pcm_s24le") : QStringLiteral("pcm_s24le"));
    } else {
        a << "-c:a" << "aac" << "-b:a" << QString::number(bitrate) + "k";
    }
    a << "-ar" << QString::number(s.audio.sampleRate);
}

} // namespace

QString recordingExtension(const QString &format)
{
    if (format == QLatin1String("mp4") || format == QLatin1String("fmp4"))
        return QStringLiteral("mp4");
    if (format == QLatin1String("mov"))
        return QStringLiteral("mov");
    if (format == QLatin1String("flv"))
        return QStringLiteral("flv");
    if (format == QLatin1String("ts"))
        return QStringLiteral("ts");
    return QStringLiteral("mkv");
}

QString recordingPath(const StudioSettings &s, const QDateTime &when)
{
    const QDir dir(s.record.folder);
    const QString base = formatFilename(s.record.filenamePattern, when);
    const QString ext = recordingExtension(s.record.format);
    QString path = dir.filePath(base + QLatin1Char('.') + ext);
    for (int i = 2; QFileInfo::exists(path) && i < 1000; ++i)
        path = dir.filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(i).arg(ext));
    return path;
}

OutputPlan planStream(const StudioSettings &s, const QString &audioInputUrl)
{
    OutputPlan p;
    p.kind = OutputKind::Stream;
    const QList<StreamDestination> dests = s.stream.activeDestinations();
    if (dests.isEmpty()) {
        p.error = QObject::tr("Aucune destination de diffusion activée : cochez-en au moins une dans "
                              "Paramètres ▸ Diffusion.");
        return p;
    }
    for (const StreamDestination &d : dests) {
        const QString err = checkDestination(d);
        if (!err.isEmpty()) {
            // Une seule destination (cas habituel) : message sans préfixe, comme avant.
            p.error = dests.size() == 1 && s.stream.primaryEnabled
                ? (destinationUrl(d).isEmpty()
                       ? QObject::tr("Aucun serveur de diffusion : renseignez-le dans Paramètres ▸ Diffusion.")
                       : QObject::tr("Clé de flux manquante : collez-la dans Paramètres ▸ Diffusion."))
                : err;
            return p;
        }
        p.destinations.append({d.displayName(), destinationUrl(d), maskedDestinationUrl(d)});
    }
    const EncoderInfo *info = EncoderCatalog::find(s.stream.video.encoder);
    if (!info || !info->streamable()) {
        p.error = QObject::tr("L'encodeur choisi ne convient pas à la diffusion (H.264 requis).");
        return p;
    }
    QStringList targets, shown;
    for (const PlannedDestination &d : p.destinations) {
        targets << d.url;
        shown << d.displayUrl;
    }
    p.target = targets.join(QLatin1String(" | "));
    p.displayTarget = shown.join(QLatin1String(" | "));

    p.tracks = {qBound(1, s.stream.audioTrack, kAudioTracks)};
    p.args = inputArgs(s, audioInputUrl, 1);
    mapStreams(p.args, 1);
    p.args << "-vf" << videoFilter(s.stream.video, s.video);
    p.args << videoEncoderArgs(s.stream.video, s.video, true);
    p.args << "-c:a" << "aac" << "-b:a" << QString::number(qBound(64, s.stream.audioBitrate, 512)) + "k"
           << "-ar" << QString::number(s.audio.sampleRate) << "-ac" << QString::number(s.audio.channels);

    if (p.destinations.size() == 1) {
        const QString url = p.destinations.first().url;
        if (isSrt(url)) {
            p.args << "-f" << "mpegts" << url;
        } else {
            p.args << "-flvflags" << "no_duration_filesize";
            if (s.advanced.lowLatencyTcp && url.startsWith(QLatin1String("rtmp://"), Qt::CaseInsensitive))
                p.args << "-tcp_nodelay" << "1";
            p.args << "-f" << "flv" << url;
        }
        return p;
    }

    // Multi-diffusion : un seul encodage, recopié vers chaque plateforme par le muxer « tee ».
    // onfail=ignore : une plateforme qui décroche n'interrompt pas les autres.
    QStringList slaves;
    for (const PlannedDestination &d : p.destinations) {
        const QString opts = isSrt(d.url) ? QStringLiteral("f=mpegts:onfail=ignore")
                                          : QStringLiteral("f=flv:flvflags=no_duration_filesize:onfail=ignore");
        slaves << QStringLiteral("[%1]%2").arg(opts, teeEscape(d.url));
    }
    // FLV dans « tee » : les en-têtes de codec doivent être globaux (sinon pas d'en-tête AVC/AAC).
    p.args << "-flags" << "+global_header" << "-f" << "tee" << slaves.join(QLatin1Char('|'));
    return p;
}

OutputPlan planRecord(const StudioSettings &s, const QString &audioInputUrl, const QString &file)
{
    OutputPlan p;
    p.kind = OutputKind::Record;
    p.target = file;
    p.displayTarget = file;
    for (int t = 1; t <= kAudioTracks; ++t)
        if (s.record.tracksMask & (1 << (t - 1)))
            p.tracks.append(t);
    if (p.tracks.isEmpty())
        p.tracks = {1};
    QString format = s.record.format;
    // Les formats sans multipiste ne gardent que la première piste.
    if (format == QLatin1String("flv"))
        p.tracks = {p.tracks.first()};
    const EncoderSettings &enc = s.recordEncoder();
    const EncoderInfo *info = EncoderCatalog::find(enc.encoder);
    if (!info) {
        p.error = QObject::tr("Encodeur d'enregistrement inconnu.");
        return p;
    }
    if (format == QLatin1String("flv") && !info->streamable()) {
        p.error = QObject::tr("Le format FLV n'accepte que le H.264 : choisissez MKV ou MP4.");
        return p;
    }
    QString audio = s.record.audioEncoder;
    if ((format == QLatin1String("mp4") || format == QLatin1String("fmp4") || format == QLatin1String("flv")
         || format == QLatin1String("ts"))
        && (audio == QLatin1String("pcm") || audio == QLatin1String("flac")))
        audio = QStringLiteral("aac");
    if (format == QLatin1String("flv") || format == QLatin1String("mov"))
        if (audio == QLatin1String("opus"))
            audio = QStringLiteral("aac");

    p.args = inputArgs(s, audioInputUrl, p.tracks.size());
    mapStreams(p.args, p.tracks.size());
    p.args << "-vf" << videoFilter(enc, s.video);
    p.args << videoEncoderArgs(enc, s.video, false);
    audioCodecArgs(p.args, audio, qBound(32, s.record.audioBitrate, 1024), s, format);
    p.args << "-ac" << QString::number(s.audio.channels);
    for (int i = 0; i < p.tracks.size(); ++i)
        p.args << QStringLiteral("-metadata:s:a:%1").arg(i) << QStringLiteral("title=Piste %1").arg(p.tracks.at(i));

    if (format == QLatin1String("mp4"))
        p.args << "-movflags" << "+faststart" << "-f" << "mp4";
    else if (format == QLatin1String("fmp4"))
        p.args << "-movflags" << "+frag_keyframe+empty_moov+default_base_moof" << "-f" << "mp4";
    else if (format == QLatin1String("mov"))
        p.args << "-f" << "mov";
    else if (format == QLatin1String("flv"))
        p.args << "-f" << "flv";
    else if (format == QLatin1String("ts"))
        p.args << "-f" << "mpegts";
    else
        p.args << "-f" << "matroska";
    p.args << file;
    return p;
}

OutputPlan planReplay(const StudioSettings &s, const QString &audioInputUrl, const QString &folder)
{
    OutputPlan p;
    p.kind = OutputKind::Replay;
    p.target = folder;
    p.displayTarget = folder;
    p.tracks = {1};
    const EncoderSettings &enc = s.recordEncoder();
    const EncoderInfo *info = EncoderCatalog::find(enc.encoder);
    if (!info) {
        p.error = QObject::tr("Encodeur d'enregistrement inconnu.");
        return p;
    }
    // Segments de 2 s en MPEG-TS, réécrits en boucle : seule la fin de la session est conservée.
    const int segments = qMax(3, s.record.replaySeconds / 2 + 2);
    EncoderSettings e = enc;
    if (e.keyframeSec <= 0 || e.keyframeSec > 2)
        e.keyframeSec = 1;
    p.args = inputArgs(s, audioInputUrl, 1);
    mapStreams(p.args, 1);
    p.args << "-vf" << videoFilter(e, s.video);
    p.args << videoEncoderArgs(e, s.video, false);
    p.args << "-c:a" << "aac" << "-b:a" << QString::number(qBound(64, s.record.audioBitrate, 512)) + "k"
           << "-ar" << QString::number(s.audio.sampleRate) << "-ac" << QString::number(s.audio.channels);
    p.args << "-f" << "segment" << "-segment_time" << "2" << "-segment_format" << "mpegts"
           << "-segment_wrap" << QString::number(segments) << "-reset_timestamps" << "0"
           << QDir(folder).filePath(QStringLiteral("replay_%03d.ts"));
    return p;
}

QStringList concatArgs(const QStringList &segments, const QString &output)
{
    QStringList a{"-hide_banner", "-loglevel", "error", "-y", "-i",
                  QStringLiteral("concat:") + segments.join(QLatin1Char('|')), "-map", "0", "-c", "copy"};
    if (output.endsWith(QLatin1String(".mp4"), Qt::CaseInsensitive))
        a << "-movflags" << "+faststart" << "-bsf:a" << "aac_adtstoasc";
    a << output;
    return a;
}

QStringList remuxArgs(const QString &input, const QString &output)
{
    return {"-hide_banner", "-loglevel", "error", "-y", "-i", input, "-map", "0", "-c", "copy",
            "-movflags", "+faststart", output};
}

bool parseProgressLine(const QByteArray &rawLine, OutputStats &stats)
{
    const QByteArray line = rawLine.trimmed();
    const int eq = line.indexOf('=');
    if (eq <= 0)
        return false;
    const QByteArray key = line.left(eq).trimmed();
    const QByteArray value = line.mid(eq + 1).trimmed();
    if (key == "frame")
        stats.frames = value.toLongLong();
    else if (key == "fps")
        stats.fps = value.toDouble();
    else if (key == "bitrate") {
        // « 6000.3kbits/s » ou « N/A »
        QByteArray v = value;
        v.replace("kbits/s", "");
        bool ok = false;
        const double d = v.toDouble(&ok);
        if (ok)
            stats.bitrateKbps = d;
    } else if (key == "total_size") {
        bool ok = false;
        const qint64 n = value.toLongLong(&ok);
        if (ok)
            stats.totalBytes = n;
    } else if (key == "out_time_us" || key == "out_time_ms") {
        bool ok = false;
        const qint64 n = value.toLongLong(&ok);
        if (ok)
            stats.outTimeSec = n / 1e6; // out_time_ms est aussi en microsecondes (bug historique de FFmpeg)
    } else if (key == "dup_frames")
        stats.dupFrames = value.toLongLong();
    else if (key == "drop_frames")
        stats.dropFrames = value.toLongLong();
    else if (key == "speed") {
        QByteArray v = value;
        v.replace("x", "");
        stats.speed = v.toDouble();
    } else if (key == "progress")
        return true;
    return false;
}

} // namespace mt::studio
