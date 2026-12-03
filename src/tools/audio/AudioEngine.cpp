#include "tools/audio/AudioEngine.h"

#include <QIODevice>
#include <QSettings>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cmath>
#include <deque>

#ifdef MULTITONIC_HAS_AUDIO
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QMediaDevices>
#endif

namespace mt::audio {

// Source « tirée » par la carte son : mixe les pistes à la volée, avec gain, panoramique,
// solo / muet, vitesse de lecture et boucle.
class MixSource : public QIODevice
{
public:
    struct Lane
    {
        const float *l = nullptr;
        const float *r = nullptr;
        qint64 offset = 0;
        qint64 length = 0;
        float gl = 1, gr = 1;
    };

    MixSource(const Project &p, qint64 from, qint64 to, bool loop, int outRate, int outChannels, bool outFloat,
              double speed, double masterDb)
        : m_project(p), m_from(from), m_to(to), m_loop(loop), m_pos(double(from)), m_channels(outChannels),
          m_float(outFloat)
    {
        m_step = double(p.rate) / outRate * speed;
        const float master = float(dsp::dbToGain(masterDb));
        const bool solo = p.anySolo();
        for (const Track &t : m_project.tracks) {
            if (t.mute || (solo && !t.solo) || t.length() == 0)
                continue;
            Lane lane;
            lane.l = t.channels[0]->data();
            lane.r = t.channelCount() > 1 ? t.channels[1]->data() : lane.l;
            lane.offset = t.offset;
            lane.length = t.length();
            const float g = float(dsp::dbToGain(t.gainDb)) * master;
            const float p = float(std::clamp(t.pan, -1.0, 1.0));
            lane.gl = g * (p > 0 ? 1 - p : 1);
            lane.gr = g * (p < 0 ? 1 + p : 1);
            m_lanes.push_back(lane);
        }
        open(QIODevice::ReadOnly);
    }

    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return m_finished ? 0 : (1 << 16) + QIODevice::bytesAvailable(); }
    bool finished() const { return m_finished; }

    // Position projet correspondant au nombre d'images effectivement jouées.
    double positionAt(qint64 playedFrames) const
    {
        if (m_segments.empty())
            return double(m_from);
        auto it = std::upper_bound(m_segments.begin(), m_segments.end(), playedFrames,
                                   [](qint64 f, const Segment &s) { return f < s.outFrame; });
        if (it != m_segments.begin())
            --it;
        double pos = it->pos + double(playedFrames - it->outFrame) * m_step;
        if (m_loop && m_to > m_from && pos >= double(m_to))
            pos = double(m_from) + std::fmod(pos - double(m_from), double(m_to - m_from));
        return std::min(pos, double(m_to));
    }

    void takePeaks(float &l, float &r)
    {
        l = m_peakL.exchange(0.f);
        r = m_peakR.exchange(0.f);
    }

protected:
    qint64 writeData(const char *, qint64) override { return -1; }

    qint64 readData(char *data, qint64 maxlen) override
    {
        const int sampleBytes = m_float ? 4 : 2;
        const qint64 frameBytes = qint64(sampleBytes * m_channels);
        const qint64 frames = maxlen / frameBytes;
        if (frames <= 0 || m_finished)
            return 0;
        m_segments.push_back({m_outFrames, m_pos});
        while (m_segments.size() > 512)
            m_segments.pop_front();
        float peakL = 0, peakR = 0;
        qint64 produced = 0;
        for (; produced < frames; ++produced) {
            if (m_pos >= double(m_to)) {
                if (m_loop && m_to > m_from) {
                    m_pos = double(m_from) + (m_pos - double(m_to));
                    m_segments.push_back({m_outFrames + produced, m_pos});
                } else {
                    m_finished = true;
                    break;
                }
            }
            float L = 0, R = 0;
            for (const Lane &lane : m_lanes) {
                const double local = m_pos - double(lane.offset);
                if (local < 0 || local >= double(lane.length - 1))
                    continue;
                const qint64 i = qint64(local);
                const float f = float(local - double(i));
                L += (lane.l[i] + (lane.l[i + 1] - lane.l[i]) * f) * lane.gl;
                R += (lane.r[i] + (lane.r[i + 1] - lane.r[i]) * f) * lane.gr;
            }
            peakL = std::max(peakL, std::abs(L));
            peakR = std::max(peakR, std::abs(R));
            if (m_channels == 1)
                L = 0.5f * (L + R);
            for (int c = 0; c < m_channels; ++c) {
                const float s = c == 0 ? L : (c == 1 ? R : 0.f);
                char *dst = data + produced * frameBytes + c * sampleBytes;
                if (m_float) {
                    std::memcpy(dst, &s, 4);
                } else {
                    const qint16 v = qint16(std::lround(std::clamp(s, -1.f, 1.f) * 32767.f));
                    std::memcpy(dst, &v, 2);
                }
            }
            m_pos += m_step;
        }
        m_outFrames += produced;
        m_peakL = std::max(m_peakL.load(), peakL);
        m_peakR = std::max(m_peakR.load(), peakR);
        return produced * frameBytes;
    }

private:
    struct Segment
    {
        qint64 outFrame;
        double pos;
    };
    Project m_project; // copie : le son est partagé, les modifications pendant la lecture n'interfèrent pas
    std::vector<Lane> m_lanes;
    qint64 m_from, m_to;
    bool m_loop;
    double m_pos;
    double m_step = 1;
    int m_channels;
    bool m_float;
    bool m_finished = false;
    qint64 m_outFrames = 0;
    std::deque<Segment> m_segments;
    std::atomic<float> m_peakL{0.f}, m_peakR{0.f};
};

AudioEngine::AudioEngine(QObject *parent) : QObject(parent)
{
    QSettings st;
    m_outputId = st.value("audio/outputDevice").toByteArray();
    m_inputId = st.value("audio/inputDevice").toByteArray();
    m_masterDb = st.value("audio/masterGain", 0.0).toDouble();
    m_ticker.setInterval(30);
    connect(&m_ticker, &QTimer::timeout, this, &AudioEngine::tick);
}

AudioEngine::~AudioEngine()
{
    stop();
    closeInput();
}

bool AudioEngine::isSupported()
{
#ifdef MULTITONIC_HAS_AUDIO
    return true;
#else
    return false;
#endif
}

#ifdef MULTITONIC_HAS_AUDIO
namespace {
QAudioDevice findDevice(const QList<QAudioDevice> &list, const QByteArray &id, const QAudioDevice &fallback)
{
    for (const QAudioDevice &d : list)
        if (d.id() == id)
            return d;
    return fallback;
}
} // namespace
#endif

QList<AudioEngine::Device> AudioEngine::outputDevices()
{
    QList<Device> out;
#ifdef MULTITONIC_HAS_AUDIO
    for (const QAudioDevice &d : QMediaDevices::audioOutputs())
        out.append({d.id(), d.description(), d.isDefault()});
#endif
    return out;
}

QList<AudioEngine::Device> AudioEngine::inputDevices()
{
    QList<Device> out;
#ifdef MULTITONIC_HAS_AUDIO
    for (const QAudioDevice &d : QMediaDevices::audioInputs())
        out.append({d.id(), d.description(), d.isDefault()});
#endif
    return out;
}

void AudioEngine::setOutputDevice(const QByteArray &id)
{
    m_outputId = id;
    QSettings().setValue("audio/outputDevice", id);
}

void AudioEngine::setInputDevice(const QByteArray &id)
{
    m_inputId = id;
    QSettings().setValue("audio/inputDevice", id);
}

void AudioEngine::setMasterGain(double db)
{
    m_masterDb = db;
    QSettings().setValue("audio/masterGain", db);
}

void AudioEngine::setSpeed(double speed)
{
    m_speed = std::clamp(speed, 0.1, 4.0);
}

bool AudioEngine::play(const Project &project, qint64 from, qint64 to, bool loop)
{
    stop();
#ifdef MULTITONIC_HAS_AUDIO
    const QAudioDevice device = findDevice(QMediaDevices::audioOutputs(), m_outputId, QMediaDevices::defaultAudioOutput());
    if (device.isNull()) {
        emit problem(tr("Aucune sortie audio disponible."));
        return false;
    }
    if (to < 0)
        to = project.length();
    if (to <= from)
        return false;

    QAudioFormat format = device.preferredFormat();
    format.setChannelCount(std::min(2, std::max(1, device.maximumChannelCount())));
    format.setSampleRate(project.rate);
    if (!device.isFormatSupported(format))
        format.setSampleRate(device.preferredFormat().sampleRate());
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format))
        format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        emit problem(tr("La sortie audio refuse le format demandé."));
        return false;
    }
    m_outRate = format.sampleRate();
    m_projectRate = project.rate;
    m_from = from;
    m_to = to;
    m_loop = loop;
    m_mix = std::make_unique<MixSource>(project, from, to, loop, m_outRate, format.channelCount(),
                                        format.sampleFormat() == QAudioFormat::Float, m_previewing ? 1.0 : m_speed,
                                        m_previewing ? 0.0 : m_masterDb);
    m_sink = new QAudioSink(device, format, this);
    m_sink->setBufferSize(format.bytesForDuration(120000)); // ~120 ms de latence
    m_sink->start(m_mix.get());
    if (m_sink->error() != QAudio::NoError) {
        stop();
        emit problem(tr("Impossible d'ouvrir la sortie audio."));
        return false;
    }
    m_ticker.start();
    emit playbackStarted();
    return true;
#else
    Q_UNUSED(project)
    Q_UNUSED(from)
    Q_UNUSED(to)
    Q_UNUSED(loop)
    emit problem(tr("Cette version de Multitonic a été compilée sans Qt Multimedia : la lecture est indisponible."));
    return false;
#endif
}

bool AudioEngine::playBuffer(const Buffer &b)
{
    Project p;
    p.rate = b.rate;
    p.tracks.push_back(edit::makeTrack(QString(), b, 0));
    m_previewing = true;
    const bool ok = play(p, 0, p.length(), false);
    m_previewing = false;
    return ok;
}

void AudioEngine::stop()
{
    const bool wasPlaying = m_sink != nullptr;
#ifdef MULTITONIC_HAS_AUDIO
    if (m_sink) {
        m_sink->stop();
        delete m_sink;
    }
#endif
    m_mix.reset();
    if (!isRecording() && !isMonitoring())
        m_ticker.stop();
    if (wasPlaying) {
        emit outputLevels(0, 0);
        emit playbackStopped();
    }
}

bool AudioEngine::isPlaying() const
{
    return m_sink != nullptr;
}

qint64 AudioEngine::position() const
{
#ifdef MULTITONIC_HAS_AUDIO
    if (m_sink && m_mix) {
        const qint64 played = qint64(double(m_sink->processedUSecs()) * m_outRate / 1e6);
        return qint64(m_mix->positionAt(played));
    }
#endif
    return m_from;
}

void AudioEngine::tick()
{
#ifdef MULTITONIC_HAS_AUDIO
    if (m_sink && m_mix) {
        float l = 0, r = 0;
        m_mix->takePeaks(l, r);
        emit outputLevels(l, r);
        emit positionChanged(position());
        if (m_mix->finished() && (m_sink->state() == QAudio::IdleState || m_sink->bytesFree() == m_sink->bufferSize())) {
            emit positionChanged(m_to);
            stop();
        }
    }
    if (m_recording)
        emit recordingGrew();
#endif
}

// ---------------------------------------------------------------------------
// Entrée (micro)
// ---------------------------------------------------------------------------

bool AudioEngine::openInput(int rate, int channels, bool record, QString *error)
{
    closeInput();
#ifdef MULTITONIC_HAS_AUDIO
    const QAudioDevice device = findDevice(QMediaDevices::audioInputs(), m_inputId, QMediaDevices::defaultAudioInput());
    if (device.isNull()) {
        if (error)
            *error = tr("Aucun micro ni entrée audio n'a été trouvé.");
        return false;
    }
    QAudioFormat format = device.preferredFormat();
    format.setChannelCount(std::clamp(channels, 1, std::max(1, device.maximumChannelCount())));
    format.setSampleRate(rate);
    if (!device.isFormatSupported(format))
        format.setSampleRate(device.preferredFormat().sampleRate());
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format))
        format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        if (error)
            *error = tr("L'entrée audio refuse le format demandé.");
        return false;
    }
    m_recordRate = format.sampleRate();
    m_inputChannels = format.channelCount();
    m_inputFloat = format.sampleFormat() == QAudioFormat::Float;
    m_recording = record;
    m_recorded.clear();
    if (record)
        for (int c = 0; c < std::min(2, m_inputChannels); ++c)
            m_recorded.push_back(std::make_shared<Channel>());
    m_source = new QAudioSource(device, format, this);
    m_source->setBufferSize(format.bytesForDuration(50000));
    m_input = m_source->start();
    if (!m_input) {
        closeInput();
        if (error)
            *error = tr("Impossible d'ouvrir l'entrée audio (micro utilisé par une autre application ?).");
        return false;
    }
    connect(m_input, &QIODevice::readyRead, this, &AudioEngine::readInput);
    m_ticker.start();
    return true;
#else
    Q_UNUSED(rate)
    Q_UNUSED(channels)
    Q_UNUSED(record)
    if (error)
        *error = tr("Cette version de Multitonic a été compilée sans Qt Multimedia : l'enregistrement est indisponible.");
    return false;
#endif
}

void AudioEngine::readInput()
{
    if (!m_input)
        return;
    const QByteArray data = m_input->readAll();
    const int sampleBytes = m_inputFloat ? 4 : 2;
    const int frameBytes = sampleBytes * m_inputChannels;
    const qsizetype frames = data.size() / frameBytes;
    float peak[2] = {0, 0};
    for (qsizetype i = 0; i < frames; ++i) {
        for (int c = 0; c < m_inputChannels && c < 2; ++c) {
            const char *src = data.constData() + i * frameBytes + c * sampleBytes;
            float s;
            if (m_inputFloat) {
                std::memcpy(&s, src, 4);
            } else {
                qint16 v;
                std::memcpy(&v, src, 2);
                s = v / 32768.f;
            }
            peak[c] = std::max(peak[c], std::abs(s));
            if (m_recording && size_t(c) < m_recorded.size())
                m_recorded[size_t(c)]->push_back(s);
        }
    }
    emit inputLevels(peak[0], m_inputChannels > 1 ? peak[1] : peak[0]);
}

void AudioEngine::closeInput()
{
#ifdef MULTITONIC_HAS_AUDIO
    if (m_source) {
        if (m_input)
            readInput();
        m_source->stop();
        delete m_source;
    }
#endif
    m_input = nullptr;
    m_recording = false;
    if (!m_sink)
        m_ticker.stop();
    emit inputLevels(0, 0);
}

bool AudioEngine::isRecording() const
{
    return !m_source.isNull() && m_recording;
}

bool AudioEngine::isMonitoring() const
{
    return !m_source.isNull() && !m_recording;
}

bool AudioEngine::startRecording(int rate, int channels, QString *error)
{
    return openInput(rate, channels, true, error);
}

void AudioEngine::stopRecording()
{
    closeInput();
}

void AudioEngine::startMonitoring()
{
    QString error;
    if (!openInput(m_projectRate, 2, false, &error))
        emit problem(error);
}

void AudioEngine::stopMonitoring()
{
    if (isMonitoring())
        closeInput();
}

} // namespace mt::audio
