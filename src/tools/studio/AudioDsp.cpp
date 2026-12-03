#include "tools/studio/AudioDsp.h"

#include <QtMath>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mt::studio {

// ---------------------------------------------------------------------------
// AudioRing
// ---------------------------------------------------------------------------
AudioRing::AudioRing(int capacityFrames) : m_capacity(qMax(256, capacityFrames))
{
    m_data.assign(size_t(m_capacity) * 2, 0.f);
}

void AudioRing::push(const float *stereo, int frames)
{
    if (frames <= 0)
        return;
    QMutexLocker lock(&m_mutex);
    if (frames >= m_capacity) {
        stereo += size_t(frames - m_capacity) * 2;
        frames = m_capacity;
    }
    // Plein : on écrase les plus anciennes trames.
    const int overflow = m_count + frames - m_capacity;
    if (overflow > 0) {
        m_read = (m_read + overflow) % m_capacity;
        m_count -= overflow;
    }
    int write = (m_read + m_count) % m_capacity;
    int remaining = frames;
    while (remaining > 0) {
        const int chunk = std::min(remaining, m_capacity - write);
        std::memcpy(&m_data[size_t(write) * 2], stereo, size_t(chunk) * 2 * sizeof(float));
        stereo += size_t(chunk) * 2;
        write = (write + chunk) % m_capacity;
        remaining -= chunk;
    }
    m_count += frames;
}

int AudioRing::read(float *out, int frames)
{
    QMutexLocker lock(&m_mutex);
    const int n = std::min(frames, m_count);
    int remaining = n;
    float *dst = out;
    while (remaining > 0) {
        const int chunk = std::min(remaining, m_capacity - m_read);
        std::memcpy(dst, &m_data[size_t(m_read) * 2], size_t(chunk) * 2 * sizeof(float));
        dst += size_t(chunk) * 2;
        m_read = (m_read + chunk) % m_capacity;
        remaining -= chunk;
    }
    m_count -= n;
    if (n < frames) {
        std::fill(out + size_t(n) * 2, out + size_t(frames) * 2, 0.f);
        if (n > 0)
            ++m_underruns;
    }
    return n;
}

int AudioRing::available() const
{
    QMutexLocker lock(&m_mutex);
    return m_count;
}

void AudioRing::trim(int keepFrames)
{
    QMutexLocker lock(&m_mutex);
    if (m_count > keepFrames) {
        const int drop = m_count - keepFrames;
        m_read = (m_read + drop) % m_capacity;
        m_count = keepFrames;
    }
}

void AudioRing::clear()
{
    QMutexLocker lock(&m_mutex);
    m_read = 0;
    m_count = 0;
}

// ---------------------------------------------------------------------------
// Conversions
// ---------------------------------------------------------------------------
std::vector<float> toStereoFloat(const char *data, qint64 bytes, const QAudioFormat &format)
{
    const int channels = qMax(1, format.channelCount());
    const int bps = format.bytesPerSample();
    if (bps <= 0)
        return {};
    const qint64 frames = bytes / (qint64(bps) * channels);
    std::vector<float> out(size_t(frames) * 2);
    auto sample = [&](qint64 frame, int ch) -> float {
        const char *p = data + (frame * channels + ch) * bps;
        switch (format.sampleFormat()) {
        case QAudioFormat::UInt8:
            return (float(*reinterpret_cast<const quint8 *>(p)) - 128.f) / 128.f;
        case QAudioFormat::Int16: {
            qint16 v;
            std::memcpy(&v, p, 2);
            return v / 32768.f;
        }
        case QAudioFormat::Int32: {
            qint32 v;
            std::memcpy(&v, p, 4);
            return float(v / 2147483648.0);
        }
        case QAudioFormat::Float: {
            float v;
            std::memcpy(&v, p, 4);
            return v;
        }
        default:
            return 0.f;
        }
    };
    for (qint64 f = 0; f < frames; ++f) {
        const float l = sample(f, 0);
        const float r = channels > 1 ? sample(f, 1) : l;
        out[size_t(f) * 2] = l;
        out[size_t(f) * 2 + 1] = r;
    }
    return out;
}

void LinearResampler::setRates(int from, int to)
{
    if (from == m_from && to == m_to)
        return;
    m_from = qMax(1, from);
    m_to = qMax(1, to);
    m_pos = 0;
}

std::vector<float> LinearResampler::process(const std::vector<float> &in)
{
    if (m_from == m_to)
        return in;
    const size_t frames = in.size() / 2;
    const double step = double(m_from) / m_to;
    std::vector<float> out;
    out.reserve(size_t(frames / step) + 4);
    // m_pos : position dans le bloc d'entrée, l'indice -1 étant la dernière trame du bloc précédent.
    const double last = double(frames) - 1;
    while (frames > 0 && m_pos <= last) {
        const int i0 = int(std::floor(m_pos));
        const double t = m_pos - i0;
        for (int ch = 0; ch < 2; ++ch) {
            const float a = i0 < 0 ? m_last[ch] : in[size_t(i0) * 2 + ch];
            const float b = i0 + 1 <= int(last) ? in[size_t(i0 + 1) * 2 + ch] : a;
            out.push_back(float(a + (b - a) * t));
        }
        m_pos += step;
    }
    if (frames > 0) {
        m_last[0] = in[(frames - 1) * 2];
        m_last[1] = in[(frames - 1) * 2 + 1];
        m_pos -= double(frames);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Filtres
// ---------------------------------------------------------------------------
QVariantMap FilterInstance::toMap() const
{
    return {{"id", id}, {"type", type}, {"name", name}, {"enabled", enabled}, {"settings", settings}};
}

FilterInstance FilterInstance::fromMap(const QVariantMap &m)
{
    FilterInstance f;
    f.id = m.value("id").toString();
    if (f.id.isEmpty())
        f.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    f.type = m.value("type").toString();
    f.name = m.value("name").toString();
    f.enabled = m.value("enabled", true).toBool();
    f.settings = m.value("settings").toMap();
    return f;
}

QList<FilterTypeInfo> audioFilterTypes()
{
    return {{"gain", QObject::tr("Gain"), true},
            {"gate", QObject::tr("Porte de bruit"), true},
            {"expander", QObject::tr("Expandeur (réduction de bruit)"), true},
            {"compressor", QObject::tr("Compresseur"), true},
            {"limiter", QObject::tr("Limiteur"), true},
            {"eq3", QObject::tr("Égaliseur 3 bandes"), true},
            {"highpass", QObject::tr("Filtre passe-haut"), true},
            {"lowpass", QObject::tr("Filtre passe-bas"), true},
            {"polarity", QObject::tr("Inverser la polarité"), true}};
}

PropertyList audioFilterProperties(const QString &type)
{
    using P = Property;
    if (type == QLatin1String("gain"))
        return {P::slider("db", QObject::tr("Gain"), 0, -30, 30, 0.1, "dB")};
    if (type == QLatin1String("gate"))
        return {P::slider("close", QObject::tr("Seuil de fermeture"), -32, -96, 0, 0.1, "dB"),
                P::slider("open", QObject::tr("Seuil d'ouverture"), -26, -96, 0, 0.1, "dB"),
                P::integer("attack", QObject::tr("Attaque"), 25, 0, 10000, "ms"),
                P::integer("hold", QObject::tr("Maintien"), 200, 0, 10000, "ms"),
                P::integer("release", QObject::tr("Relâchement"), 150, 0, 10000, "ms")};
    if (type == QLatin1String("expander"))
        return {P::slider("ratio", QObject::tr("Ratio"), 2, 1, 20, 0.1, ":1"),
                P::slider("threshold", QObject::tr("Seuil"), -40, -60, 0, 0.1, "dB"),
                P::integer("attack", QObject::tr("Attaque"), 10, 1, 100, "ms"),
                P::integer("release", QObject::tr("Relâchement"), 50, 1, 1000, "ms"),
                P::slider("output", QObject::tr("Gain de sortie"), 0, -32, 32, 0.1, "dB")};
    if (type == QLatin1String("compressor"))
        return {P::slider("ratio", QObject::tr("Ratio"), 10, 1, 32, 0.1, ":1"),
                P::slider("threshold", QObject::tr("Seuil"), -18, -60, 0, 0.1, "dB"),
                P::integer("attack", QObject::tr("Attaque"), 6, 1, 500, "ms"),
                P::integer("release", QObject::tr("Relâchement"), 60, 1, 1000, "ms"),
                P::slider("output", QObject::tr("Gain de sortie"), 0, -32, 32, 0.1, "dB")};
    if (type == QLatin1String("limiter"))
        return {P::slider("threshold", QObject::tr("Seuil"), -6, -60, 0, 0.1, "dB"),
                P::integer("release", QObject::tr("Relâchement"), 60, 1, 1000, "ms")};
    if (type == QLatin1String("eq3"))
        return {P::slider("low", QObject::tr("Graves (250 Hz)"), 0, -20, 20, 0.1, "dB"),
                P::slider("mid", QObject::tr("Médiums (1 kHz)"), 0, -20, 20, 0.1, "dB"),
                P::slider("high", QObject::tr("Aigus (4 kHz)"), 0, -20, 20, 0.1, "dB")};
    if (type == QLatin1String("highpass"))
        return {P::integer("freq", QObject::tr("Fréquence de coupure"), 80, 20, 2000, "Hz")};
    if (type == QLatin1String("lowpass"))
        return {P::integer("freq", QObject::tr("Fréquence de coupure"), 12000, 1000, 20000, "Hz")};
    if (type == QLatin1String("polarity"))
        return {P::info(QObject::tr("Inverse la phase du signal (utile quand deux micros s'annulent)."))};
    return {};
}

namespace {

double coeff(double ms, int rate)
{
    if (ms <= 0)
        return 0;
    return std::exp(-1.0 / (ms * 0.001 * rate));
}

class GainFilter : public AudioFilter
{
public:
    void configure(const QVariantMap &s, int) override { m_gain = dbToLinear(float(s.value("db", 0).toDouble())); }
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames * 2; ++i)
            x[i] *= m_gain;
    }

private:
    float m_gain = 1;
};

class PolarityFilter : public AudioFilter
{
public:
    void configure(const QVariantMap &, int) override {}
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames * 2; ++i)
            x[i] = -x[i];
    }
};

// Porte de bruit façon OBS : ouverture au-dessus d'un seuil, fermeture sous un second seuil.
class GateFilter : public AudioFilter
{
public:
    void configure(const QVariantMap &s, int rate) override
    {
        m_open = dbToLinear(float(s.value("open", -26).toDouble()));
        m_close = dbToLinear(float(s.value("close", -32).toDouble()));
        const double attack = qMax(1.0, s.value("attack", 25).toDouble());
        const double release = qMax(1.0, s.value("release", 150).toDouble());
        m_attackStep = float(1.0 / (attack * 0.001 * rate));
        m_releaseStep = float(1.0 / (release * 0.001 * rate));
        m_holdFrames = int(s.value("hold", 200).toDouble() * 0.001 * rate);
        m_envDecay = float(coeff(10, rate));
    }
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames; ++i) {
            const float in = std::max(std::fabs(x[i * 2]), std::fabs(x[i * 2 + 1]));
            m_env = std::max(in, m_env * m_envDecay);
            if (m_env >= m_open) {
                m_isOpen = true;
                m_held = 0;
            } else if (m_env < m_close && m_isOpen) {
                if (++m_held > m_holdFrames)
                    m_isOpen = false;
            }
            if (m_isOpen)
                m_level = std::min(1.f, m_level + m_attackStep);
            else
                m_level = std::max(0.f, m_level - m_releaseStep);
            x[i * 2] *= m_level;
            x[i * 2 + 1] *= m_level;
        }
    }
    float level() const { return m_level; }

private:
    float m_open = 0.05f, m_close = 0.025f, m_attackStep = 0.001f, m_releaseStep = 0.001f, m_envDecay = 0.99f;
    int m_holdFrames = 0, m_held = 0;
    float m_env = 0, m_level = 0;
    bool m_isOpen = false;
};

// Compresseur / expandeur / limiteur : suiveur d'enveloppe en dB et réduction de gain.
class DynamicsFilter : public AudioFilter
{
public:
    enum Mode { Compressor, Expander, Limiter };
    explicit DynamicsFilter(Mode mode) : m_mode(mode) {}
    void configure(const QVariantMap &s, int rate) override
    {
        m_ratio = float(qMax(1.0, s.value("ratio", m_mode == Expander ? 2.0 : 10.0).toDouble()));
        m_threshold = float(s.value("threshold", m_mode == Limiter ? -6.0 : (m_mode == Expander ? -40.0 : -18.0)).toDouble());
        const double attack = m_mode == Limiter ? 0.5 : s.value("attack", m_mode == Expander ? 10 : 6).toDouble();
        m_attack = float(coeff(attack, rate));
        m_release = float(coeff(s.value("release", m_mode == Expander ? 50 : 60).toDouble(), rate));
        m_output = dbToLinear(float(s.value("output", 0).toDouble()));
    }
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames; ++i) {
            const float in = std::max(std::fabs(x[i * 2]), std::fabs(x[i * 2 + 1]));
            const float c = in > m_env ? m_attack : m_release;
            m_env = c * m_env + (1 - c) * in;
            const float envDb = linearToDb(m_env);
            float gainDb = 0;
            if (m_mode == Expander) {
                if (envDb < m_threshold)
                    gainDb = std::max(-60.f, (envDb - m_threshold) * (m_ratio - 1));
            } else if (envDb > m_threshold) {
                const float slope = m_mode == Limiter ? 1.f : 1.f - 1.f / m_ratio;
                gainDb = -(envDb - m_threshold) * slope;
            }
            float g = dbToLinear(gainDb) * m_output;
            if (m_mode == Limiter) {
                // Sécurité : aucun échantillon ne dépasse le seuil.
                const float ceiling = dbToLinear(m_threshold);
                if (in * g > ceiling)
                    g = ceiling / std::max(in, 1e-9f);
            }
            m_lastGain = g;
            x[i * 2] *= g;
            x[i * 2 + 1] *= g;
        }
    }

private:
    Mode m_mode;
    float m_ratio = 10, m_threshold = -18, m_attack = 0, m_release = 0, m_output = 1, m_env = 0, m_lastGain = 1;
};

class EqFilter : public AudioFilter
{
public:
    void configure(const QVariantMap &s, int rate) override
    {
        m_low.set(Biquad::LowShelf, rate, 250, 0.707, s.value("low", 0).toDouble());
        m_mid.set(Biquad::Peak, rate, 1000, 0.8, s.value("mid", 0).toDouble());
        m_high.set(Biquad::HighShelf, rate, 4000, 0.707, s.value("high", 0).toDouble());
    }
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < 2; ++ch) {
                float v = x[i * 2 + ch];
                v = m_low.process(v, ch);
                v = m_mid.process(v, ch);
                v = m_high.process(v, ch);
                x[i * 2 + ch] = v;
            }
    }

private:
    Biquad m_low, m_mid, m_high;
};

class PassFilter : public AudioFilter
{
public:
    explicit PassFilter(bool high) : m_high(high) {}
    void configure(const QVariantMap &s, int rate) override
    {
        const double f = s.value("freq", m_high ? 80 : 12000).toDouble();
        m_q.set(m_high ? Biquad::HighPass : Biquad::LowPass, rate, qBound(10.0, f, rate * 0.45), 0.707, 0);
    }
    void process(float *x, int frames) override
    {
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < 2; ++ch)
                x[i * 2 + ch] = m_q.process(x[i * 2 + ch], ch);
    }

private:
    bool m_high;
    Biquad m_q;
};

} // namespace

std::unique_ptr<AudioFilter> createAudioFilter(const QString &type)
{
    if (type == QLatin1String("gain"))
        return std::make_unique<GainFilter>();
    if (type == QLatin1String("gate"))
        return std::make_unique<GateFilter>();
    if (type == QLatin1String("compressor"))
        return std::make_unique<DynamicsFilter>(DynamicsFilter::Compressor);
    if (type == QLatin1String("expander"))
        return std::make_unique<DynamicsFilter>(DynamicsFilter::Expander);
    if (type == QLatin1String("limiter"))
        return std::make_unique<DynamicsFilter>(DynamicsFilter::Limiter);
    if (type == QLatin1String("eq3"))
        return std::make_unique<EqFilter>();
    if (type == QLatin1String("highpass"))
        return std::make_unique<PassFilter>(true);
    if (type == QLatin1String("lowpass"))
        return std::make_unique<PassFilter>(false);
    if (type == QLatin1String("polarity"))
        return std::make_unique<PolarityFilter>();
    return nullptr;
}

void AudioFilterChain::update(const QList<FilterInstance> &filters, int sampleRate)
{
    // Garde l'état des filtres inchangés (enveloppes, mémoires des biquads).
    std::vector<Entry> next;
    for (const FilterInstance &f : filters) {
        if (!f.enabled)
            continue;
        auto it = std::find_if(m_filters.begin(), m_filters.end(),
                               [&](const Entry &e) { return e.id == f.id && e.type == f.type && e.filter; });
        Entry e;
        e.id = f.id;
        e.type = f.type;
        e.settings = f.settings;
        if (it != m_filters.end() && sampleRate == m_rate) {
            e.filter = std::move(it->filter);
            if (it->settings != f.settings)
                e.filter->configure(withDefaults(audioFilterProperties(f.type), f.settings), sampleRate);
        } else {
            e.filter = createAudioFilter(f.type);
            if (!e.filter)
                continue;
            e.filter->configure(withDefaults(audioFilterProperties(f.type), f.settings), sampleRate);
        }
        next.push_back(std::move(e));
    }
    m_filters = std::move(next);
    m_rate = sampleRate;
}

void AudioFilterChain::process(float *stereo, int frames)
{
    for (Entry &e : m_filters)
        e.filter->process(stereo, frames);
}

// ---------------------------------------------------------------------------
// Biquad
// ---------------------------------------------------------------------------
void Biquad::set(Kind kind, double rate, double freq, double q, double gainDb)
{
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2 * M_PI * freq / rate;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2 * q);
    double B0, B1, B2, A0, A1, A2;
    switch (kind) {
    case LowShelf: {
        const double s = 2 * std::sqrt(A) * alpha;
        B0 = A * ((A + 1) - (A - 1) * cw + s);
        B1 = 2 * A * ((A - 1) - (A + 1) * cw);
        B2 = A * ((A + 1) - (A - 1) * cw - s);
        A0 = (A + 1) + (A - 1) * cw + s;
        A1 = -2 * ((A - 1) + (A + 1) * cw);
        A2 = (A + 1) + (A - 1) * cw - s;
        break;
    }
    case HighShelf: {
        const double s = 2 * std::sqrt(A) * alpha;
        B0 = A * ((A + 1) + (A - 1) * cw + s);
        B1 = -2 * A * ((A - 1) + (A + 1) * cw);
        B2 = A * ((A + 1) + (A - 1) * cw - s);
        A0 = (A + 1) - (A - 1) * cw + s;
        A1 = 2 * ((A - 1) - (A + 1) * cw);
        A2 = (A + 1) - (A - 1) * cw - s;
        break;
    }
    case Peak:
        B0 = 1 + alpha * A;
        B1 = -2 * cw;
        B2 = 1 - alpha * A;
        A0 = 1 + alpha / A;
        A1 = -2 * cw;
        A2 = 1 - alpha / A;
        break;
    case LowPass:
        B0 = (1 - cw) / 2;
        B1 = 1 - cw;
        B2 = (1 - cw) / 2;
        A0 = 1 + alpha;
        A1 = -2 * cw;
        A2 = 1 - alpha;
        break;
    case HighPass:
    default:
        B0 = (1 + cw) / 2;
        B1 = -(1 + cw);
        B2 = (1 + cw) / 2;
        A0 = 1 + alpha;
        A1 = -2 * cw;
        A2 = 1 - alpha;
        break;
    }
    b0 = B0 / A0;
    b1 = B1 / A0;
    b2 = B2 / A0;
    a1 = A1 / A0;
    a2 = A2 / A0;
}

float Biquad::process(float x, int ch)
{
    // Forme directe transposée II.
    const double y = b0 * x + z1[ch];
    z1[ch] = b1 * x - a1 * y + z2[ch];
    z2[ch] = b2 * x - a2 * y;
    return float(y);
}

void Biquad::reset()
{
    z1[0] = z1[1] = z2[0] = z2[1] = 0;
}

// ---------------------------------------------------------------------------
// Vumètre et retard
// ---------------------------------------------------------------------------
void LevelMeter::setDecay(const QString &speed)
{
    // Vitesses de retombée inspirées des crêtemètres (dB/s).
    if (speed == QLatin1String("slow"))
        m_decayDbPerSec = 8.57;
    else if (speed == QLatin1String("medium"))
        m_decayDbPerSec = 11.76;
    else
        m_decayDbPerSec = 23.53;
}

void LevelMeter::process(const float *x, int frames, int sampleRate)
{
    if (frames <= 0)
        return;
    const double dt = double(frames) / sampleRate;
    for (int ch = 0; ch < 2; ++ch) {
        float peak = 0;
        double sum = 0;
        for (int i = 0; i < frames; ++i) {
            const float v = x[i * 2 + ch];
            peak = std::max(peak, std::fabs(v));
            sum += double(v) * v;
        }
        const float rms = float(std::sqrt(sum / frames));
        // Crête : montée instantanée, retombée progressive.
        const float decayed = dbToLinear(linearToDb(m_levels.peak[ch]) - float(m_decayDbPerSec * dt));
        m_levels.peak[ch] = std::max(peak, decayed);
        m_levels.rms[ch] = 0.7f * m_levels.rms[ch] + 0.3f * rms;
        m_holdAge[ch] += dt;
        if (peak >= m_levels.hold[ch] || m_holdAge[ch] > 1.5) {
            m_levels.hold[ch] = std::max(peak, m_holdAge[ch] > 1.5 ? m_levels.peak[ch] : m_levels.hold[ch]);
            m_holdAge[ch] = 0;
        }
    }
}

void DelayLine::setDelay(int frames)
{
    frames = qMax(0, frames);
    if (frames == m_delay)
        return;
    m_delay = frames;
    m_buffer.assign(size_t(frames) * 2, 0.f);
    m_pos = 0;
}

void DelayLine::process(float *x, int frames)
{
    if (m_delay <= 0)
        return;
    for (int i = 0; i < frames; ++i) {
        for (int ch = 0; ch < 2; ++ch) {
            const float out = m_buffer[size_t(m_pos) * 2 + ch];
            m_buffer[size_t(m_pos) * 2 + ch] = x[i * 2 + ch];
            x[i * 2 + ch] = out;
        }
        m_pos = (m_pos + 1) % m_delay;
    }
}

} // namespace mt::studio
