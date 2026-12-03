#include "tools/audio/AudioIO.h"

#include "core/FFmpeg.h"
#include "core/MediaInfo.h"

#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QSaveFile>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mt::audio::io {

QVector<Format> formats()
{
    return {
        {QStringLiteral("wav16"), QObject::tr("WAV 16 bits (sans perte, qualité CD)"), QStringLiteral("wav"), false, false, {}, 0},
        {QStringLiteral("wav24"), QObject::tr("WAV 24 bits (sans perte, studio)"), QStringLiteral("wav"), false, false, {}, 0},
        {QStringLiteral("wav32f"), QObject::tr("WAV 32 bits flottants (sans perte, sans écrêtage)"), QStringLiteral("wav"), false, false, {}, 0},
        {QStringLiteral("flac"), QObject::tr("FLAC (sans perte, compressé)"), QStringLiteral("flac"), false, false, {}, 0},
        {QStringLiteral("aiff"), QObject::tr("AIFF 16 bits (sans perte, Apple)"), QStringLiteral("aiff"), false, false, {}, 0},
        {QStringLiteral("mp3"), QObject::tr("MP3 (compatible partout)"), QStringLiteral("mp3"), true, true, {96, 128, 160, 192, 256, 320}, 192},
        {QStringLiteral("ogg"), QObject::tr("Ogg Vorbis"), QStringLiteral("ogg"), true, true, {96, 128, 160, 192, 256, 320}, 192},
        {QStringLiteral("opus"), QObject::tr("Opus (le plus efficace, voix et musique)"), QStringLiteral("opus"), true, true, {48, 64, 96, 128, 160, 192, 256}, 128},
        {QStringLiteral("m4a"), QObject::tr("M4A / AAC (Apple, YouTube)"), QStringLiteral("m4a"), true, true, {96, 128, 160, 192, 256, 320}, 192},
    };
}

const Format *format(const QString &id)
{
    static const QVector<Format> all = formats();
    for (const Format &f : all)
        if (f.id == id)
            return &f;
    return nullptr;
}

QStringList encodeArguments(const ExportOptions &o, int inputRate, int inputChannels, const QString &output)
{
    const Format *f = format(o.format);
    QStringList a{"-hide_banner", "-loglevel", "error", "-y",
                  "-f", "f32le", "-ar", QString::number(inputRate), "-ac", QString::number(inputChannels),
                  "-i", "pipe:0", "-vn"};
    int rate = o.sampleRate > 0 ? o.sampleRate : inputRate;
    if (o.format == QLatin1String("opus") && rate != 48000 && rate != 24000 && rate != 16000 && rate != 12000 && rate != 8000)
        rate = 48000; // Opus n'accepte que ces fréquences
    if (rate != inputRate)
        a << "-ar" << QString::number(rate);
    if (o.channels > 0 && o.channels != inputChannels)
        a << "-ac" << QString::number(o.channels);
    const QString kbps = QString::number(o.bitrateKbps > 0 ? o.bitrateKbps : (f ? f->defaultBitrate : 192)) + 'k';
    if (o.format == QLatin1String("wav16"))
        a << "-c:a" << "pcm_s16le";
    else if (o.format == QLatin1String("wav24"))
        a << "-c:a" << "pcm_s24le";
    else if (o.format == QLatin1String("wav32f"))
        a << "-c:a" << "pcm_f32le";
    else if (o.format == QLatin1String("aiff"))
        a << "-c:a" << "pcm_s16be";
    else if (o.format == QLatin1String("flac"))
        a << "-c:a" << "flac" << "-compression_level" << "8";
    else if (o.format == QLatin1String("mp3"))
        a << "-c:a" << "libmp3lame" << "-b:a" << kbps << "-id3v2_version" << "3";
    else if (o.format == QLatin1String("ogg"))
        a << "-c:a" << "libvorbis" << "-b:a" << kbps;
    else if (o.format == QLatin1String("opus"))
        a << "-c:a" << "libopus" << "-b:a" << kbps;
    else if (o.format == QLatin1String("m4a"))
        a << "-c:a" << "aac" << "-b:a" << kbps << "-movflags" << "+faststart";
    const std::pair<const char *, QString> tags[] = {{"title", o.title}, {"artist", o.artist}, {"album", o.album},
                                                     {"date", o.year}, {"genre", o.genre}, {"comment", o.comment},
                                                     {"track", o.track}};
    for (const auto &[key, value] : tags)
        if (!value.trimmed().isEmpty())
            a << "-metadata" << QStringLiteral("%1=%2").arg(QLatin1String(key), value.trimmed());
    a << output;
    return a;
}

QStringList decodeArguments(const QString &input, int rate, int channels)
{
    return {"-hide_banner", "-loglevel", "error", "-nostdin",
            "-i", input, "-vn", "-map", "0:a:0",
            "-f", "f32le", "-acodec", "pcm_f32le",
            "-ac", QString::number(channels), "-ar", QString::number(rate), "pipe:1"};
}

namespace {

QByteArray interleave(const Buffer &b, qint64 from, qint64 count)
{
    const int nch = b.channels();
    QByteArray out(int(count * nch * qint64(sizeof(float))), Qt::Uninitialized);
    auto *dst = reinterpret_cast<float *>(out.data());
    for (qint64 i = 0; i < count; ++i)
        for (int c = 0; c < nch; ++c)
            *dst++ = b.ch[size_t(c)][size_t(from + i)];
    return out;
}

} // namespace

bool exportFile(const Buffer &input, const ExportOptions &o, const QString &path, QString *error, const Progress &progress)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (input.channels() == 0)
        return fail(QObject::tr("Rien à exporter."));
    const QString ffmpegExe = ffmpeg::ffmpegPath();
    if (ffmpegExe.isEmpty()) {
        // Sans FFmpeg, on sait encore écrire du WAV.
        if (!o.format.startsWith(QLatin1String("wav")))
            return fail(QObject::tr("FFmpeg est introuvable : seul l'export WAV est possible. Indiquez son dossier dans les Paramètres."));
        Buffer b = o.sampleRate > 0 ? dsp::convertRate(input, o.sampleRate) : input;
        if (o.channels == 1)
            dsp::toMono(b);
        else if (o.channels == 2)
            dsp::toStereo(b);
        const int bits = o.format == QLatin1String("wav24") ? 24 : (o.format == QLatin1String("wav32f") ? 32 : 16);
        return writeWav(b, path, bits, error);
    }

    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(ffmpegExe, encodeArguments(o, input.rate, input.channels(), path));
    if (!p.waitForStarted(10000))
        return fail(QObject::tr("Impossible de lancer FFmpeg."));
    const qint64 total = input.frames();
    const qint64 chunk = std::max(1024, input.rate);
    for (qint64 pos = 0; pos < total; pos += chunk) {
        const QByteArray data = interleave(input, pos, std::min(chunk, total - pos));
        p.write(data);
        while (p.bytesToWrite() > 0) {
            if (!p.waitForBytesWritten(30000) || p.state() != QProcess::Running) {
                p.kill();
                p.waitForFinished(2000);
                const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
                return fail(err.isEmpty() ? QObject::tr("FFmpeg s'est arrêté pendant l'export.") : err);
            }
        }
        if (progress && !progress(double(pos + chunk) / double(std::max<qint64>(1, total)))) {
            p.kill();
            p.waitForFinished(2000);
            QFile::remove(path);
            return fail(QObject::tr("Export annulé."));
        }
    }
    p.closeWriteChannel();
    if (!p.waitForFinished(600000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
        return fail(err.isEmpty() ? QObject::tr("L'encodage a échoué.") : err.right(600));
    }
    return true;
}

bool importFile(const QString &path, int rate, Buffer &out, QString *error, const Progress &progress)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (ffmpeg::ffmpegPath().isEmpty()) {
        Buffer b;
        if (!readWav(path, b, error))
            return QFileInfo(path).suffix().compare(QLatin1String("wav"), Qt::CaseInsensitive) == 0
                       ? false
                       : fail(QObject::tr("FFmpeg est introuvable : seuls les fichiers WAV peuvent être ouverts."));
        out = dsp::convertRate(b, rate);
        return true;
    }

    int channels = 2;
    double duration = 0;
    if (const QString probe = ffmpeg::ffprobePath(); !probe.isEmpty()) {
        QProcess pr;
        pr.start(probe, ffmpeg::probeArguments(path));
        if (pr.waitForFinished(30000)) {
            const MediaInfo info = MediaInfo::fromProbeJson(pr.readAllStandardOutput());
            if (info.valid && !info.hasAudio)
                return fail(QObject::tr("« %1 » ne contient pas de son.").arg(QFileInfo(path).fileName()));
            if (info.channels == 1)
                channels = 1;
            duration = info.duration;
        }
    }

    QProcess p;
    p.start(ffmpeg::ffmpegPath(), decodeArguments(path, rate, channels));
    if (!p.waitForStarted(10000))
        return fail(QObject::tr("Impossible de lancer FFmpeg."));
    Buffer b;
    b.rate = rate;
    b.ch.assign(size_t(channels), Channel());
    if (duration > 0)
        for (Channel &c : b.ch)
            c.reserve(size_t(duration * rate) + size_t(rate));
    QByteArray pending;
    const int frameBytes = channels * int(sizeof(float));
    auto drain = [&] {
        pending += p.readAllStandardOutput();
        const int frames = int(pending.size() / frameBytes);
        const float *src = reinterpret_cast<const float *>(pending.constData());
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < channels; ++c)
                b.ch[size_t(c)].push_back(*src++);
        pending.remove(0, frames * frameBytes);
    };
    while (p.state() != QProcess::NotRunning) {
        p.waitForReadyRead(200);
        drain();
        if (progress && duration > 0 && !progress(b.seconds() / duration)) {
            p.kill();
            p.waitForFinished(2000);
            return fail(QObject::tr("Import annulé."));
        }
    }
    drain();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 || b.isEmpty()) {
        const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
        return fail(err.isEmpty() ? QObject::tr("Impossible de lire « %1 ».").arg(QFileInfo(path).fileName())
                                  : err.right(600));
    }
    out = std::move(b);
    return true;
}

// ---------------------------------------------------------------------------
// WAV natif
// ---------------------------------------------------------------------------

bool writeWav(const Buffer &b, const QString &path, int bits, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const bool isFloat = bits == 32;
    bits = isFloat ? 32 : (bits == 24 ? 24 : 16);
    const int nch = std::max(1, b.channels());
    const int bytes = bits / 8;
    const quint32 dataSize = quint32(b.frames() * nch * bytes);
    QByteArray h;
    auto u32 = [&](quint32 v) { char d[4]; qToLittleEndian(v, d); h.append(d, 4); };
    auto u16 = [&](quint16 v) { char d[2]; qToLittleEndian(v, d); h.append(d, 2); };
    h += "RIFF";
    u32(36 + dataSize);
    h += "WAVEfmt ";
    u32(16);
    u16(isFloat ? 3 : 1);
    u16(quint16(nch));
    u32(quint32(b.rate));
    u32(quint32(b.rate * nch * bytes));
    u16(quint16(nch * bytes));
    u16(quint16(bits));
    h += "data";
    u32(dataSize);
    f.write(h);

    const qint64 chunk = 65536;
    QByteArray data;
    for (qint64 pos = 0; pos < b.frames(); pos += chunk) {
        const qint64 n = std::min(chunk, b.frames() - pos);
        data.resize(int(n * nch * bytes));
        char *dst = data.data();
        for (qint64 i = 0; i < n; ++i) {
            for (int c = 0; c < nch; ++c) {
                const float s = c < b.channels() ? b.ch[size_t(c)][size_t(pos + i)] : 0.f;
                if (isFloat) {
                    qToLittleEndian(s, dst);
                } else if (bits == 16) {
                    qToLittleEndian(qint16(std::lround(std::clamp(s, -1.f, 1.f) * 32767.f)), dst);
                } else {
                    const qint32 v = qint32(std::lround(std::clamp(double(s), -1.0, 1.0) * 8388607.0));
                    dst[0] = char(v & 0xFF);
                    dst[1] = char((v >> 8) & 0xFF);
                    dst[2] = char((v >> 16) & 0xFF);
                }
                dst += bytes;
            }
        }
        f.write(data);
    }
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool readWav(const QString &path, Buffer &out, QString *error)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail(f.errorString());
    const QByteArray all = f.readAll();
    if (all.size() < 12 || !all.startsWith("RIFF") || all.mid(8, 4) != "WAVE")
        return fail(QObject::tr("« %1 » n'est pas un fichier WAV.").arg(QFileInfo(path).fileName()));
    int format = 0, nch = 0, rate = 0, bits = 0;
    qsizetype pos = 12;
    QByteArray data;
    while (pos + 8 <= all.size()) {
        const QByteArray id = all.mid(pos, 4);
        const quint32 size = qFromLittleEndian<quint32>(all.constData() + pos + 4);
        const qsizetype body = pos + 8;
        if (id == "fmt " && size >= 16 && body + 16 <= all.size()) {
            format = qFromLittleEndian<quint16>(all.constData() + body);
            nch = qFromLittleEndian<quint16>(all.constData() + body + 2);
            rate = int(qFromLittleEndian<quint32>(all.constData() + body + 4));
            bits = qFromLittleEndian<quint16>(all.constData() + body + 14);
            if (format == 0xFFFE && size >= 26)
                format = qFromLittleEndian<quint16>(all.constData() + body + 24);
        } else if (id == "data") {
            data = all.mid(body, std::min<qsizetype>(size, all.size() - body));
            break;
        }
        pos = body + size + (size & 1);
    }
    if (nch <= 0 || rate <= 0 || (format != 1 && format != 3) || data.isEmpty())
        return fail(QObject::tr("Format WAV non pris en charge."));
    const int bytes = bits / 8;
    if (bytes < 1 || bytes > 4 || (format == 3 && bits != 32))
        return fail(QObject::tr("Format WAV non pris en charge."));
    const qint64 frames = data.size() / (bytes * nch);
    const int keep = std::min(nch, 2);
    Buffer b = Buffer::silence(rate, keep, frames);
    const char *src = data.constData();
    for (qint64 i = 0; i < frames; ++i) {
        for (int c = 0; c < nch; ++c) {
            float s = 0;
            if (format == 3)
                s = qFromLittleEndian<float>(src);
            else if (bits == 8)
                s = (quint8(src[0]) - 128) / 128.f;
            else if (bits == 16)
                s = qFromLittleEndian<qint16>(src) / 32768.f;
            else if (bits == 24)
                s = float(qint32((quint32(quint8(src[0])) << 8) | (quint32(quint8(src[1])) << 16) | (quint32(quint8(src[2])) << 24)) >> 8) / 8388608.f;
            else
                s = float(qFromLittleEndian<qint32>(src) / 2147483648.0);
            if (c < keep)
                b.ch[size_t(c)][size_t(i)] = s;
            src += bytes;
        }
    }
    out = std::move(b);
    return true;
}

QStringList audioExtensions()
{
    return {"wav", "mp3", "flac", "ogg", "oga", "opus", "m4a", "aac", "wma", "aif", "aiff", "ac3", "amr", "mka", "alac", "caf",
            "mp4", "mkv", "mov", "webm", "avi", "mts", "m2ts"};
}

bool isAudioFile(const QString &path)
{
    return audioExtensions().contains(QFileInfo(path).suffix().toLower());
}

QString importFilter()
{
    QStringList patterns;
    for (const QString &e : audioExtensions())
        patterns << QStringLiteral("*.") + e;
    return QObject::tr("Sons et vidéos (%1);;Tous les fichiers (*)").arg(patterns.join(' '));
}

} // namespace mt::audio::io
