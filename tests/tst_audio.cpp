#include "core/FFmpeg.h"
#include "core/ToolRegistry.h"
#include "tools/audio/AudioIO.h"
#include "tools/audio/AudioPage.h"
#include "tools/audio/AudioProject.h"
#include "tools/audio/Dsp.h"
#include "tools/audio/Effects.h"
#include "tools/audio/TrackView.h"
#include "tools/audio/WaveformCache.h"

#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace mt::audio;

namespace {

constexpr int kRate = 44100;

Buffer sine(double freq, double seconds, double amp = 0.5, int channels = 1, int rate = kRate)
{
    return dsp::tone(rate, channels, qint64(seconds * rate), dsp::Wave::Sine, freq, amp);
}

double dominantFrequency(const Buffer &b)
{
    const int n = 16384;
    const std::vector<float> s = dsp::spectrum(b, n);
    size_t best = 1;
    for (size_t k = 1; k < s.size(); ++k)
        if (s[k] > s[best])
            best = k;
    return double(best) * b.rate / n;
}

double rmsDb(const Buffer &b)
{
    return dsp::gainToDb(dsp::rms(b));
}

Buffer ramp(qint64 n)
{
    Buffer b = Buffer::silence(kRate, 1, n);
    for (qint64 i = 0; i < n; ++i)
        b.ch[0][size_t(i)] = float(i);
    return b;
}

bool finite(const Buffer &b)
{
    for (const Channel &c : b.ch)
        for (float s : c)
            if (!std::isfinite(s))
                return false;
    return true;
}

Project projectWith(std::initializer_list<qint64> lengths)
{
    Project p;
    p.rate = kRate;
    int i = 0;
    for (qint64 n : lengths)
        p.tracks.push_back(edit::makeTrack(QStringLiteral("T%1").arg(i), ramp(n), i++));
    return p;
}

} // namespace

class TestAudio : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_audio"));
        QStandardPaths::setTestModeEnabled(true);
    }

    // ----- Volume -----

    void gainAndNormalize()
    {
        Buffer b = sine(440, 0.5, 0.25);
        dsp::gain(b, 6.0206);
        QVERIFY(std::abs(dsp::peak(b) - 0.5) < 1e-3);
        dsp::normalize(b, -1, true, false);
        QVERIFY(std::abs(dsp::gainToDb(dsp::peak(b)) + 1) < 0.01);
    }

    void normalizeIndependentChannels()
    {
        Buffer b = sine(440, 0.2, 0.5, 2);
        dsp::gain(b, 0);
        for (float &s : b.ch[1])
            s *= 0.1f;
        dsp::normalize(b, 0, false, true);
        QVERIFY(std::abs(*std::max_element(b.ch[1].begin(), b.ch[1].end()) - 1.f) < 1e-3);
    }

    void fadesStartAndEndAtSilence()
    {
        Buffer b = Buffer::silence(kRate, 1, 1000);
        std::fill(b.ch[0].begin(), b.ch[0].end(), 1.f);
        Buffer in = b, out = b;
        for (auto curve : {dsp::FadeCurve::Linear, dsp::FadeCurve::Logarithmic, dsp::FadeCurve::Exponential, dsp::FadeCurve::SCurve}) {
            in = b;
            out = b;
            dsp::fadeIn(in, curve);
            dsp::fadeOut(out, curve);
            QCOMPARE(in.ch[0].front(), 0.f);
            QVERIFY(std::abs(in.ch[0].back() - 1.f) < 1e-6);
            QVERIFY(std::abs(out.ch[0].front() - 1.f) < 1e-6);
            QCOMPARE(out.ch[0].back(), 0.f);
        }
        Buffer adj = b;
        dsp::adjustableFade(adj, 100, 25, dsp::FadeCurve::Linear);
        QVERIFY(std::abs(adj.ch[0].back() - 0.25f) < 1e-4);
    }

    void loudnessNormalization()
    {
        Buffer b = sine(1000, 3, 0.1, 2);
        const double before = dsp::integratedLoudness(b);
        QVERIFY(before > -40 && before < -10);
        dsp::normalizeLoudness(b, -16);
        QVERIFY2(std::abs(dsp::integratedLoudness(b) + 16) < 0.2, qPrintable(QString::number(dsp::integratedLoudness(b))));
        // Référence ITU-R BS.1770 : un 1 kHz à 0 dBFS fait −3 LUFS sur un canal, 0 LUFS en stéréo.
        QVERIFY(std::abs(dsp::integratedLoudness(sine(1000, 2, 1.0, 2))) < 0.5);
        QVERIFY(std::abs(dsp::integratedLoudness(sine(1000, 2, 1.0, 1)) + 3) < 0.5);
    }

    // ----- Filtres -----

    void lowPassAndHighPass()
    {
        Buffer lowTone = sine(100, 1), highTone = sine(10000, 1);
        Buffer a = lowTone, b = highTone;
        dsp::filter(a, dsp::Biquad::LowPass, 1000, 0.7071, 0, 2);
        dsp::filter(b, dsp::Biquad::LowPass, 1000, 0.7071, 0, 2);
        QVERIFY(std::abs(rmsDb(a) - rmsDb(lowTone)) < 0.5);
        QVERIFY(rmsDb(b) < rmsDb(highTone) - 60);
        Buffer c = lowTone;
        dsp::filter(c, dsp::Biquad::HighPass, 1000, 0.7071, 0, 1);
        QVERIFY(rmsDb(c) < rmsDb(lowTone) - 30);
    }

    void biquadResponse()
    {
        const auto peak = dsp::Biquad::make(dsp::Biquad::Peak, 48000, 1000, 1.41, 6);
        QVERIFY(std::abs(peak.responseDb(48000, 1000) - 6) < 0.05);
        QVERIFY(std::abs(peak.responseDb(48000, 20)) < 0.3);
        const auto shelf = dsp::Biquad::make(dsp::Biquad::LowShelf, 48000, 250, 0.7071, -10);
        QVERIFY(std::abs(shelf.responseDb(48000, 30) + 10) < 0.5);
        QVERIFY(std::abs(shelf.responseDb(48000, 10000)) < 0.3);
    }

    void graphicEqBoostsBand()
    {
        double gains[dsp::kGraphicEqCount] = {0, 0, 0, 0, 0, 12, 0, 0, 0, 0};
        Buffer b = sine(1000, 0.5), ref = b;
        dsp::graphicEq(b, gains);
        QVERIFY(std::abs(rmsDb(b) - rmsDb(ref) - 12) < 0.5);
    }

    void humRemovalKillsMains()
    {
        Buffer hum = sine(50, 2, 0.5);
        Buffer voice = sine(440, 2, 0.5);
        Buffer a = fx::run("hum", hum, {{"mains", 0}});
        Buffer b = fx::run("hum", voice, {{"mains", 0}});
        Buffer steady; // après la mise en route du filtre (très sélectif, donc lent à s'établir)
        steady.rate = kRate;
        steady.ch = {Channel(a.ch[0].begin() + kRate, a.ch[0].end())};
        QVERIFY2(rmsDb(steady) < rmsDb(hum) - 40, qPrintable(QString::number(rmsDb(steady))));
        QVERIFY(std::abs(rmsDb(b) - rmsDb(voice)) < 1);
    }

    // ----- Dynamique -----

    void compressorCurve()
    {
        dsp::Compressor c;
        c.thresholdDb = -20;
        c.ratio = 4;
        c.kneeDb = 0;
        QCOMPARE(dsp::compressorCurve(c, -30), 0.0);
        QVERIFY(std::abs(dsp::compressorCurve(c, 0) + 15) < 1e-9); // 20 dB au-dessus → 5 dB
        c.kneeDb = 6;
        QVERIFY(dsp::compressorCurve(c, -20) < 0 && dsp::compressorCurve(c, -20) > -1);
    }

    void compressorReducesDynamics()
    {
        Buffer loud = sine(440, 1, 0.9), quiet = sine(440, 1, 0.05);
        Buffer b = loud;
        b.ch[0].insert(b.ch[0].end(), quiet.ch[0].begin(), quiet.ch[0].end());
        const double rangeBefore = dsp::gainToDb(0.9) - dsp::gainToDb(0.05);
        dsp::Compressor c;
        c.thresholdDb = -30;
        c.ratio = 8;
        c.autoMakeup = false;
        dsp::compress(b, c);
        Buffer first, second;
        first.rate = second.rate = kRate;
        first.ch = {Channel(b.ch[0].begin() + kRate / 2, b.ch[0].begin() + kRate)};
        second.ch = {Channel(b.ch[0].begin() + kRate + kRate / 2, b.ch[0].end())};
        const double rangeAfter = dsp::gainToDb(dsp::peak(first)) - dsp::gainToDb(dsp::peak(second));
        QVERIFY2(rangeAfter < rangeBefore - 6, qPrintable(QString::number(rangeAfter)));
    }

    void limiterRespectsCeiling()
    {
        Buffer b = sine(220, 1, 1.0, 2);
        dsp::gain(b, 12);
        dsp::limit(b, -1, 50);
        QVERIFY(dsp::gainToDb(dsp::peak(b)) <= -1 + 1e-4);
        QVERIFY(rmsDb(b) > -8);
    }

    void noiseGateSilencesQuietParts()
    {
        Buffer b = sine(440, 1, 0.5);
        Buffer noise = dsp::noise(kRate, 1, kRate, dsp::NoiseColor::White, 0.002);
        b.ch[0].insert(b.ch[0].end(), noise.ch[0].begin(), noise.ch[0].end());
        dsp::noiseGate(b, -40, 60, 1, 50, 50);
        Buffer tail;
        tail.rate = kRate;
        tail.ch = {Channel(b.ch[0].end() - kRate / 2, b.ch[0].end())};
        QVERIFY(dsp::peak(tail) < 1e-4);
        QVERIFY(std::abs(b.ch[0][size_t(kRate / 2)]) <= 0.5f);
        QVERIFY(dsp::peak(b) > 0.45);
    }

    // ----- Réduction de bruit -----

    void noiseReduction()
    {
        const Buffer noiseOnly = dsp::noise(kRate, 1, kRate, dsp::NoiseColor::White, 0.05, 7);
        const dsp::NoiseProfile profile = dsp::noiseProfile(noiseOnly);
        QVERIFY(profile.isValid());
        Buffer signal = sine(440, 2, 0.5);
        const Buffer moreNoise = dsp::noise(kRate, 1, 2 * kRate, dsp::NoiseColor::White, 0.05, 8);
        for (size_t i = 0; i < signal.ch[0].size(); ++i)
            signal.ch[0][i] += moreNoise.ch[0][i];
        Buffer clean = signal;
        dsp::reduceNoise(clean, profile, 24, 6, 3);
        Buffer cleanNoise = noiseOnly;
        dsp::reduceNoise(cleanNoise, profile, 24, 6, 3);
        QVERIFY2(rmsDb(cleanNoise) < rmsDb(noiseOnly) - 12, qPrintable(QString::number(rmsDb(cleanNoise) - rmsDb(noiseOnly))));
        QVERIFY(std::abs(rmsDb(clean) - rmsDb(sine(440, 2, 0.5))) < 1.5);
        QVERIFY(std::abs(dominantFrequency(clean) - 440) < 5);
    }

    // ----- Temps et hauteur -----

    void speedChangesLengthAndPitch()
    {
        const Buffer b = sine(440, 2);
        const Buffer fast = dsp::changeSpeed(b, 2);
        QVERIFY(std::abs(fast.frames() - b.frames() / 2) <= 1);
        QVERIFY(std::abs(dominantFrequency(fast) - 880) < 6);
    }

    void tempoKeepsPitch()
    {
        const Buffer b = sine(440, 2);
        const Buffer slow = dsp::changeTempo(b, 0.5);
        QVERIFY(std::abs(slow.frames() - b.frames() * 2) <= 2);
        QVERIFY(std::abs(dominantFrequency(slow) - 440) < 6);
        const Buffer fast = dsp::changeTempo(b, 1.5);
        QVERIFY(std::abs(double(fast.frames()) - b.frames() / 1.5) <= 2);
        QVERIFY(std::abs(dominantFrequency(fast) - 440) < 6);
        // Pas de trou de volume : le niveau reste celui de l'original.
        QVERIFY(std::abs(rmsDb(fast) - rmsDb(b)) < 1.5);
    }

    void pitchKeepsLength()
    {
        const Buffer b = sine(440, 2, 0.5, 2);
        const Buffer up = dsp::changePitch(b, 12);
        QCOMPARE(up.frames(), b.frames());
        QCOMPARE(up.channels(), 2);
        QVERIFY(std::abs(dominantFrequency(up) - 880) < 10);
        const Buffer down = dsp::changePitch(b, -5);
        QVERIFY(std::abs(dominantFrequency(down) - 440 * std::pow(2, -5 / 12.0)) < 6);
    }

    void convertRate()
    {
        const Buffer b = sine(1000, 1, 0.5, 1, 48000);
        const Buffer c = dsp::convertRate(b, 44100);
        QCOMPARE(c.rate, 44100);
        QVERIFY(std::abs(c.frames() - 44100) <= 1);
        QVERIFY(std::abs(dominantFrequency(c) - 1000) < 4);
    }

    void truncateSilenceAndRepeat()
    {
        Buffer b = sine(440, 0.5);
        Buffer gap = Buffer::silence(kRate, 1, 3 * kRate);
        Buffer tail = sine(440, 0.5);
        b.ch[0].insert(b.ch[0].end(), gap.ch[0].begin(), gap.ch[0].end());
        b.ch[0].insert(b.ch[0].end(), tail.ch[0].begin(), tail.ch[0].end());
        const Buffer t = dsp::truncateSilence(b, -50, 0.5, 0.4);
        QVERIFY(std::abs(t.seconds() - 1.4) < 0.05);
        QCOMPARE(dsp::repeat(tail, 3).frames(), tail.frames() * 4);
    }

    // ----- Ambiance -----

    void reverbAndEchoAddTails()
    {
        Buffer impulse = Buffer::silence(kRate, 2, kRate);
        impulse.ch[0][0] = impulse.ch[1][0] = 1.f;
        Buffer r = impulse;
        dsp::Reverb rv;
        dsp::reverb(r, rv);
        Buffer tail;
        tail.rate = kRate;
        tail.ch = {Channel(r.ch[0].begin() + kRate / 10, r.ch[0].end())};
        QVERIFY(dsp::rms(tail) > 1e-4);
        QVERIFY(finite(r));

        Buffer e = Buffer::silence(kRate, 1, kRate);
        e.ch[0][0] = 1.f;
        dsp::echo(e, 100, 0.5, 0.8);
        QVERIFY(std::abs(e.ch[0][size_t(kRate / 10)] - 0.8f) < 1e-4);
        QVERIFY(std::abs(e.ch[0][size_t(kRate / 5)] - 0.4f) < 1e-4);
    }

    void channelTools()
    {
        Buffer b = Buffer::silence(kRate, 2, 4);
        b.ch[0] = {1, 1, 1, 1};
        b.ch[1] = {0, 0, 0, 0};
        Buffer s = b;
        dsp::swapChannels(s);
        QCOMPARE(s.ch[0][0], 0.f);
        Buffer m = b;
        dsp::toMono(m);
        QCOMPARE(m.channels(), 1);
        QCOMPARE(m.ch[0][0], 0.5f);
        Buffer centered = sine(440, 1, 0.5, 2);
        const Buffer karaoke = fx::run("vocals", centered);
        QVERIFY(rmsDb(karaoke) < rmsDb(centered) - 20);
    }

    // ----- Générateurs -----

    void generators()
    {
        fx::Context ctx;
        ctx.rate = kRate;
        ctx.channels = 2;
        const Buffer t = fx::run("tone", {}, {{"freq", 1000.0}, {"duration", 1.0}}, ctx);
        QCOMPARE(t.channels(), 2);
        QCOMPARE(t.frames(), qint64(kRate));
        QVERIFY(std::abs(dominantFrequency(t) - 1000) < 4);
        ctx.selectionFrames = 12345; // une sélection impose la durée
        QCOMPARE(fx::run("noise", {}, {}, ctx).frames(), qint64(12345));
        QVERIFY(std::abs(dsp::peak(fx::run("noise", {}, {{"amp", 0.3}}, ctx)) - 0.3) < 1e-4);
        ctx.selectionFrames = 0;
        const Buffer d = fx::run("dtmf", {}, {{"digits", QStringLiteral("12#")}, {"tone", 0.1}, {"gap", 0.05}}, ctx);
        QVERIFY(std::abs(d.seconds() - 0.45) < 0.01);
        QCOMPARE(fx::run("silence", {}, {{"duration", 2.0}}, ctx).frames(), qint64(2 * kRate));
    }

    void fftRoundTrip()
    {
        std::vector<std::complex<float>> a(256);
        for (size_t i = 0; i < a.size(); ++i)
            a[i] = float(std::sin(i * 0.3) + 0.25 * std::cos(i * 1.7));
        const auto original = a;
        dsp::fft(a);
        dsp::fft(a, true);
        for (size_t i = 0; i < a.size(); ++i)
            QVERIFY(std::abs(a[i] - original[i]) < 1e-4);
    }

    // Chaque effet du catalogue doit tourner sur du mono et de la stéréo sans produire de NaN.
    void everyEffectRuns()
    {
        dsp::NoiseProfile profile = dsp::noiseProfile(dsp::noise(kRate, 1, kRate / 2, dsp::NoiseColor::Pink, 0.01));
        fx::Context ctx;
        ctx.rate = kRate;
        ctx.noise = &profile;
        for (int channels : {1, 2}) {
            ctx.channels = channels;
            const Buffer in = sine(330, 0.6, 0.4, channels);
            for (const fx::Effect &e : fx::effects()) {
                const Buffer out = fx::run(e.id, in, {}, ctx);
                QVERIFY2(finite(out), qPrintable(e.id));
                QVERIFY2(!out.isEmpty(), qPrintable(e.id));
                if (!e.generator) {
                    QVERIFY2(out.channels() == channels, qPrintable(e.id));
                    if (!e.changesLength)
                        QVERIFY2(out.frames() == in.frames(), qPrintable(e.id));
                }
                for (const fx::Param &p : e.params)
                    QVERIFY2(p.kind != fx::Param::Number || (p.def >= p.min && p.def <= p.max), qPrintable(e.id + '.' + p.key));
            }
        }
        QVERIFY(fx::effects().size() >= 35);
    }

    // ----- Édition -----

    void removeAndInsertRoundTrip()
    {
        Project p = projectWith({1000});
        const Track original = p.tracks[0];
        Clipboard clip;
        edit::cut(p, 200, 500, &clip);
        QCOMPARE(p.tracks[0].length(), qint64(700));
        QCOMPARE((*p.tracks[0].channels[0])[200], 500.f);
        QCOMPARE(clip.length(), qint64(300));
        edit::paste(p, 200, 200, clip);
        QCOMPARE(*p.tracks[0].channels[0], *original.channels[0]);
    }

    void removeBeforeOffsetShiftsTrack()
    {
        Project p = projectWith({100});
        p.tracks[0].offset = 1000;
        edit::remove(p, 100, 300); // entièrement avant la piste
        QCOMPARE(p.tracks[0].offset, qint64(800));
        edit::remove(p, 700, 850); // chevauche le début
        QCOMPARE(p.tracks[0].offset, qint64(700));
        QCOMPARE(p.tracks[0].length(), qint64(50));
        QCOMPARE((*p.tracks[0].channels[0])[0], 50.f);
    }

    void insertBeforeAndAfterTrack()
    {
        Track t = edit::makeTrack("t", ramp(10), 0);
        t.offset = 100;
        edit::insert(t, 50, ramp(5));
        QCOMPARE(t.offset, qint64(50));
        QCOMPARE(t.length(), qint64(5 + 50 + 10));
        QCOMPARE((*t.channels[0])[55], 0.f);
        QCOMPARE((*t.channels[0])[56], 1.f);
        edit::insert(t, t.end() + 10, ramp(3));
        QCOMPARE(t.length(), qint64(65 + 10 + 3));
    }

    void trimSilenceDuplicateSplit()
    {
        Project p = projectWith({1000, 500});
        edit::trim(p, 100, 300);
        QCOMPARE(p.tracks[0].offset, qint64(100));
        QCOMPARE(p.tracks[0].length(), qint64(200));
        QCOMPARE(p.tracks[1].length(), qint64(200));

        Project q = projectWith({1000});
        edit::silence(q, 10, 20);
        QCOMPARE((*q.tracks[0].channels[0])[15], 0.f);
        QCOMPARE((*q.tracks[0].channels[0])[25], 25.f);

        Project d = projectWith({1000});
        edit::duplicate(d, 100, 200);
        QCOMPARE(int(d.tracks.size()), 2);
        QCOMPARE(d.tracks[1].offset, qint64(100));
        QCOMPARE((*d.tracks[1].channels[0])[0], 100.f);

        Project s = projectWith({1000});
        edit::splitToNewTrack(s, 100, 200);
        QCOMPARE(int(s.tracks.size()), 2);
        QCOMPARE((*s.tracks[0].channels[0])[150], 0.f);
        QCOMPARE((*s.tracks[1].channels[0])[50], 150.f);
    }

    void pasteCreatesMissingTracks()
    {
        Project p = projectWith({100, 100});
        const Clipboard clip = edit::copy(p, 0, 50);
        QCOMPARE(int(clip.tracks.size()), 2);
        for (Track &t : p.tracks)
            t.selected = false;
        p.tracks[0].selected = true;
        edit::paste(p, 0, 0, clip);
        QCOMPARE(int(p.tracks.size()), 3);
        QCOMPARE(p.tracks[0].length(), qint64(150));
    }

    void applyWithLengthChange()
    {
        Project p = projectWith({1000});
        edit::apply(p, 100, 300, [](const Buffer &b) { return dsp::repeat(b, 1); });
        QCOMPARE(p.tracks[0].length(), qint64(1200));
        QCOMPARE((*p.tracks[0].channels[0])[300], 100.f);
        QCOMPARE((*p.tracks[0].channels[0])[500], 300.f);
    }

    void unchangedTracksShareMemory()
    {
        Project p = projectWith({1000, 1000});
        const Project snapshot = p;
        p.tracks[0].selected = true;
        p.tracks[1].selected = false;
        edit::silence(p, 0, 10);
        QVERIFY(p.tracks[1].channels[0] == snapshot.tracks[1].channels[0]); // non copié
        QVERIFY(p.tracks[0].channels[0] != snapshot.tracks[0].channels[0]);
        QCOMPARE((*snapshot.tracks[0].channels[0])[5], 5.f); // l'historique n'est pas touché
    }

    void mixHonoursGainPanMuteSolo()
    {
        Project p;
        p.rate = kRate;
        Buffer one = Buffer::silence(kRate, 1, 10);
        std::fill(one.ch[0].begin(), one.ch[0].end(), 0.5f);
        p.tracks.push_back(edit::makeTrack("a", one, 0));
        p.tracks.push_back(edit::makeTrack("b", one, 1));
        Buffer m = edit::mix(p, 0, 10, false, 2);
        QVERIFY(std::abs(m.ch[0][0] - 1.f) < 1e-6);
        p.tracks[1].mute = true;
        m = edit::mix(p, 0, 10, false, 2);
        QVERIFY(std::abs(m.ch[0][0] - 0.5f) < 1e-6);
        p.tracks[1].mute = false;
        p.tracks[1].solo = true;
        p.tracks[1].pan = 1;
        p.tracks[1].gainDb = -6.0206;
        m = edit::mix(p, 0, 10, false, 2);
        QVERIFY(std::abs(m.ch[0][0]) < 1e-6);                        // tout à droite
        QVERIFY(std::abs(m.ch[1][0] - 0.25f * std::sqrt(2.f)) < 1e-3); // −6 dB, loi à puissance constante
    }

    void stereoTools()
    {
        Project p;
        p.rate = kRate;
        p.tracks.push_back(edit::makeTrack("st", sine(440, 0.1, 0.5, 2), 0));
        edit::splitStereo(p);
        QCOMPARE(int(p.tracks.size()), 2);
        QCOMPARE(p.tracks[0].channelCount(), 1);
        edit::makeStereo(p);
        QCOMPARE(int(p.tracks.size()), 1);
        QCOMPARE(p.tracks[0].channelCount(), 2);
        edit::convertToMono(p);
        QCOMPARE(p.tracks[0].channelCount(), 1);
        p.tracks.push_back(edit::makeTrack("b", sine(220, 0.2, 0.5, 1), 1));
        edit::mixAndRender(p);
        QCOMPARE(int(p.tracks.size()), 1);
        QCOMPARE(p.tracks[0].length(), qint64(0.2 * kRate));
    }

    void labelsFollowDeletion()
    {
        Project p = projectWith({1000});
        p.labels.push_back({800, 900, "fin"});
        edit::remove(p, 100, 300);
        QCOMPARE(p.labels[0].start, qint64(600));
        QCOMPARE(p.labels[0].end, qint64(700));
    }

    // ----- Fichiers -----

    void projectFileRoundTrip()
    {
        QTemporaryDir dir;
        Project p = projectWith({1234, 77});
        p.tracks[1].offset = 500;
        p.tracks[1].gainDb = -3;
        p.tracks[1].pan = 0.25;
        p.tracks[1].mute = true;
        p.tracks[0].view = Track::View::Spectrogram;
        p.labels.push_back({10, 20, QStringLiteral("Refrain é")});
        const QString path = dir.filePath("p.mtaudio");
        QVERIFY(saveProject(p, path));
        Project q;
        QVERIFY(loadProject(q, path));
        QCOMPARE(q.rate, p.rate);
        QCOMPARE(int(q.tracks.size()), 2);
        QCOMPARE(*q.tracks[0].channels[0], *p.tracks[0].channels[0]);
        QCOMPARE(q.tracks[1].offset, qint64(500));
        QCOMPARE(q.tracks[1].pan, 0.25);
        QVERIFY(q.tracks[1].mute);
        QVERIFY(q.tracks[0].view == Track::View::Spectrogram);
        QCOMPARE(q.labels[0].text, QStringLiteral("Refrain é"));
        QFile junk(dir.filePath("junk.mtaudio"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("pas un projet");
        junk.close();
        QVERIFY(!loadProject(q, junk.fileName()));
    }

    void wavRoundTrip()
    {
        QTemporaryDir dir;
        const Buffer b = sine(440, 0.25, 0.7, 2);
        for (int bits : {16, 24, 32}) {
            const QString path = dir.filePath(QStringLiteral("t%1.wav").arg(bits));
            QVERIFY(io::writeWav(b, path, bits));
            Buffer r;
            QVERIFY(io::readWav(path, r));
            QCOMPARE(r.rate, b.rate);
            QCOMPARE(r.channels(), 2);
            QCOMPARE(r.frames(), b.frames());
            const float tol = bits == 16 ? 1e-4f : (bits == 24 ? 1e-6f : 0.f);
            for (qint64 i = 0; i < b.frames(); i += 97)
                QVERIFY(std::abs(r.ch[1][size_t(i)] - b.ch[1][size_t(i)]) <= tol);
        }
    }

    void encodeArguments()
    {
        io::ExportOptions o;
        o.format = "mp3";
        o.bitrateKbps = 320;
        o.title = "Titre";
        o.artist = "Moi";
        const QStringList a = io::encodeArguments(o, 44100, 2, "out.mp3");
        QVERIFY(a.join(' ').contains("-c:a libmp3lame -b:a 320k"));
        QVERIFY(a.contains("title=Titre"));
        QVERIFY(a.contains("artist=Moi"));
        QCOMPARE(a.last(), QStringLiteral("out.mp3"));
        o.format = "opus";
        o.bitrateKbps = 0;
        const QStringList b = io::encodeArguments(o, 44100, 2, "out.opus");
        QVERIFY(b.join(' ').contains("-ar 48000")); // Opus impose 48 kHz
        QVERIFY(b.join(' ').contains("-b:a 128k"));
    }

    void ffmpegExportImport_data()
    {
        QTest::addColumn<QString>("format");
        QTest::newRow("wav16") << "wav16";
        QTest::newRow("wav24") << "wav24";
        QTest::newRow("flac") << "flac";
        QTest::newRow("mp3") << "mp3";
        QTest::newRow("ogg") << "ogg";
        QTest::newRow("opus") << "opus";
        QTest::newRow("m4a") << "m4a";
        QTest::newRow("aiff") << "aiff";
    }

    void ffmpegExportImport()
    {
        if (!mt::ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        QFETCH(QString, format);
        QTemporaryDir dir;
        const io::Format *f = io::format(format);
        QVERIFY(f);
        const QString path = dir.filePath("out." + f->extension);
        io::ExportOptions o;
        o.format = format;
        o.title = QStringLiteral("Essai");
        const Buffer b = sine(440, 2, 0.5, 2);
        QString error;
        if (!io::exportFile(b, o, path, &error)) {
            if (error.contains("Unknown encoder") || error.contains("not found"))
                QSKIP(qPrintable("encodeur absent : " + error));
            QFAIL(qPrintable(error));
        }
        Buffer r;
        QVERIFY2(io::importFile(path, kRate, r, &error), qPrintable(error));
        QCOMPARE(r.channels(), 2);
        QVERIFY2(std::abs(r.seconds() - 2) < 0.1, qPrintable(QString::number(r.seconds())));
        QVERIFY(std::abs(dominantFrequency(r) - 440) < 5);
        QVERIFY(std::abs(rmsDb(r) - rmsDb(b)) < 1.5);
    }

    void timeFormatting()
    {
        QCOMPARE(formatTime(83.5), QStringLiteral("1:23.500"));
        QCOMPARE(formatTime(3723.25, 1), QStringLiteral("1:02:03.3"));
        QCOMPARE(parseTime("1:23.5"), 83.5);
        QCOMPARE(parseTime("1:02:03,25"), 3723.25);
        QCOMPARE(parseTime("12"), 12.0);
        QVERIFY(parseTime("abc") < 0);
    }

    // ----- Interface -----

    void waveformSummaryMatchesRaw()
    {
        Buffer b = dsp::noise(kRate, 1, 100000, dsp::NoiseColor::White, 0.8, 3);
        ChannelPtr c = std::make_shared<const Channel>(b.ch[0]);
        const waveform::Column col = waveform::column(c, 1000, 90000);
        const auto [mn, mx] = std::minmax_element(b.ch[0].begin() + 1000, b.ch[0].begin() + 90000);
        QCOMPARE(col.min, *mn);
        QCOMPARE(col.max, *mx);
        QVERIFY(waveform::spectrogram(c, kRate, 0, 200, 64, 48).size() == QSize(64, 48));
    }

    void pageEditAndUndo()
    {
        mt::ToolRegistry::registerBuiltinTools();
        QVERIFY(mt::ToolRegistry::instance().find("audio"));
        AudioPage page;
        page.resize(1300, 800);
        page.show();
        page.importBuffer("Voix", sine(440, 2, 0.25, 2));
        page.importBuffer("Musique", sine(220, 3, 0.25, 1));
        QCOMPARE(int(page.project().tracks.size()), 2);
        page.trackArea()->zoomToFit();
        for (Track &t : page.project().tracks)
            t.selected = true;
        page.trackArea()->setSelection(0, kRate);
        QVERIFY(page.applyEffect("amplify", {{"gain", 6.0206}}));
        const Buffer firstSecond = page.project().tracks[0].extract(0, kRate, kRate);
        QVERIFY(std::abs(dsp::peak(firstSecond) - 0.5) < 1e-3);
        QVERIFY(page.applyEffect("tempo", {{"percent", 200.0}}));
        QVERIFY(std::abs(page.project().tracks[0].length() - qint64(1.5 * kRate)) < 4);
        // Annuler deux fois ramène le son d'origine.
        QTest::keyClick(&page, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(&page, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(page.project().tracks[0].length(), qint64(2 * kRate));
        QVERIFY(std::abs(dsp::peak(page.project().tracks[0].extract(0, kRate, kRate)) - 0.25) < 1e-3);
        const QImage shot = page.grab().toImage();
        QVERIFY(!shot.isNull());
    }
};

QTEST_MAIN(TestAudio)
#include "tst_audio.moc"
