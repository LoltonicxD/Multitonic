#include "tools/editor/MediaPool.h"

#include "core/FFmpeg.h"
#include "core/ProcessPool.h"
#include "tools/library/VideoLibraryModel.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {
constexpr int kThumbW = 160;
constexpr int kThumbH = 90;
} // namespace

MediaPool::MediaPool(QObject *parent)
    : QObject(parent), m_probes(new ProcessPool(3, this)), m_workers(new ProcessPool(2, this))
{
}

QStringList MediaPool::supportedExtensions()
{
    return VideoLibraryModel::videoExtensions() + imageExtensions() + audioExtensions() + QStringList{"gif"};
}

bool MediaPool::isSupported(const QString &path)
{
    return supportedExtensions().contains(QFileInfo(path).suffix().toLower());
}

QStringList MediaPool::collect(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            QStringList found;
            while (it.hasNext()) {
                const QString f = it.next();
                if (isSupported(f))
                    found << f;
            }
            found.sort(Qt::CaseInsensitive);
            out << found;
        } else if (fi.isFile() && isSupported(p)) {
            out << fi.absoluteFilePath();
        }
    }
    out.removeDuplicates();
    return out;
}

void MediaPool::add(const QStringList &paths)
{
    for (const QString &raw : paths) {
        const QString path = QFileInfo(raw).absoluteFilePath();
        if (m_entries.contains(path))
            continue;
        MediaEntry e;
        e.path = path;
        e.kind = guessMediaKind(path);
        m_entries.insert(path, e);
        m_order << path;
        emit entryAdded(path);
        probe(path);
    }
}

void MediaPool::remove(const QString &path)
{
    m_entries.remove(path);
    m_order.removeAll(path);
}

void MediaPool::clear()
{
    m_entries.clear();
    m_order.clear();
}

const MediaEntry *MediaPool::entry(const QString &path) const
{
    auto it = m_entries.constFind(path);
    return it == m_entries.constEnd() ? nullptr : &it.value();
}

QImage MediaPool::stripFrame(const QString &path, double seconds) const
{
    const MediaEntry *e = entry(path);
    if (!e || e->strip.isEmpty())
        return {};
    if (e->strip.size() == 1 || e->duration() <= 0)
        return e->strip.first();
    const int i = std::clamp(int(seconds / e->duration() * e->strip.size()), 0, int(e->strip.size()) - 1);
    return e->strip.at(i);
}

void MediaPool::probe(const QString &path)
{
    if (!QFileInfo::exists(path)) {
        MediaEntry &e = m_entries[path];
        e.probed = true;
        e.failed = true;
        e.error = tr("Fichier introuvable");
        emit entryChanged(path);
        return;
    }
    m_probes->run(ffmpeg::ffprobePath(), ffmpeg::probeArguments(path),
                  [this, path](int code, const QByteArray &out, const QByteArray &) {
                      auto it = m_entries.find(path);
                      if (it == m_entries.end())
                          return;
                      MediaEntry &e = it.value();
                      e.probed = true;
                      e.info = MediaInfo::fromProbeJson(out);
                      if (code != 0 || !e.info.valid) {
                          e.failed = true;
                          e.error = ffmpeg::isAvailable() ? tr("Format non reconnu") : tr("FFmpeg introuvable");
                      } else if (e.kind != MediaKind::Image) {
                          // Le contenu réel l'emporte sur l'extension.
                          e.kind = e.info.hasVideo ? MediaKind::Video : MediaKind::Audio;
                          if (!e.info.hasVideo && !e.info.hasAudio) {
                              e.failed = true;
                              e.error = tr("Ni image ni son");
                          } else if (e.info.duration <= 0.05) {
                              if (e.info.hasVideo) {
                                  e.kind = MediaKind::Image; // image unique dans un conteneur vidéo
                              } else {
                                  e.failed = true;
                                  e.error = tr("Durée inconnue");
                              }
                          }
                      }
                      emit entryChanged(path);
                      if (e.failed)
                          return;
                      emit entryReady(path);
                      if (e.kind != MediaKind::Audio)
                          generateStrip(path);
                      if (e.kind != MediaKind::Image && e.info.hasAudio)
                          generateWaveform(path);
                  });
}

void MediaPool::generateStrip(const QString &path, bool keyframesOnly)
{
    const MediaEntry *e = entry(path);
    if (!e)
        return;
    const double duration = e->duration();
    const int count = e->kind == MediaKind::Image ? 1 : std::clamp(int(std::ceil(duration / 2.0)), 4, 48);
    QStringList args{"-hide_banner", "-nostdin", "-loglevel", "error"};
    QString vf = QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase:flags=fast_bilinear,crop=%1:%2")
                     .arg(kThumbW)
                     .arg(kThumbH);
    if (e->kind == MediaKind::Image) {
        args << "-i" << path;
    } else {
        // Images clés seulement : rapide, même sur de longues vidéos.
        if (keyframesOnly)
            args << "-skip_frame" << "nokey";
        args << "-i" << path;
        vf = QStringLiteral("fps=%1,").arg(count / std::max(0.1, duration), 0, 'f', 6) + vf;
    }
    args << "-an" << "-sn" << "-vf" << vf << "-frames:v" << QString::number(count) << "-f" << "rawvideo"
         << "-pix_fmt" << "rgba" << "pipe:1";
    m_workers->run(ffmpeg::ffmpegPath(), args, [this, path, keyframesOnly, count](int, const QByteArray &out, const QByteArray &) {
        auto it = m_entries.find(path);
        if (it == m_entries.end())
            return;
        const int frameBytes = kThumbW * kThumbH * 4;
        QVector<QImage> frames;
        for (qsizetype off = 0; off + frameBytes <= out.size(); off += frameBytes) {
            QImage img(reinterpret_cast<const uchar *>(out.constData() + off), kThumbW, kThumbH, kThumbW * 4,
                       QImage::Format_RGBA8888);
            frames.append(img.convertToFormat(QImage::Format_RGB32));
        }
        // Trop peu d'images clés (GOP long) : on décode tout le fichier.
        if (keyframesOnly && count > 1 && frames.size() < 2 && it->kind == MediaKind::Video) {
            generateStrip(path, false);
            if (frames.isEmpty())
                return;
        }
        if (frames.isEmpty())
            return;
        it->strip = frames;
        it->thumbnail = frames.at(std::min<qsizetype>(1, frames.size() - 1));
        emit entryChanged(path);
    });
}

void MediaPool::generateWaveform(const QString &path)
{
    const int rate = 1000;
    QStringList args{"-hide_banner", "-nostdin", "-loglevel", "error", "-i", path, "-vn", "-sn",
                     "-ac", "1", "-ar", QString::number(rate), "-f", "s16le", "-acodec", "pcm_s16le", "pipe:1"};
    m_workers->run(ffmpeg::ffmpegPath(), args, [this, path, rate](int, const QByteArray &out, const QByteArray &) {
        auto it = m_entries.find(path);
        if (it == m_entries.end())
            return;
        const auto *samples = reinterpret_cast<const qint16 *>(out.constData());
        const qsizetype n = out.size() / 2;
        const int bucket = rate / kPeaksPerSecond;
        QVector<float> peaks;
        peaks.reserve(n / bucket + 1);
        float maxPeak = 0;
        for (qsizetype i = 0; i < n; i += bucket) {
            int peak = 0;
            for (qsizetype k = i; k < std::min(n, i + bucket); ++k)
                peak = std::max(peak, std::abs(int(samples[k])));
            const float v = peak / 32768.f;
            peaks.append(v);
            maxPeak = std::max(maxPeak, v);
        }
        // Normalisée pour rester lisible, même pour un son faible.
        if (maxPeak > 0.02f)
            for (float &v : peaks)
                v = std::min(1.f, v / maxPeak);
        it->peaks = peaks;
        emit entryChanged(path);
    });
}

} // namespace mt::editor
