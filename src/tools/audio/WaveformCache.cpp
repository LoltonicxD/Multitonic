#include "tools/audio/WaveformCache.h"

#include <QColor>
#include <QHash>

#include <algorithm>
#include <cmath>
#include <complex>

namespace mt::audio::waveform {

namespace {

struct Summary
{
    std::weak_ptr<const Channel> source;
    size_t covered = 0; // échantillons déjà résumés (blocs complets)
    std::vector<float> mn, mx, sq;
};

QHash<const Channel *, Summary> &summaries()
{
    static QHash<const Channel *, Summary> cache;
    return cache;
}

Summary &summaryFor(const ChannelPtr &c)
{
    auto &cache = summaries();
    auto it = cache.find(c.get());
    if (it == cache.end() || it->source.expired() || it->source.lock() != c) {
        Summary s;
        s.source = c;
        it = cache.insert(c.get(), s);
    }
    Summary &s = it.value();
    const size_t blocks = c->size() / kBlock;
    if (blocks * kBlock > s.covered) { // calcul (ou extension) des blocs manquants
        const size_t first = s.covered / kBlock;
        s.mn.resize(blocks);
        s.mx.resize(blocks);
        s.sq.resize(blocks);
        const float *d = c->data();
        for (size_t b = first; b < blocks; ++b) {
            float lo = 1e9f, hi = -1e9f, e = 0;
            for (size_t i = b * kBlock; i < (b + 1) * kBlock; ++i) {
                lo = std::min(lo, d[i]);
                hi = std::max(hi, d[i]);
                e += d[i] * d[i];
            }
            s.mn[b] = lo;
            s.mx[b] = hi;
            s.sq[b] = e;
        }
        s.covered = blocks * kBlock;
    }
    return s;
}

} // namespace

Column column(const ChannelPtr &channel, qint64 from, qint64 to)
{
    Column col;
    if (!channel)
        return col;
    const qint64 n = qint64(channel->size());
    from = std::clamp<qint64>(from, 0, n);
    to = std::clamp<qint64>(to, 0, n);
    if (to <= from)
        return col;
    float lo = 1e9f, hi = -1e9f;
    double energy = 0;
    const float *d = channel->data();
    auto raw = [&](qint64 a, qint64 b) {
        for (qint64 i = a; i < b; ++i) {
            lo = std::min(lo, d[i]);
            hi = std::max(hi, d[i]);
            energy += double(d[i]) * d[i];
        }
    };
    if (to - from < 2 * kBlock) {
        raw(from, to);
    } else {
        const Summary &s = summaryFor(channel);
        const qint64 b0 = (from + kBlock - 1) / kBlock, b1 = to / kBlock;
        raw(from, b0 * kBlock);
        for (qint64 b = b0; b < b1 && size_t(b) < s.mn.size(); ++b) {
            lo = std::min(lo, s.mn[size_t(b)]);
            hi = std::max(hi, s.mx[size_t(b)]);
            energy += s.sq[size_t(b)];
        }
        raw(std::min<qint64>(b1, qint64(s.mn.size())) * kBlock, to);
    }
    col.min = lo;
    col.max = hi;
    col.rms = float(std::sqrt(energy / double(to - from)));
    col.valid = true;
    return col;
}

void purge()
{
    auto &cache = summaries();
    for (auto it = cache.begin(); it != cache.end();)
        it = it->source.expired() ? cache.erase(it) : std::next(it);
}

QImage spectrogram(const ChannelPtr &channel, int rate, double first, double spp, int width, int height)
{
    QImage img(std::max(1, width), std::max(1, height), QImage::Format_RGB32);
    img.fill(QColor(8, 8, 20));
    if (!channel || channel->empty() || width <= 0 || height <= 0)
        return img;
    const int N = 1024;
    const std::vector<float> win = dsp::hann(N);
    std::vector<std::complex<float>> buf(N);
    const qint64 n = qint64(channel->size());
    const double fMin = 30, fMax = rate / 2.0;
    // Correspondance ligne → case de fréquence (échelle logarithmique, aigus en haut).
    std::vector<int> rowBin(static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        const double t = 1.0 - double(y) / std::max(1, height - 1);
        const double f = fMin * std::pow(fMax / fMin, t);
        rowBin[size_t(y)] = std::clamp(int(std::lround(f / rate * N)), 1, N / 2);
    }
    // Palette « magma » simplifiée.
    auto color = [](double v) {
        v = std::clamp(v, 0.0, 1.0);
        static const QColor stops[] = {QColor(8, 8, 20), QColor(60, 15, 110), QColor(150, 35, 120),
                                       QColor(235, 90, 70), QColor(252, 200, 90), QColor(255, 250, 220)};
        const double p = v * 5;
        const int i = std::min(4, int(p));
        const double f = p - i;
        const QColor &a = stops[i], &b = stops[i + 1];
        return qRgb(int(a.red() + (b.red() - a.red()) * f), int(a.green() + (b.green() - a.green()) * f),
                    int(a.blue() + (b.blue() - a.blue()) * f));
    };
    const float *d = channel->data();
    std::vector<float> mag(N / 2 + 1);
    for (int x = 0; x < width; ++x) {
        const qint64 centre = qint64(first + (x + 0.5) * spp);
        if (centre < 0 || centre >= n)
            continue;
        for (int i = 0; i < N; ++i) {
            const qint64 k = centre - N / 2 + i;
            buf[size_t(i)] = (k >= 0 && k < n ? d[k] : 0.f) * win[size_t(i)];
        }
        dsp::fft(buf);
        for (int k = 0; k <= N / 2; ++k)
            mag[size_t(k)] = std::abs(buf[size_t(k)]) * 4.f / N;
        for (int y = 0; y < height; ++y) {
            const double db = dsp::gainToDb(mag[size_t(rowBin[size_t(y)])]);
            img.setPixel(x, y, color((db + 100) / 100)); // −100 dB … 0 dB
        }
    }
    return img;
}

} // namespace mt::audio::waveform
