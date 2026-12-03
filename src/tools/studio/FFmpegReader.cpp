#include "tools/studio/FFmpegReader.h"

#include <QImage>
#include <QProcess>
#include <QThread>
#include <QTimer>

#include <cstring>

namespace mt::studio {

FFmpegReader::FFmpegReader(FrameFn onFrame, AudioFn onAudio, ExitFn onExit)
    : m_onFrame(std::move(onFrame)), m_onAudio(std::move(onAudio)), m_onExit(std::move(onExit))
{
}

FFmpegReader::~FFmpegReader()
{
    stopProcess();
}

void FFmpegReader::startProcess(const Config &config)
{
    stopProcess();
    m_config = config;
    m_stopping = false;
    if (!m_restartTimer) {
        m_restartTimer = new QTimer(this);
        m_restartTimer->setSingleShot(true);
        connect(m_restartTimer, &QTimer::timeout, this, &FFmpegReader::launch);
    }
    launch();
}

void FFmpegReader::stopProcess()
{
    m_stopping = true;
    if (m_restartTimer)
        m_restartTimer->stop();
    if (m_process) {
        QProcess *p = m_process;
        p->disconnect(this);
        p->kill();
        p->waitForFinished(2000);
        delete p;
    }
    m_pending.clear();
}

void FFmpegReader::launch()
{
    if (m_stopping || m_config.program.isEmpty())
        return;
    auto *p = new QProcess(this);
    m_process = p;
    m_pending.clear();
    m_errors.clear();
    p->setProcessChannelMode(QProcess::SeparateChannels);
    p->setReadChannel(QProcess::StandardOutput);
    connect(p, &QProcess::readyReadStandardOutput, this, [this] {
        if (m_config.audio)
            readAudio();
        else
            readVideo();
    });
    connect(p, &QProcess::readyReadStandardError, this, [this, p] {
        m_errors += p->readAllStandardError();
        if (m_errors.size() > 8000)
            m_errors = m_errors.right(4000);
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        const QStringList lines = QString::fromUtf8(m_errors).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        const QString err = lines.mid(qMax(0, lines.size() - 3)).join(QLatin1Char('\n')).trimmed();
        const qint64 life = m_life.elapsed();
        p->deleteLater();
        if (m_onExit)
            m_onExit(code, err, life);
        if (!m_stopping && m_config.restart)
            m_restartTimer->start(m_config.restartDelayMs);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            if (m_onExit)
                m_onExit(-1, tr("Impossible de lancer FFmpeg."), 0);
            p->deleteLater();
            if (!m_stopping && m_config.restart)
                m_restartTimer->start(qMax(5000, m_config.restartDelayMs));
        }
    });
    m_life.start();
    p->start(m_config.program, m_config.args, QIODevice::ReadOnly);
}

void FFmpegReader::readVideo()
{
    QProcess *p = m_process;
    if (!p)
        return;
    const QSize s = m_config.frameSize;
    const qint64 frameBytes = qint64(s.width()) * s.height() * 4;
    if (frameBytes <= 0) {
        p->readAll();
        return;
    }
    // Ne garde que la dernière image disponible si plusieurs sont en attente (pas de retard cumulé).
    while (p->bytesAvailable() >= frameBytes) {
        const bool more = p->bytesAvailable() >= frameBytes * 2;
        if (more) {
            QByteArray skip = p->read(frameBytes);
            Q_UNUSED(skip)
            continue;
        }
        QImage img(s, QImage::Format_ARGB32_Premultiplied);
        if (img.bytesPerLine() == s.width() * 4) {
            p->read(reinterpret_cast<char *>(img.bits()), frameBytes);
        } else {
            const QByteArray data = p->read(frameBytes);
            for (int y = 0; y < s.height(); ++y)
                std::memcpy(img.scanLine(y), data.constData() + qint64(y) * s.width() * 4, size_t(s.width()) * 4);
        }
        if (m_onFrame)
            m_onFrame(img);
    }
}

void FFmpegReader::readAudio()
{
    QProcess *p = m_process;
    if (!p)
        return;
    m_pending += p->readAllStandardOutput();
    const int frameBytes = 2 * int(sizeof(float));
    const int frames = int(m_pending.size() / frameBytes);
    if (frames <= 0)
        return;
    if (m_onAudio)
        m_onAudio(reinterpret_cast<const float *>(m_pending.constData()), frames);
    m_pending.remove(0, frames * frameBytes);
}

// ---------------------------------------------------------------------------

CaptureProcess::CaptureProcess(FFmpegReader::FrameFn onFrame, FFmpegReader::AudioFn onAudio, FFmpegReader::ExitFn onExit)
{
    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("StudioCapture"));
    m_reader = new FFmpegReader(std::move(onFrame), std::move(onAudio), std::move(onExit));
    m_reader->moveToThread(m_thread);
    m_thread->start();
}

CaptureProcess::~CaptureProcess()
{
    stop();
    FFmpegReader *reader = m_reader;
    QMetaObject::invokeMethod(reader, [reader] { delete reader; }, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
    delete m_thread;
}

void CaptureProcess::start(const FFmpegReader::Config &config)
{
    FFmpegReader *reader = m_reader;
    QMetaObject::invokeMethod(reader, [reader, config] { reader->startProcess(config); }, Qt::QueuedConnection);
}

void CaptureProcess::stop()
{
    FFmpegReader *reader = m_reader;
    if (QThread::currentThread() == m_thread)
        reader->stopProcess();
    else
        QMetaObject::invokeMethod(reader, [reader] { reader->stopProcess(); }, Qt::BlockingQueuedConnection);
}

} // namespace mt::studio
