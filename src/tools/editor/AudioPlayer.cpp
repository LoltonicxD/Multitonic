#include "tools/editor/AudioPlayer.h"

#include "core/FFmpeg.h"
#include "tools/editor/RenderGraph.h"

#include <QProcess>

#ifdef MULTITONIC_HAS_AUDIO
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>
#endif

namespace mt::editor {

namespace {
constexpr int kBytesPerSecond = render::kAudioRate * 4; // stéréo, 16 bits
}


AudioPlayer::AudioPlayer(QObject *parent) : QObject(parent)
{
    m_feeder.setInterval(10);
    connect(&m_feeder, &QTimer::timeout, this, &AudioPlayer::feed);
}

AudioPlayer::~AudioPlayer()
{
    stop();
}

bool AudioPlayer::isSupported()
{
#ifdef MULTITONIC_HAS_AUDIO
    return !QMediaDevices::defaultAudioOutput().isNull();
#else
    return false;
#endif
}

void AudioPlayer::start(const EditProject &project, double start, const QElapsedTimer &clock)
{
    stop();
#ifdef MULTITONIC_HAS_AUDIO
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull() || ffmpeg::ffmpegPath().isEmpty())
        return;
    const QStringList args = render::audioPreviewArguments(project, start, nullptr, kChunkSeconds);
    if (args.isEmpty())
        return;

    QAudioFormat format;
    format.setSampleRate(render::kAudioRate);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format))
        return;
    m_sink = new QAudioSink(device, format, this);
    m_sink->setBufferSize(kBytesPerSecond / 8); // ~125 ms de latence
    m_device = m_sink->start();
    if (!m_device) {
        stop();
        return;
    }

    m_clock = clock;
    m_dropBytes = -1;
    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        if (!m_process)
            return;
        QByteArray data = m_process->readAllStandardOutput();
        if (m_dropBytes < 0) {
            // Rattrape le temps de démarrage de FFmpeg : le son doit coller à l'horloge de l'image.
            const qint64 lateMs = m_clock.isValid() ? m_clock.elapsed() : 0;
            m_dropBytes = (lateMs * kBytesPerSecond / 1000 + kBytesPerSecond / 16) / 4 * 4;
        }
        if (m_dropBytes > 0) {
            const qint64 n = std::min<qint64>(m_dropBytes, data.size());
            data.remove(0, n);
            m_dropBytes -= n;
        }
        m_buffer += data;
        feed();
    });
    m_process->start(ffmpeg::ffmpegPath(), args);
    m_feeder.start();
#else
    Q_UNUSED(project)
    Q_UNUSED(start)
    Q_UNUSED(clock)
#endif
}

void AudioPlayer::feed()
{
#ifdef MULTITONIC_HAS_AUDIO
    if (!m_sink || !m_device || m_buffer.isEmpty())
        return;
    const qint64 free = m_sink->bytesFree();
    const qint64 n = std::min<qint64>(free, m_buffer.size()) / 4 * 4;
    if (n <= 0)
        return;
    const qint64 written = m_device->write(m_buffer.constData(), n);
    if (written > 0)
        m_buffer.remove(0, written);
#endif
}

void AudioPlayer::stop()
{
    m_feeder.stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(500);
        delete m_process;
    }
    m_buffer.clear();
#ifdef MULTITONIC_HAS_AUDIO
    if (m_sink) {
        m_sink->stop();
        delete m_sink;
        m_sink = nullptr;
    }
    m_device = nullptr;
#endif
}

} // namespace mt::editor
