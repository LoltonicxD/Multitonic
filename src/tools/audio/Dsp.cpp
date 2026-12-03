#include "tools/audio/Dsp.h"

#include <QString>

#include <algorithm>
#include <array>
#include <cstring>
#include <cmath>
#include <numeric>
#include <random>

namespace mt::audio {

void Buffer::resize(qint64 frames)
{
    for (Channel &c : ch)
        c.resize(size_t(std::max<qint64>(0, frames)), 0.f);
}

Buffer Buffer::silence(int rate, int channels, qint64 frames)
{
    Buffer b;
    b.rate = rate;
    b.ch.assign(size_t(std::max(1, channels)), Channel(size_t(std::max<qint64>(0, frames)), 0.f));
    return b;
}

namespace dsp {

namespace {

constexpr double kPi = 3.14159265358979323846;

double clampFreq(double rate, double freq)
{
    return std::clamp(freq, 1.0, rate * 0.49);
}

// Mélange de tous les canaux (pour les analyses et la recherche de corrélation).
Channel mixdown(const Buffer &b)
{
    Channel m(size_t(b.frames()), 0.f);
    if (b.ch.empty())
        return m;
    const float k = 1.f / float(b.channels());
    for (const Channel &c : b.ch)
        for (size_t i = 0; i < m.size(); ++i)
            m[i] += c[i] * k;
    return m;
}

double msToCoef(double ms, int rate)
{
    if (ms <= 0)
        return 0;
    return std::exp(-1.0 / (ms * 0.001 * rate));
}

} // namespace

double dbToGain(double db)
{
    return db <= kMinDb ? 0.0 : std::pow(10.0, db / 20.0);
}

double gainToDb(double gain)
{
    return gain <= 0 ? kMinDb : std::max(kMinDb, 20.0 * std::log10(gain));
}

// ---------------------------------------------------------------------------
// Mesures
// ---------------------------------------------------------------------------

double peak(const Buffer &b)
{
    float p = 0;
    for (const Channel &c : b.ch)
        for (float s : c)
            p = std::max(p, std::abs(s));
    return p;
}

double rms(const Buffer &b)
{
    double sum = 0;
    qint64 n = 0;
    for (const Channel &c : b.ch) {
        for (float s : c)
            sum += double(s) * s;
        n += qint64(c.size());
    }
    return n ? std::sqrt(sum / double(n)) : 0;
}

double dcOffset(const Buffer &b)
{
    double sum = 0;
    qint64 n = 0;
    for (const Channel &c : b.ch) {
        sum = std::accumulate(c.begin(), c.end(), sum);
        n += qint64(c.size());
    }
    return n ? sum / double(n) : 0;
}

qint64 clippedSamples(const Buffer &b, float threshold)
{
    qint64 n = 0;
    for (const Channel &c : b.ch)
        for (float s : c)
            n += std::abs(s) >= threshold;
    return n;
}

double integratedLoudness(const Buffer &b)
{
    if (b.isEmpty())
        return kMinDb;
    // Pondération K : étage « tête » (plateau aigu) + passe-haut.
    std::vector<Channel> weighted;
    for (const Channel &c : b.ch) {
        Biquad shelf = Biquad::make(Biquad::HighShelf, b.rate, 1681.97, 0.7072, 3.9998);
        Biquad hp = Biquad::make(Biquad::HighPass, b.rate, 38.135, 0.5003);
        Channel w(c.size());
        for (size_t i = 0; i < c.size(); ++i)
            w[i] = hp.process(shelf.process(c[i]));
        weighted.push_back(std::move(w));
    }
    const qint64 block = qint64(0.4 * b.rate);
    const qint64 step = qint64(0.1 * b.rate);
    if (b.frames() < block)
        return kMinDb;
    std::vector<double> blocks; // puissance de chaque bloc de 400 ms (recouvrement 75 %)
    for (qint64 start = 0; start + block <= b.frames(); start += step) {
        double power = 0;
        for (const Channel &w : weighted) {
            double sum = 0;
            for (qint64 i = start; i < start + block; ++i)
                sum += double(w[size_t(i)]) * w[size_t(i)];
            power += sum / double(block);
        }
        blocks.push_back(power);
    }
    auto loudness = [](double power) { return power > 0 ? -0.691 + 10 * std::log10(power) : kMinDb; };
    auto gatedMean = [&](double gate) {
        double sum = 0;
        int n = 0;
        for (double p : blocks)
            if (loudness(p) > gate) {
                sum += p;
                ++n;
            }
        return n ? sum / n : 0.0;
    };
    const double absolute = gatedMean(-70);
    if (absolute <= 0)
        return kMinDb;
    const double relative = gatedMean(loudness(absolute) - 10);
    return relative > 0 ? loudness(relative) : kMinDb;
}

// ---------------------------------------------------------------------------
// Volume
// ---------------------------------------------------------------------------

void gain(Buffer &b, double db)
{
    const float g = float(dbToGain(db));
    for (Channel &c : b.ch)
        for (float &s : c)
            s *= g;
}

void removeDc(Buffer &b)
{
    for (Channel &c : b.ch) {
        if (c.empty())
            continue;
        const double mean = std::accumulate(c.begin(), c.end(), 0.0) / double(c.size());
        for (float &s : c)
            s -= float(mean);
    }
}

void normalize(Buffer &b, double peakDb, bool dc, bool independentChannels)
{
    if (dc)
        removeDc(b);
    const double target = dbToGain(peakDb);
    if (independentChannels) {
        for (Channel &c : b.ch) {
            float p = 0;
            for (float s : c)
                p = std::max(p, std::abs(s));
            if (p > 0)
                for (float &s : c)
                    s *= float(target / p);
        }
        return;
    }
    const double p = peak(b);
    if (p <= 0)
        return;
    const float g = float(target / p);
    for (Channel &c : b.ch)
        for (float &s : c)
            s *= g;
}

void normalizeLoudness(Buffer &b, double targetLufs)
{
    const double current = integratedLoudness(b);
    if (current <= kMinDb + 1)
        return;
    gain(b, targetLufs - current);
}

float fadeShape(double x, FadeCurve curve)
{
    x = std::clamp(x, 0.0, 1.0);
    switch (curve) {
    case FadeCurve::Linear:
        return float(x);
    case FadeCurve::Logarithmic: // monte vite puis plafonne
        return float(std::sin(x * kPi / 2));
    case FadeCurve::Exponential: // démarre doucement
        return float(x * x * x);
    case FadeCurve::SCurve:
        return float(0.5 - 0.5 * std::cos(x * kPi));
    }
    return float(x);
}

void fadeIn(Buffer &b, FadeCurve curve)
{
    const qint64 n = b.frames();
    for (Channel &c : b.ch)
        for (qint64 i = 0; i < n; ++i)
            c[size_t(i)] *= fadeShape(n > 1 ? double(i) / double(n - 1) : 1.0, curve);
}

void fadeOut(Buffer &b, FadeCurve curve)
{
    const qint64 n = b.frames();
    for (Channel &c : b.ch)
        for (qint64 i = 0; i < n; ++i)
            c[size_t(i)] *= fadeShape(n > 1 ? double(n - 1 - i) / double(n - 1) : 0.0, curve);
}

void adjustableFade(Buffer &b, double startPercent, double endPercent, FadeCurve curve)
{
    const qint64 n = b.frames();
    const double a = startPercent / 100.0, z = endPercent / 100.0;
    for (Channel &c : b.ch)
        for (qint64 i = 0; i < n; ++i) {
            const double x = n > 1 ? double(i) / double(n - 1) : 0.0;
            c[size_t(i)] *= float(a + (z - a) * fadeShape(x, curve));
        }
}

void reverse(Buffer &b)
{
    for (Channel &c : b.ch)
        std::reverse(c.begin(), c.end());
}

void invert(Buffer &b)
{
    for (Channel &c : b.ch)
        for (float &s : c)
            s = -s;
}

void silence(Buffer &b)
{
    for (Channel &c : b.ch)
        std::fill(c.begin(), c.end(), 0.f);
}

// ---------------------------------------------------------------------------
// Canaux
// ---------------------------------------------------------------------------

void toMono(Buffer &b)
{
    if (b.channels() <= 1)
        return;
    Channel m = mixdown(b);
    b.ch.clear();
    b.ch.push_back(std::move(m));
}

void toStereo(Buffer &b)
{
    if (b.channels() == 1)
        b.ch.push_back(b.ch.front());
}

void swapChannels(Buffer &b)
{
    if (b.channels() >= 2)
        std::swap(b.ch[0], b.ch[1]);
}

void pan(Buffer &b, double p)
{
    toStereo(b);
    if (b.channels() < 2)
        return;
    p = std::clamp(p, -1.0, 1.0);
    // Loi à puissance constante, normalisée pour laisser le centre inchangé.
    const double angle = (p + 1) * kPi / 4;
    const float gl = float(std::cos(angle) * std::sqrt(2.0));
    const float gr = float(std::sin(angle) * std::sqrt(2.0));
    for (float &s : b.ch[0])
        s *= gl;
    for (float &s : b.ch[1])
        s *= gr;
}

void removeVocals(Buffer &b, double lowHz, double highHz)
{
    if (b.channels() < 2)
        return;
    // On garde la différence G−D (ce qui n'est pas au centre) et, du centre, seulement
    // les basses et les aigus hors de la bande de la voix.
    const size_t n = size_t(b.frames());
    Buffer low, high;
    low.rate = high.rate = b.rate;
    Channel mid(n);
    for (size_t i = 0; i < n; ++i)
        mid[i] = 0.5f * (b.ch[0][i] + b.ch[1][i]);
    low.ch = {mid};
    high.ch = {mid};
    filter(low, Biquad::LowPass, lowHz, 0.7071, 0, 2);
    filter(high, Biquad::HighPass, highHz, 0.7071, 0, 2);
    for (size_t i = 0; i < n; ++i) {
        const float side = 0.5f * (b.ch[0][i] - b.ch[1][i]);
        const float keep = low.ch[0][i] + high.ch[0][i];
        b.ch[0][i] = keep + side;
        b.ch[1][i] = keep - side;
    }
}

// ---------------------------------------------------------------------------
// Filtres (formules du « Audio EQ Cookbook » de R. Bristow-Johnson)
// ---------------------------------------------------------------------------

Biquad Biquad::make(Type type, double rate, double freq, double q, double gainDb)
{
    Biquad f;
    freq = clampFreq(rate, freq);
    q = std::max(0.05, q);
    const double w0 = 2 * kPi * freq / rate;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2 * q);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double sqA2 = 2 * std::sqrt(A) * alpha;
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (type) {
    case LowPass:
        b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case HighPass:
        b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case BandPass:
        b0 = alpha; b1 = 0; b2 = -alpha;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case Notch:
        b0 = 1; b1 = -2 * cw; b2 = 1;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case AllPass:
        b0 = 1 - alpha; b1 = -2 * cw; b2 = 1 + alpha;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case Peak:
        b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
        break;
    case LowShelf:
        b0 = A * ((A + 1) - (A - 1) * cw + sqA2);
        b1 = 2 * A * ((A - 1) - (A + 1) * cw);
        b2 = A * ((A + 1) - (A - 1) * cw - sqA2);
        a0 = (A + 1) + (A - 1) * cw + sqA2;
        a1 = -2 * ((A - 1) + (A + 1) * cw);
        a2 = (A + 1) + (A - 1) * cw - sqA2;
        break;
    case HighShelf:
        b0 = A * ((A + 1) + (A - 1) * cw + sqA2);
        b1 = -2 * A * ((A - 1) + (A + 1) * cw);
        b2 = A * ((A + 1) + (A - 1) * cw - sqA2);
        a0 = (A + 1) - (A - 1) * cw + sqA2;
        a1 = 2 * ((A - 1) - (A + 1) * cw);
        a2 = (A + 1) - (A - 1) * cw - sqA2;
        break;
    }
    f.b0 = b0 / a0;
    f.b1 = b1 / a0;
    f.b2 = b2 / a0;
    f.a1 = a1 / a0;
    f.a2 = a2 / a0;
    return f;
}

double Biquad::responseDb(double rate, double freq) const
{
    const double w = 2 * kPi * freq / rate;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    const std::complex<double> num = b0 + b1 * z1 + b2 * z2;
    const std::complex<double> den = 1.0 + a1 * z1 + a2 * z2;
    return gainToDb(std::abs(num / den));
}

void filter(Buffer &b, Biquad::Type type, double freq, double q, double gainDb, int stages)
{
    for (Channel &c : b.ch) {
        for (int s = 0; s < std::max(1, stages); ++s) {
            Biquad f = Biquad::make(type, b.rate, freq, q, gainDb);
            for (float &x : c)
                x = f.process(x);
        }
    }
}

const double kGraphicEqBands[kGraphicEqCount] = {31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

void graphicEq(Buffer &b, const double gainsDb[kGraphicEqCount])
{
    for (int i = 0; i < kGraphicEqCount; ++i) {
        if (std::abs(gainsDb[i]) < 0.01 || kGraphicEqBands[i] >= b.rate * 0.49)
            continue;
        filter(b, Biquad::Peak, kGraphicEqBands[i], 1.41, gainsDb[i]);
    }
}

void bassTreble(Buffer &b, double bassDb, double trebleDb, double volumeDb)
{
    if (std::abs(bassDb) > 0.01)
        filter(b, Biquad::LowShelf, 250, 0.7071, bassDb);
    if (std::abs(trebleDb) > 0.01)
        filter(b, Biquad::HighShelf, 4000, 0.7071, trebleDb);
    if (std::abs(volumeDb) > 0.01)
        gain(b, volumeDb);
}

// ---------------------------------------------------------------------------
// Dynamique
// ---------------------------------------------------------------------------

double compressorCurve(const Compressor &c, double in)
{
    const double ratio = std::max(1.0, c.ratio);
    const double knee = std::max(0.0, c.kneeDb);
    const double over = in - c.thresholdDb;
    double out;
    if (2 * over < -knee)
        out = in;
    else if (knee > 0 && 2 * std::abs(over) <= knee)
        out = in + (1 / ratio - 1) * (over + knee / 2) * (over + knee / 2) / (2 * knee);
    else
        out = c.thresholdDb + over / ratio;
    return out - in; // gain (≤ 0)
}

void compress(Buffer &b, const Compressor &c)
{
    const qint64 n = b.frames();
    const double att = msToCoef(c.attackMs, b.rate);
    const double rel = msToCoef(c.releaseMs, b.rate);
    double makeup = c.makeupDb;
    if (c.autoMakeup)
        makeup += -compressorCurve(c, 0) / 2; // compense la moitié de la réduction à 0 dBFS
    double gr = 0; // réduction courante (dB, ≤ 0)
    for (qint64 i = 0; i < n; ++i) {
        float level = 0;
        for (const Channel &ch : b.ch)
            level = std::max(level, std::abs(ch[size_t(i)]));
        const double target = compressorCurve(c, gainToDb(level));
        const double coef = target < gr ? att : rel;
        gr = target + coef * (gr - target);
        const float g = float(dbToGain(gr + makeup));
        for (Channel &ch : b.ch)
            ch[size_t(i)] *= g;
    }
}

void limit(Buffer &b, double ceilingDb, double releaseMs, double lookaheadMs)
{
    const qint64 n = b.frames();
    if (n == 0)
        return;
    const double ceiling = dbToGain(ceilingDb);
    std::vector<float> g(size_t(n), 1.f);
    for (qint64 i = 0; i < n; ++i) {
        float level = 0;
        for (const Channel &ch : b.ch)
            level = std::max(level, std::abs(ch[size_t(i)]));
        if (level > ceiling)
            g[size_t(i)] = float(ceiling / level);
    }
    // Anticipation : le gain descend progressivement avant chaque crête (pas de clic).
    const double look = std::max(1.0, lookaheadMs * 0.001 * b.rate);
    for (qint64 i = n - 2; i >= 0; --i)
        g[size_t(i)] = std::min(g[size_t(i)], float(g[size_t(i + 1)] + 1.0 / look));
    // Relâchement exponentiel.
    const double rel = 1 - msToCoef(std::max(1.0, releaseMs), b.rate);
    for (qint64 i = 1; i < n; ++i) {
        const float prev = g[size_t(i - 1)];
        g[size_t(i)] = std::min(g[size_t(i)], float(prev + (1 - prev) * rel));
    }
    for (Channel &ch : b.ch)
        for (qint64 i = 0; i < n; ++i)
            ch[size_t(i)] = std::clamp(ch[size_t(i)] * g[size_t(i)], float(-ceiling), float(ceiling));
}

void noiseGate(Buffer &b, double thresholdDb, double reductionDb, double attackMs, double holdMs, double releaseMs)
{
    const qint64 n = b.frames();
    const double threshold = dbToGain(thresholdDb);
    const double floorGain = dbToGain(-std::abs(reductionDb));
    const double att = msToCoef(attackMs, b.rate);
    const double rel = msToCoef(releaseMs, b.rate);
    const qint64 hold = qint64(holdMs * 0.001 * b.rate);
    const double envRel = msToCoef(5, b.rate);
    double env = 0, g = floorGain;
    qint64 holdLeft = 0;
    for (qint64 i = 0; i < n; ++i) {
        float level = 0;
        for (const Channel &ch : b.ch)
            level = std::max(level, std::abs(ch[size_t(i)]));
        env = std::max(double(level), env * envRel);
        double target;
        if (env >= threshold) {
            target = 1;
            holdLeft = hold;
        } else if (holdLeft > 0) {
            target = 1;
            --holdLeft;
        } else {
            target = floorGain;
        }
        const double coef = target > g ? att : rel;
        g = target + coef * (g - target);
        for (Channel &ch : b.ch)
            ch[size_t(i)] *= float(g);
    }
}

// ---------------------------------------------------------------------------
// FFT et réduction de bruit
// ---------------------------------------------------------------------------

void fft(std::vector<std::complex<float>> &a, bool inverse)
{
    const size_t n = a.size();
    if (n < 2)
        return;
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * kPi / double(len) * (inverse ? 1 : -1);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (size_t j = 0; j < len / 2; ++j) {
                const std::complex<float> u = a[i + j];
                const std::complex<float> v = a[i + j + len / 2] * std::complex<float>(w);
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto &x : a)
            x /= float(n);
}

std::vector<float> hann(int size)
{
    std::vector<float> w(static_cast<size_t>(std::max(0, size)));
    for (int i = 0; i < size; ++i)
        w[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * kPi * i / size)); // périodique : somme constante en recouvrement
    return w;
}

NoiseProfile noiseProfile(const Buffer &noise, int fftSize)
{
    NoiseProfile p;
    const Channel m = mixdown(noise);
    if (qint64(m.size()) < fftSize)
        return p;
    const std::vector<float> w = hann(fftSize);
    p.fftSize = fftSize;
    p.rate = noise.rate;
    p.magnitude.assign(size_t(fftSize / 2 + 1), 0.f);
    int frames = 0;
    std::vector<std::complex<float>> buf(static_cast<size_t>(fftSize));
    for (size_t start = 0; start + size_t(fftSize) <= m.size(); start += size_t(fftSize / 4)) {
        for (int i = 0; i < fftSize; ++i)
            buf[size_t(i)] = m[start + size_t(i)] * w[size_t(i)];
        fft(buf);
        for (size_t k = 0; k < p.magnitude.size(); ++k)
            p.magnitude[k] += std::abs(buf[k]);
        ++frames;
    }
    for (float &v : p.magnitude)
        v /= float(std::max(1, frames));
    return p;
}

void reduceNoise(Buffer &b, const NoiseProfile &profile, double reductionDb, double sensitivityDb, int smoothingBands)
{
    if (!profile.isValid() || b.isEmpty())
        return;
    const int N = profile.fftSize;
    const int hop = N / 4;
    const size_t bins = size_t(N / 2 + 1);
    const std::vector<float> w = hann(N);
    const float floorGain = float(dbToGain(-std::abs(reductionDb)));
    const float sens = float(dbToGain(sensitivityDb));
    const float windowSum = 1.5f; // Hann² avec un recouvrement de 75 %
    const qint64 n = b.frames();

    for (Channel &c : b.ch) {
        // Marge d'une fenêtre de chaque côté pour traiter les bords comme le reste.
        Channel in(size_t(n + 2 * N), 0.f);
        std::copy(c.begin(), c.end(), in.begin() + N);
        Channel out(in.size(), 0.f);
        std::vector<std::complex<float>> buf(static_cast<size_t>(N));
        std::vector<float> gains(bins), smooth(bins), prev(bins, 1.f);
        for (size_t start = 0; start + size_t(N) <= in.size(); start += size_t(hop)) {
            for (int i = 0; i < N; ++i)
                buf[size_t(i)] = in[start + size_t(i)] * w[size_t(i)];
            fft(buf);
            for (size_t k = 0; k < bins; ++k)
                gains[k] = std::abs(buf[k]) > profile.magnitude[std::min(k, profile.magnitude.size() - 1)] * sens * 1.5f
                               ? 1.f
                               : floorGain;
            // Lissage en fréquence (évite le « bruit musical ») puis dans le temps.
            for (size_t k = 0; k < bins; ++k) {
                const size_t lo = k >= size_t(smoothingBands) ? k - size_t(smoothingBands) : 0;
                const size_t hi = std::min(bins - 1, k + size_t(smoothingBands));
                float s = 0;
                for (size_t j = lo; j <= hi; ++j)
                    s += gains[j];
                smooth[k] = std::max(s / float(hi - lo + 1), prev[k] * 0.5f);
                prev[k] = smooth[k];
            }
            for (size_t k = 0; k < bins; ++k) {
                buf[k] *= smooth[k];
                if (k > 0 && k < size_t(N / 2))
                    buf[size_t(N) - k] = std::conj(buf[k]);
            }
            fft(buf, true);
            for (int i = 0; i < N; ++i)
                out[start + size_t(i)] += buf[size_t(i)].real() * w[size_t(i)] / windowSum;
        }
        std::copy(out.begin() + N, out.begin() + N + n, c.begin());
    }
}

// ---------------------------------------------------------------------------
// Réverbération (algorithme « Freeverb » de Jezar, domaine public)
// ---------------------------------------------------------------------------

namespace {

struct Comb
{
    std::vector<float> buf;
    size_t idx = 0;
    float store = 0;
    float process(float in, float feedback, float damp)
    {
        const float out = buf[idx];
        store = out * (1 - damp) + store * damp;
        buf[idx] = in + store * feedback;
        if (++idx >= buf.size())
            idx = 0;
        return out;
    }
};

struct AllPassDelay
{
    std::vector<float> buf;
    size_t idx = 0;
    float process(float in)
    {
        const float delayed = buf[idx];
        const float out = -in + delayed;
        buf[idx] = in + delayed * 0.5f;
        if (++idx >= buf.size())
            idx = 0;
        return out;
    }
};

} // namespace

void reverb(Buffer &b, const Reverb &r)
{
    if (b.isEmpty())
        return;
    static const int combTuning[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int allpassTuning[4] = {556, 441, 341, 225};
    const int spread = 23;
    const double scale = b.rate / 44100.0;
    std::array<std::array<Comb, 8>, 2> combs;
    std::array<std::array<AllPassDelay, 4>, 2> allpasses;
    for (int side = 0; side < 2; ++side) {
        for (int i = 0; i < 8; ++i)
            combs[size_t(side)][size_t(i)].buf.assign(size_t(std::max(1.0, (combTuning[i] + side * spread) * scale)), 0.f);
        for (int i = 0; i < 4; ++i)
            allpasses[size_t(side)][size_t(i)].buf.assign(size_t(std::max(1.0, (allpassTuning[i] + side * spread) * scale)), 0.f);
    }
    const float feedback = float(0.7 + 0.28 * std::clamp(r.roomSize, 0.0, 1.0));
    const float damp = float(0.4 * std::clamp(r.damping, 0.0, 1.0));
    const float wet = float(dbToGain(r.wetDb) * 3);
    const float dry = float(dbToGain(r.dryDb));
    const float width = float(std::clamp(r.width, 0.0, 1.0));
    const float wet1 = wet * (width / 2 + 0.5f), wet2 = wet * ((1 - width) / 2);
    const size_t preDelay = size_t(std::max(0.0, r.preDelayMs) * 0.001 * b.rate);
    std::vector<float> delay(preDelay + 1, 0.f);
    size_t di = 0;

    const qint64 n = b.frames();
    const bool stereo = b.channels() >= 2;
    for (qint64 i = 0; i < n; ++i) {
        const float inL = b.ch[0][size_t(i)];
        const float inR = stereo ? b.ch[1][size_t(i)] : inL;
        float input = (inL + inR) * 0.015f;
        if (preDelay > 0) {
            const float d = delay[di];
            delay[di] = input;
            di = (di + 1) % delay.size();
            input = d;
        }
        float out[2] = {0, 0};
        for (int side = 0; side < 2; ++side) {
            for (Comb &c : combs[size_t(side)])
                out[side] += c.process(input, feedback, damp);
            for (AllPassDelay &a : allpasses[size_t(side)])
                out[side] = a.process(out[side]);
        }
        const float l = out[0] * wet1 + out[1] * wet2;
        const float rr = out[1] * wet1 + out[0] * wet2;
        if (stereo) {
            b.ch[0][size_t(i)] = inL * dry + l;
            b.ch[1][size_t(i)] = inR * dry + rr;
        } else {
            b.ch[0][size_t(i)] = inL * dry + 0.5f * (l + rr);
        }
    }
}

void echo(Buffer &b, double delayMs, double feedback, double mix)
{
    const size_t d = size_t(std::max(1.0, delayMs * 0.001 * b.rate));
    feedback = std::clamp(feedback, 0.0, 0.98);
    for (Channel &c : b.ch) {
        std::vector<float> line(d, 0.f);
        size_t idx = 0;
        for (float &x : c) {
            const float delayed = line[idx];
            line[idx] = x + delayed * float(feedback);
            idx = (idx + 1) % d;
            x = x + delayed * float(mix);
        }
    }
}

namespace {
float readFrac(const std::vector<float> &line, size_t write, double delay)
{
    const size_t n = line.size();
    double pos = double(write) - delay;
    while (pos < 0)
        pos += double(n);
    const size_t i0 = size_t(pos) % n;
    const size_t i1 = (i0 + 1) % n;
    const float frac = float(pos - std::floor(pos));
    return line[i0] * (1 - frac) + line[i1] * frac;
}
} // namespace

void chorus(Buffer &b, double rateHz, double depthMs, double mix)
{
    const double base = 0.015 * b.rate;
    const double depth = std::max(0.0, depthMs) * 0.001 * b.rate;
    const size_t size = size_t(base + depth + 4);
    for (int c = 0; c < b.channels(); ++c) {
        std::vector<float> line(size, 0.f);
        size_t w = 0;
        const double phase0 = c * kPi / 2; // décalage gauche/droite : effet plus large
        Channel &ch = b.ch[size_t(c)];
        for (size_t i = 0; i < ch.size(); ++i) {
            line[w] = ch[i];
            const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * rateHz * double(i) / b.rate + phase0);
            const float wetS = readFrac(line, w, base + depth * lfo);
            ch[i] = float(ch[i] * (1 - mix * 0.5) + wetS * mix);
            w = (w + 1) % size;
        }
    }
}

void phaser(Buffer &b, double rateHz, double depth, double feedback, int stages, double mix)
{
    stages = std::clamp(stages, 2, 12);
    depth = std::clamp(depth, 0.0, 1.0);
    for (int c = 0; c < b.channels(); ++c) {
        std::vector<double> z(size_t(stages), 0.0);
        double fb = 0;
        Channel &ch = b.ch[size_t(c)];
        for (size_t i = 0; i < ch.size(); ++i) {
            const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * rateHz * double(i) / b.rate + c * kPi / 2);
            const double freq = 200 + depth * lfo * 3000; // balayage 200 Hz – 3,2 kHz
            const double t = std::tan(kPi * freq / b.rate);
            const double a = (t - 1) / (t + 1);
            double x = ch[i] + fb * feedback;
            for (double &s : z) { // passe-tout du premier ordre
                const double y = a * x + s;
                s = x - a * y;
                x = y;
            }
            fb = x;
            ch[i] = float(ch[i] * (1 - mix) + x * mix);
        }
    }
}

void tremolo(Buffer &b, double rateHz, double depthPercent)
{
    const double depth = std::clamp(depthPercent / 100.0, 0.0, 1.0);
    for (Channel &c : b.ch)
        for (size_t i = 0; i < c.size(); ++i) {
            const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * rateHz * double(i) / b.rate);
            c[i] *= float(1 - depth * lfo);
        }
}

void distort(Buffer &b, Distortion kind, double driveDb, double mix, double outputDb)
{
    const double drive = dbToGain(driveDb);
    const double out = dbToGain(outputDb);
    mix = std::clamp(mix, 0.0, 1.0);
    for (Channel &c : b.ch)
        for (float &s : c) {
            const double x = s * drive;
            double y = x;
            switch (kind) {
            case Distortion::Soft:
                y = std::tanh(x);
                break;
            case Distortion::Hard:
                y = std::clamp(x, -1.0, 1.0);
                break;
            case Distortion::Fuzz:
                y = (x >= 0 ? 1 : -1) * (1 - std::exp(-std::abs(x) * 3));
                break;
            case Distortion::Tube: // asymétrique : harmoniques paires
                y = x >= 0 ? std::tanh(x) : std::tanh(x * 0.6) / 0.6 * 0.8;
                break;
            }
            s = float((s * (1 - mix) + y * mix) * out);
        }
}

void bitcrush(Buffer &b, int bits, int downsample)
{
    bits = std::clamp(bits, 1, 24);
    downsample = std::max(1, downsample);
    const float levels = float(1 << (bits - 1));
    for (Channel &c : b.ch) {
        float held = 0;
        for (size_t i = 0; i < c.size(); ++i) {
            if (i % size_t(downsample) == 0)
                held = std::round(c[i] * levels) / levels;
            c[i] = held;
        }
    }
}

// ---------------------------------------------------------------------------
// Temps et hauteur
// ---------------------------------------------------------------------------

Buffer resample(const Buffer &in, double ratio)
{
    Buffer out;
    out.rate = in.rate;
    if (ratio <= 0 || in.isEmpty()) {
        out.ch.assign(size_t(std::max(1, in.channels())), Channel());
        return out;
    }
    Buffer src = in;
    if (ratio < 1) // on accélère : filtre anti-repliement
        filter(src, Biquad::LowPass, in.rate * 0.45 * ratio, 0.7071, 0, 2);
    const qint64 n = in.frames();
    const qint64 outN = std::max<qint64>(1, qint64(std::llround(double(n) * ratio)));
    for (const Channel &c : src.ch) {
        Channel o(static_cast<size_t>(outN));
        for (qint64 i = 0; i < outN; ++i) {
            const double pos = double(i) / ratio;
            const qint64 i1 = qint64(pos);
            const float t = float(pos - double(i1));
            auto at = [&](qint64 k) { return c[size_t(std::clamp<qint64>(k, 0, n - 1))]; };
            const float y0 = at(i1 - 1), y1 = at(i1), y2 = at(i1 + 1), y3 = at(i1 + 2);
            // Interpolation cubique de Catmull-Rom.
            o[size_t(i)] = y1 + 0.5f * t * (y2 - y0 + t * (2 * y0 - 5 * y1 + 4 * y2 - y3 + t * (3 * (y1 - y2) + y3 - y0)));
        }
        out.ch.push_back(std::move(o));
    }
    return out;
}

Buffer changeSpeed(const Buffer &b, double speed)
{
    return resample(b, 1.0 / std::clamp(speed, 0.01, 100.0));
}

Buffer convertRate(const Buffer &b, int newRate)
{
    if (newRate == b.rate || newRate <= 0)
        return b;
    Buffer out = resample(b, double(newRate) / b.rate);
    out.rate = newRate;
    return out;
}

Buffer changeTempo(const Buffer &in, double tempo)
{
    tempo = std::clamp(tempo, 0.05, 20.0);
    if (std::abs(tempo - 1) < 1e-6 || in.isEmpty())
        return in;
    // WSOLA : on recolle des fenêtres de 40 ms en cherchant, autour de la position nominale,
    // le décalage qui prolonge le mieux la fenêtre précédente (pas de « déphasage »).
    const int N = std::max(64, int(0.040 * in.rate)) & ~1;
    const int hs = N / 2;
    const int search = std::max(8, int(0.012 * in.rate));
    const qint64 n = in.frames();
    const qint64 outN = std::max<qint64>(1, qint64(std::llround(double(n) / tempo)));
    const std::vector<float> w = hann(N);
    const Channel mono = mixdown(in);
    auto monoAt = [&](qint64 k) { return k >= 0 && k < n ? mono[size_t(k)] : 0.f; };

    Buffer out;
    out.rate = in.rate;
    out.ch.assign(size_t(in.channels()), Channel(size_t(outN + N), 0.f));
    qint64 prev = 0;
    for (qint64 k = 0; k * hs < outN; ++k) {
        const qint64 nominal = qint64(double(k) * hs * tempo);
        qint64 pos = nominal;
        if (k > 0) {
            const qint64 natural = prev + hs; // continuation naturelle de la fenêtre précédente
            auto score = [&](qint64 cand) {
                double s = 0;
                for (int i = 0; i < hs; i += 4)
                    s += double(monoAt(cand + i)) * monoAt(natural + i);
                return s;
            };
            double best = -1e300;
            qint64 bestPos = nominal;
            for (qint64 cand = nominal - search; cand <= nominal + search; cand += 4) {
                const double s = score(cand);
                if (s > best) {
                    best = s;
                    bestPos = cand;
                }
            }
            for (qint64 cand = bestPos - 3; cand <= bestPos + 3; ++cand) {
                const double s = score(cand);
                if (s > best) {
                    best = s;
                    bestPos = cand;
                }
            }
            pos = bestPos;
        }
        const qint64 o = k * hs;
        for (int c = 0; c < in.channels(); ++c) {
            const Channel &src = in.ch[size_t(c)];
            Channel &dst = out.ch[size_t(c)];
            for (int i = 0; i < N; ++i) {
                const qint64 si = pos + i;
                if (si >= 0 && si < n)
                    dst[size_t(o + i)] += src[size_t(si)] * w[size_t(i)];
            }
        }
        prev = pos;
    }
    // Les premières demi-fenêtres n'ont pas de recouvrement : on rétablit leur niveau.
    for (Channel &c : out.ch) {
        for (int i = 0; i < hs && i < int(c.size()); ++i)
            if (w[size_t(i)] > 1e-3f)
                c[size_t(i)] /= w[size_t(i)];
        c.resize(size_t(outN));
    }
    return out;
}

Buffer changePitch(const Buffer &b, double semitones)
{
    if (std::abs(semitones) < 1e-6)
        return b;
    const double factor = std::pow(2.0, semitones / 12.0);
    // On allonge (ou raccourcit) sans changer la hauteur, puis on rééchantillonne :
    // la durée revient à l'originale et la hauteur est multipliée par « factor ».
    Buffer stretched = changeTempo(b, 1.0 / factor);
    Buffer out = resample(stretched, double(b.frames()) / std::max<qint64>(1, stretched.frames()));
    out.resize(b.frames());
    return out;
}

Buffer truncateSilence(const Buffer &b, double thresholdDb, double minSilence, double keepSilence)
{
    const qint64 n = b.frames();
    const float thr = float(dbToGain(thresholdDb));
    const qint64 minLen = qint64(minSilence * b.rate);
    const qint64 keep = std::min(minLen, qint64(keepSilence * b.rate));
    std::vector<std::pair<qint64, qint64>> cuts; // [début, fin) à supprimer
    qint64 runStart = -1;
    auto close = [&](qint64 end) {
        if (runStart >= 0 && end - runStart >= minLen && end - runStart > keep) {
            const qint64 len = end - runStart;
            const qint64 a = runStart + keep / 2;
            cuts.push_back({a, a + (len - keep)});
        }
        runStart = -1;
    };
    for (qint64 i = 0; i < n; ++i) {
        float level = 0;
        for (const Channel &c : b.ch)
            level = std::max(level, std::abs(c[size_t(i)]));
        if (level < thr) {
            if (runStart < 0)
                runStart = i;
        } else {
            close(i);
        }
    }
    close(n);
    if (cuts.empty())
        return b;
    Buffer out;
    out.rate = b.rate;
    for (const Channel &c : b.ch) {
        Channel o;
        o.reserve(c.size());
        qint64 from = 0;
        for (const auto &[a, z] : cuts) {
            o.insert(o.end(), c.begin() + from, c.begin() + a);
            from = z;
        }
        o.insert(o.end(), c.begin() + from, c.end());
        out.ch.push_back(std::move(o));
    }
    return out;
}

Buffer repeat(const Buffer &b, int times)
{
    Buffer out = b;
    for (Channel &c : out.ch) {
        const Channel once = c;
        for (int i = 0; i < times; ++i)
            c.insert(c.end(), once.begin(), once.end());
    }
    return out;
}

// ---------------------------------------------------------------------------
// Générateurs
// ---------------------------------------------------------------------------

namespace {
double waveAt(Wave wave, double phase) // phase ∈ [0,1)
{
    switch (wave) {
    case Wave::Sine:
        return std::sin(2 * kPi * phase);
    case Wave::Square:
        return phase < 0.5 ? 1 : -1;
    case Wave::Sawtooth:
        return 2 * phase - 1;
    case Wave::Triangle:
        return phase < 0.5 ? 4 * phase - 1 : 3 - 4 * phase;
    }
    return 0;
}
} // namespace

Buffer tone(int rate, int channels, qint64 frames, Wave wave, double freq, double amplitude)
{
    return chirp(rate, channels, frames, wave, freq, freq, amplitude);
}

Buffer chirp(int rate, int channels, qint64 frames, Wave wave, double f0, double f1, double amplitude)
{
    Buffer b = Buffer::silence(rate, channels, frames);
    double phase = 0;
    for (qint64 i = 0; i < frames; ++i) {
        const float v = float(amplitude * waveAt(wave, phase));
        for (Channel &c : b.ch)
            c[size_t(i)] = v;
        const double t = frames > 1 ? double(i) / double(frames - 1) : 0;
        const double f = f0 + (f1 - f0) * t;
        phase += f / rate;
        phase -= std::floor(phase);
    }
    return b;
}

Buffer noise(int rate, int channels, qint64 frames, NoiseColor color, double amplitude, quint32 seed)
{
    Buffer b = Buffer::silence(rate, channels, frames);
    std::mt19937 gen(seed);
    std::uniform_real_distribution<float> dist(-1.f, 1.f);
    for (Channel &c : b.ch) {
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, brown = 0;
        for (float &s : c) {
            const float white = dist(gen);
            switch (color) {
            case NoiseColor::White:
                s = white;
                break;
            case NoiseColor::Pink: { // filtre de Paul Kellet
                b0 = 0.99886 * b0 + white * 0.0555179;
                b1 = 0.99332 * b1 + white * 0.0750759;
                b2 = 0.96900 * b2 + white * 0.1538520;
                b3 = 0.86650 * b3 + white * 0.3104856;
                b4 = 0.55000 * b4 + white * 0.5329522;
                b5 = -0.7616 * b5 - white * 0.0168980;
                s = float((b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.11);
                b6 = white * 0.115926;
                break;
            }
            case NoiseColor::Brown:
                brown = (brown + 0.02 * white) / 1.02;
                s = float(brown * 3.5);
                break;
            }
        }
        // Mise au niveau demandé (crête).
        float p = 0;
        for (float s : c)
            p = std::max(p, std::abs(s));
        if (p > 0)
            for (float &s : c)
                s *= float(amplitude) / p;
    }
    return b;
}

Buffer dtmf(int rate, int channels, const QString &digits, double toneSeconds, double gapSeconds, double amplitude)
{
    static const char keys[] = "123A456B789C*0#D";
    static const double rows[4] = {697, 770, 852, 941};
    static const double cols[4] = {1209, 1336, 1477, 1633};
    const qint64 toneLen = qint64(toneSeconds * rate), gapLen = qint64(gapSeconds * rate);
    Buffer out = Buffer::silence(rate, channels, 0);
    for (const QChar ch : digits) {
        const char *k = std::strchr(keys, ch.toUpper().toLatin1());
        if (!k || !*k)
            continue;
        const int idx = int(k - keys);
        const double fr = rows[idx / 4], fc = cols[idx % 4];
        for (Channel &c : out.ch) {
            const size_t start = c.size();
            c.resize(start + size_t(toneLen + gapLen), 0.f);
            for (qint64 i = 0; i < toneLen; ++i) {
                const double t = double(i) / rate;
                const double env = std::min({1.0, i / (0.005 * rate), (toneLen - i) / (0.005 * rate)});
                c[start + size_t(i)] = float(amplitude * env * 0.5 * (std::sin(2 * kPi * fr * t) + std::sin(2 * kPi * fc * t)));
            }
        }
    }
    return out;
}

std::vector<float> spectrum(const Buffer &b, int fftSize)
{
    std::vector<float> out(size_t(fftSize / 2 + 1), float(kMinDb));
    const Channel m = mixdown(b);
    if (m.empty())
        return out;
    const std::vector<float> w = hann(fftSize);
    const float wsum = std::accumulate(w.begin(), w.end(), 0.f);
    std::vector<double> acc(out.size(), 0.0);
    std::vector<std::complex<float>> buf(static_cast<size_t>(fftSize));
    int frames = 0;
    for (size_t start = 0; frames == 0 || start + size_t(fftSize) <= m.size(); start += size_t(fftSize / 2)) {
        for (int i = 0; i < fftSize; ++i) {
            const size_t k = start + size_t(i);
            buf[size_t(i)] = (k < m.size() ? m[k] : 0.f) * w[size_t(i)];
        }
        fft(buf);
        for (size_t k = 0; k < acc.size(); ++k)
            acc[k] += double(std::norm(buf[k]));
        ++frames;
        if (start + size_t(fftSize) >= m.size())
            break;
    }
    for (size_t k = 0; k < out.size(); ++k)
        out[k] = float(gainToDb(std::sqrt(acc[k] / frames) * 2 / wsum));
    return out;
}

} // namespace dsp
} // namespace mt::audio
