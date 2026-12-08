#include "tools/downloader/YtDlp.h"

#include "core/Download.h"
#include "core/FFmpeg.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>

#include <algorithm>

namespace mt::ytdlp {

QString binaryName()
{
#ifdef Q_OS_WIN
    return QStringLiteral("yt-dlp.exe");
#else
    return QStringLiteral("yt-dlp");
#endif
}

QUrl downloadUrl()
{
    const QString base = QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/");
#if defined(Q_OS_WIN)
    return QUrl(base + QStringLiteral("yt-dlp.exe"));
#elif defined(Q_OS_MACOS)
    return QUrl(base + QStringLiteral("yt-dlp_macos"));
#else
    if (QSysInfo::currentCpuArchitecture().startsWith(QLatin1String("arm64")))
        return QUrl(base + QStringLiteral("yt-dlp_linux_aarch64"));
    return QUrl(base + QStringLiteral("yt-dlp_linux"));
#endif
}

QString installedPath()
{
    return QDir(toolsDirectory()).filePath(binaryName());
}

QString customPath()
{
    return QSettings().value(QStringLiteral("downloader/ytdlpPath")).toString();
}

void setCustomPath(const QString &path)
{
    if (path.trimmed().isEmpty())
        QSettings().remove(QStringLiteral("downloader/ytdlpPath"));
    else
        QSettings().setValue(QStringLiteral("downloader/ytdlpPath"), QDir::fromNativeSeparators(path.trimmed()));
}

QString executable()
{
    const QString custom = customPath();
    if (!custom.isEmpty() && QFileInfo(custom).isExecutable())
        return custom;
    const QString own = installedPath();
    if (QFileInfo(own).isExecutable())
        return own;
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(binaryName());
    if (QFileInfo(beside).isExecutable())
        return beside;
    return QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
}

QStringList environment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    return env.toStringList();
}

QStringList downloadArguments(const Options &o, const QString &url)
{
    QStringList a;
    a << QStringLiteral("--newline") << QStringLiteral("--no-colors") << QStringLiteral("--progress")
      << QStringLiteral("--no-mtime") << QStringLiteral("--windows-filenames")
      << QStringLiteral("--encoding") << QStringLiteral("utf-8");
    a << QStringLiteral("--progress-template")
      << QStringLiteral("download:[mt]%(progress.downloaded_bytes)s|%(progress.total_bytes)s|"
                        "%(progress.total_bytes_estimate)s|%(progress.speed)s|%(progress.eta)s");
    a << QStringLiteral("--print") << QStringLiteral("before_dl:[mt-title]%(title)s");
    a << QStringLiteral("--print") << QStringLiteral("after_move:[mt-file]%(filepath)s");
    a << (o.playlist ? QStringLiteral("--yes-playlist") : QStringLiteral("--no-playlist"));
    if (!o.ffmpegLocation.isEmpty())
        a << QStringLiteral("--ffmpeg-location") << o.ffmpegLocation;
    if (!o.cookiesBrowser.isEmpty())
        a << QStringLiteral("--cookies-from-browser") << o.cookiesBrowser;
    if (!o.outputDir.isEmpty())
        a << QStringLiteral("-P") << o.outputDir;
    a << QStringLiteral("-o")
      << (o.playlist ? QStringLiteral("%(playlist_title|Playlist).80B/%(playlist_index|0)03d - %(title).150B.%(ext)s")
                     : QStringLiteral("%(title).150B [%(id)s].%(ext)s"));

    if (o.kind == Kind::Video) {
        QStringList sort;
        const QString res = o.maxHeight > 0 ? QStringLiteral("res:%1").arg(o.maxHeight) : QStringLiteral("res");
        if (o.preferH264)
            sort << QStringLiteral("vcodec:h264") << res << QStringLiteral("acodec:aac");
        else
            sort << res << QStringLiteral("vcodec:h264") << QStringLiteral("acodec:aac");
        a << QStringLiteral("-f") << QStringLiteral("bv*+ba/b");
        a << QStringLiteral("-S") << sort.join(',');
        a << QStringLiteral("--merge-output-format") << QStringLiteral("mp4");
        a << QStringLiteral("--remux-video") << QStringLiteral("mp4");
        a << QStringLiteral("--embed-chapters");
        if (o.subtitles) {
            a << QStringLiteral("--write-subs") << QStringLiteral("--sub-langs") << o.subtitleLanguages
              << QStringLiteral("--embed-subs");
        }
    } else {
        const QString fmt = o.audioFormat.isEmpty() ? QStringLiteral("mp3") : o.audioFormat;
        a << QStringLiteral("-f") << QStringLiteral("ba/b") << QStringLiteral("-x")
          << QStringLiteral("--audio-format") << fmt;
        const bool lossless = fmt == QLatin1String("flac") || fmt == QLatin1String("wav");
        if (!lossless)
            a << QStringLiteral("--audio-quality")
              << (o.audioKbps > 0 ? QStringLiteral("%1K").arg(o.audioKbps) : QStringLiteral("0"));
    }
    if (o.embedMetadata)
        a << QStringLiteral("--embed-metadata");
    const bool thumbOk = o.kind == Kind::Video || o.audioFormat != QLatin1String("wav");
    if (o.embedThumbnail && thumbOk)
        a << QStringLiteral("--embed-thumbnail") << QStringLiteral("--convert-thumbnails") << QStringLiteral("jpg");
    a << QStringLiteral("--") << url;
    return a;
}

QStringList infoArguments(const QString &url, bool playlist)
{
    return {QStringLiteral("-J"), QStringLiteral("--flat-playlist"), QStringLiteral("--no-warnings"),
            QStringLiteral("--encoding"), QStringLiteral("utf-8"),
            playlist ? QStringLiteral("--yes-playlist") : QStringLiteral("--no-playlist"),
            QStringLiteral("--"), url};
}

QStringList splitUrls(const QString &text)
{
    QStringList out;
    const QStringList parts = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (QString p : parts) {
        p = p.trimmed();
        if (!p.contains(QLatin1String("://")) && p.contains('.') && !p.startsWith('-'))
            p.prepend(QStringLiteral("https://"));
        const QUrl u(p);
        if (u.isValid() && (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"))
            && !u.host().isEmpty() && !out.contains(p))
            out << p;
    }
    return out;
}

namespace {

double number(const QString &s, bool *ok)
{
    const QString t = s.trimmed();
    if (t.isEmpty() || t == QLatin1String("NA") || t == QLatin1String("None")) {
        *ok = false;
        return 0;
    }
    return t.toDouble(ok);
}

} // namespace

Progress parseProgressLine(const QString &line)
{
    Progress p;
    const int at = line.indexOf(QLatin1String("[mt]"));
    if (at < 0)
        return p;
    const QStringList f = line.mid(at + 4).split('|');
    if (f.size() < 5)
        return p;
    bool ok = false;
    const double done = number(f[0], &ok);
    if (!ok)
        return p;
    p.valid = true;
    p.downloaded = qint64(done);
    bool okTotal = false;
    double total = number(f[1], &okTotal);
    if (!okTotal || total <= 0)
        total = number(f[2], &okTotal);
    p.total = okTotal && total > 0 ? qint64(total) : 0;
    bool okSpeed = false;
    p.speed = number(f[3], &okSpeed);
    if (!okSpeed)
        p.speed = 0;
    bool okEta = false;
    const double eta = number(f[4], &okEta);
    p.eta = okEta ? eta : -1;
    return p;
}

QString parseTag(const QString &line, const QString &tag)
{
    const QString marker = '[' + tag + ']';
    const int at = line.indexOf(marker);
    if (at < 0)
        return {};
    return line.mid(at + marker.size()).trimmed();
}

Info parseInfo(const QByteArray &json)
{
    Info info;
    // yt-dlp peut écrire des avertissements avant le JSON.
    const int start = json.indexOf('{');
    if (start < 0)
        return info;
    const QJsonDocument doc = QJsonDocument::fromJson(json.mid(start));
    if (!doc.isObject())
        return info;
    const QJsonObject o = doc.object();
    info.valid = true;
    info.id = o.value(QLatin1String("id")).toString();
    info.title = o.value(QLatin1String("title")).toString();
    info.uploader = o.value(QLatin1String("uploader")).toString();
    if (info.uploader.isEmpty())
        info.uploader = o.value(QLatin1String("channel")).toString();
    info.extractor = o.value(QLatin1String("extractor_key")).toString();
    info.duration = o.value(QLatin1String("duration")).toDouble();
    info.thumbnail = o.value(QLatin1String("thumbnail")).toString();
    if (info.thumbnail.isEmpty()) {
        const QJsonArray thumbs = o.value(QLatin1String("thumbnails")).toArray();
        if (!thumbs.isEmpty())
            info.thumbnail = thumbs.last().toObject().value(QLatin1String("url")).toString();
    }
    info.playlist = o.value(QLatin1String("_type")).toString() == QLatin1String("playlist");
    if (info.playlist) {
        info.entries = o.value(QLatin1String("entries")).toArray().size();
        if (info.thumbnail.isEmpty()) {
            const QJsonArray entries = o.value(QLatin1String("entries")).toArray();
            if (!entries.isEmpty()) {
                const QJsonArray thumbs = entries.first().toObject().value(QLatin1String("thumbnails")).toArray();
                if (!thumbs.isEmpty())
                    info.thumbnail = thumbs.last().toObject().value(QLatin1String("url")).toString();
            }
        }
    }
    for (const QJsonValue &v : o.value(QLatin1String("formats")).toArray()) {
        const QJsonObject f = v.toObject();
        const QString vcodec = f.value(QLatin1String("vcodec")).toString();
        const int h = f.value(QLatin1String("height")).toInt();
        if (h > 0 && vcodec != QLatin1String("none") && !info.heights.contains(h))
            info.heights << h;
        if (vcodec == QLatin1String("none") && f.value(QLatin1String("acodec")).toString() != QLatin1String("none"))
            info.hasAudioOnly = true;
    }
    if (info.heights.isEmpty() && o.value(QLatin1String("height")).toInt() > 0)
        info.heights << o.value(QLatin1String("height")).toInt();
    std::sort(info.heights.begin(), info.heights.end(), std::greater<int>());
    return info;
}

QString friendlyError(const QString &stderrText)
{
    QString err;
    const QStringList lines = stderrText.split('\n', Qt::SkipEmptyParts);
    for (const QString &l : lines)
        if (l.startsWith(QLatin1String("ERROR:")))
            err = l.mid(6).trimmed();
    if (err.isEmpty() && !lines.isEmpty())
        err = lines.last().trimmed();
    const QString low = err.toLower();
    if (low.contains(QLatin1String("unsupported url")))
        return QObject::tr("Ce lien n'est pas pris en charge (site inconnu ou page sans vidéo).");
    if (low.contains(QLatin1String("sign in to confirm")) || low.contains(QLatin1String("confirm you")))
        return QObject::tr("Le site demande une connexion. Choisissez votre navigateur dans « Cookies » "
                           "(en étant connecté au site dans ce navigateur), puis réessayez.");
    if (low.contains(QLatin1String("private video")) || low.contains(QLatin1String("members-only")))
        return QObject::tr("Cette vidéo est privée ou réservée à des membres.");
    if (low.contains(QLatin1String("video unavailable")) || low.contains(QLatin1String("not available")))
        return QObject::tr("Vidéo indisponible (supprimée, privée ou bloquée dans votre pays).");
    if (low.contains(QLatin1String("http error 403")) || low.contains(QLatin1String("http error 429")))
        return QObject::tr("Le site a refusé le téléchargement. Mettez à jour yt-dlp puis réessayez.");
    if (low.contains(QLatin1String("ffmpeg")) && low.contains(QLatin1String("not found")))
        return QObject::tr("FFmpeg est introuvable : indiquez son dossier dans les Paramètres.");
    if (low.contains(QLatin1String("unable to download webpage")) || low.contains(QLatin1String("getaddrinfo"))
        || low.contains(QLatin1String("timed out")))
        return QObject::tr("Impossible de joindre le site. Vérifiez votre connexion Internet.");
    if (err.isEmpty())
        return QObject::tr("yt-dlp s'est arrêté sans message.");
    return err;
}

} // namespace mt::ytdlp
