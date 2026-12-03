#include "tools/studio/AudioMixer.h"

#include "tools/studio/Source.h"

#ifdef MULTITONIC_HAS_AUDIO
#include <QAudioDevice>
#include <QAudioSink>
#include <QMediaDevices>
#endif

#include <algorithm>
#include <cstring>

namespace mt::studio {

AudioMixer::AudioMixer(QObject *parent) : QObject(parent)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(10);
    connect(&m_timer, &QTimer::timeout, this, &AudioMixer::tick);
}

AudioMixer::~AudioMixer()
{
    stop();
}

void AudioMixer::setProviders(SourceProvider sources, ActiveProvider active)
{
    m_sources = std::move(sources);
    m_active = std::move(active);
}

void AudioMixer::configure(const AudioSettings &audio)
{
    const bool restart = isRunning() && (audio.sampleRate != m_rate || audio.monitorDevice != m_monitorDevice);
    m_rate = audio.sampleRate;
    m_channels = audio.channels;
    m_decay = audio.meterDecay;
    m_monitorDevice = audio.monitorDevice;
    Source::setMixerSampleRate(m_rate);
    for (auto &c : m_channelsState)
        c->meter.setDecay(m_decay);
    m_master.setDecay(m_decay);
    if (restart) {
        stop();
        start();
    }
}

void AudioMixer::start()
{
    m_produced = 0;
    m_clock.start();
    openMonitor();
    m_timer.start();
}

void AudioMixer::stop()
{
    m_timer.stop();
#ifdef MULTITONIC_HAS_AUDIO
    if (m_monitor) {
        m_monitor->stop();
        delete m_monitor;
        m_monitor = nullptr;
    }
#endif
    m_monitorIo = nullptr;
}

void AudioMixer::openMonitor()
{
#ifdef MULTITONIC_HAS_AUDIO
    if (m_monitor || m_monitorDevice == QLatin1String("disabled"))
        return;
    QAudioDevice dev = QMediaDevices::defaultAudioOutput();
    if (m_monitorDevice != QLatin1String("default"))
        for (const QAudioDevice &d : QMediaDevices::audioOutputs())
            if (QString::fromUtf8(d.id()) == m_monitorDevice)
                dev = d;
    if (dev.isNull())
        return;
    QAudioFormat fmt;
    fmt.setSampleRate(m_rate);
    fmt.setChannelCount(2);
    fmt.setSampleFormat(QAudioFormat::Float);
    if (!dev.isFormatSupported(fmt))
        return; // l'écoute est facultative
    m_monitor = new QAudioSink(dev, fmt, this);
    m_monitor->setBufferSize(fmt.bytesForDuration(80000));
    m_monitorIo = m_monitor->start();
#endif
}

MeterLevels AudioMixer::levels(const QString &sourceId) const
{
    auto c = m_channelsState.value(sourceId);
    return c ? c->meter.levels() : MeterLevels{};
}

void AudioMixer::tick()
{
    const qint64 due = m_clock.nsecsElapsed() * m_rate / 1000000000LL - m_produced;
    if (due <= 0)
        return;
    qint64 todo = due;
    // Après un blocage long (fenêtre déplacée, veille…), on ne rattrape pas plus d'une seconde.
    if (todo > m_rate) {
        m_produced += todo - m_rate / 10;
        todo = m_rate / 10;
    }
    while (todo > 0) {
        const int n = int(std::min<qint64>(todo, 1024));
        processBlock(n);
        todo -= n;
    }
    const qint64 now = m_clock.elapsed();
    if (now - m_lastLevels >= 33) {
        m_lastLevels = now;
        emit levelsUpdated();
    }
}

void AudioMixer::processBlock(int frames)
{
    const int samples = frames * 2;
    std::vector<std::vector<float>> tracks(kAudioTracks, std::vector<float>(size_t(samples), 0.f));
    std::vector<float> monitor(size_t(samples), 0.f);
    std::vector<float> buf(static_cast<size_t>(samples));
    const QSet<QString> active = m_active ? m_active() : QSet<QString>();
    const QList<std::shared_ptr<Source>> sources = m_sources ? m_sources() : QList<std::shared_ptr<Source>>();
    QSet<QString> seen;

    for (const auto &src : sources) {
        if (!src->hasAudio())
            continue;
        const QString id = src->id();
        seen.insert(id);
        auto &ch = m_channelsState[id];
        if (!ch) {
            ch = std::make_shared<Channel>();
            ch->meter.setDecay(m_decay);
        }
        auto ring = src->audioRing();
        // Latence bornée : si la capture a pris de l'avance (horloges différentes), on jette l'excédent.
        if (ring->available() > frames + m_rate / 5)
            ring->trim(frames + m_rate / 20);
        ring->read(buf.data(), frames);

        const AudioParams &p = src->audio();
        if (!active.contains(id)) {
            std::fill(buf.begin(), buf.end(), 0.f);
            ch->meter.process(buf.data(), frames, m_rate);
            continue;
        }
        ch->delay.setDelay(qMax(0, p.syncOffsetMs) * m_rate / 1000);
        ch->delay.process(buf.data(), frames);

        // Filtres : chaîne reconstruite seulement si la liste ou les réglages ont changé.
        QString sig;
        for (const FilterInstance &f : p.filters) {
            sig += f.id + (f.enabled ? QLatin1Char('1') : QLatin1Char('0'));
            for (auto it = f.settings.cbegin(); it != f.settings.cend(); ++it)
                sig += it.key() + it.value().toString();
        }
        if (sig != ch->signature) {
            ch->chain.update(p.filters, m_rate);
            ch->signature = sig;
        }
        ch->chain.process(buf.data(), frames);

        const float gl = p.volume * std::min(1.f, 2.f * (1.f - p.balance));
        const float gr = p.volume * std::min(1.f, 2.f * p.balance);
        for (int i = 0; i < frames; ++i) {
            float l = buf[size_t(i) * 2], r = buf[size_t(i) * 2 + 1];
            if (p.mono)
                l = r = 0.5f * (l + r);
            buf[size_t(i) * 2] = l * gl;
            buf[size_t(i) * 2 + 1] = r * gr;
        }
        ch->meter.process(buf.data(), frames, m_rate);
        if (p.muted)
            continue;
        if (p.monitoring != 0)
            for (int i = 0; i < samples; ++i)
                monitor[size_t(i)] += buf[size_t(i)];
        if (p.monitoring == 1)
            continue; // écoute seulement : rien vers les sorties
        for (int t = 0; t < kAudioTracks; ++t)
            if (p.tracks & (1 << t))
                for (int i = 0; i < samples; ++i)
                    tracks[size_t(t)][size_t(i)] += buf[size_t(i)];
    }
    // Sources supprimées : on oublie leur état.
    for (auto it = m_channelsState.begin(); it != m_channelsState.end();)
        it = seen.contains(it.key()) ? std::next(it) : m_channelsState.erase(it);

    m_master.process(tracks[0].data(), frames, m_rate);

    QVector<QByteArray> out(kAudioTracks);
    for (int t = 0; t < kAudioTracks; ++t) {
        auto &tr = tracks[size_t(t)];
        for (float &v : tr)
            v = std::clamp(v, -1.f, 1.f);
        if (m_channels == 1) {
            QByteArray mono(int(frames * sizeof(float)), Qt::Uninitialized);
            auto *dst = reinterpret_cast<float *>(mono.data());
            for (int i = 0; i < frames; ++i)
                dst[i] = 0.5f * (tr[size_t(i) * 2] + tr[size_t(i) * 2 + 1]);
            out[t] = mono;
        } else {
            out[t] = QByteArray(reinterpret_cast<const char *>(tr.data()), int(samples * sizeof(float)));
        }
    }
    const qint64 start = m_produced;
    m_produced += frames;
    emit audioBlock(out, start);

#ifdef MULTITONIC_HAS_AUDIO
    if (m_monitor && m_monitorIo) {
        for (float &v : monitor)
            v = std::clamp(v, -1.f, 1.f);
        const qint64 bytes = qint64(samples * sizeof(float));
        if (m_monitor->bytesFree() >= bytes)
            m_monitorIo->write(reinterpret_cast<const char *>(monitor.data()), bytes);
    }
#endif
}

} // namespace mt::studio
