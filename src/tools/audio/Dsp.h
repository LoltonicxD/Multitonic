#pragma once

#include <QtGlobal>

#include <complex>
#include <vector>

// Traitement du signal de l'éditeur audio : tout est calculé en mémoire, en flottants
// 32 bits, sans dépendance externe. Les fonctions travaillent sur un Buffer
// (canaux séparés) et sont toutes déterministes, ce qui les rend faciles à tester.
namespace mt::audio {

using Channel = std::vector<float>;

struct Buffer
{
    int rate = 44100;
    std::vector<Channel> ch;

    int channels() const { return int(ch.size()); }
    qint64 frames() const { return ch.empty() ? 0 : qint64(ch.front().size()); }
    double seconds() const { return rate > 0 ? double(frames()) / rate : 0; }
    bool isEmpty() const { return frames() == 0; }
    void resize(qint64 frames);

    static Buffer silence(int rate, int channels, qint64 frames);
};

namespace dsp {

constexpr double kMinDb = -144.0;
double dbToGain(double db);
double gainToDb(double gain);

// ----- Mesures -----
double peak(const Buffer &b);                    // linéaire, tous canaux
double rms(const Buffer &b);                     // linéaire, tous canaux
double dcOffset(const Buffer &b);                // moyenne
qint64 clippedSamples(const Buffer &b, float threshold = 0.999f);
// Sonie intégrée ITU-R BS.1770 (pondération K, portes absolue et relative), en LUFS.
// Renvoie kMinDb si le signal est trop court ou silencieux.
double integratedLoudness(const Buffer &b);

// ----- Volume -----
void gain(Buffer &b, double db);
void normalize(Buffer &b, double peakDb, bool removeDc, bool independentChannels);
void normalizeLoudness(Buffer &b, double targetLufs);
void removeDc(Buffer &b);

enum class FadeCurve { Linear, Logarithmic, Exponential, SCurve };
float fadeShape(double x, FadeCurve curve); // x ∈ [0,1] → gain ∈ [0,1]
void fadeIn(Buffer &b, FadeCurve curve = FadeCurve::Linear);
void fadeOut(Buffer &b, FadeCurve curve = FadeCurve::Linear);
// Fondu progressif : le gain passe de startPercent à endPercent.
void adjustableFade(Buffer &b, double startPercent, double endPercent, FadeCurve curve);

void reverse(Buffer &b);
void invert(Buffer &b);
void silence(Buffer &b);

// ----- Canaux -----
void toMono(Buffer &b);
void toStereo(Buffer &b);
void swapChannels(Buffer &b);
void pan(Buffer &b, double pan);                 // -1 (gauche) … +1 (droite)
void removeVocals(Buffer &b, double lowHz, double highHz); // supprime le centre dans une bande

// ----- Filtres -----
struct Biquad
{
    enum Type { LowPass, HighPass, BandPass, Notch, Peak, LowShelf, HighShelf, AllPass };

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    static Biquad make(Type type, double rate, double freq, double q, double gainDb = 0);
    float process(float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return float(y);
    }
    void reset() { z1 = z2 = 0; }
    // Réponse en amplitude (dB) à une fréquence donnée.
    double responseDb(double rate, double freq) const;
};

// Filtre appliqué à tout le buffer. « stages » cascade le filtre (pente ×2, ×3…).
void filter(Buffer &b, Biquad::Type type, double freq, double q, double gainDb = 0, int stages = 1);

// Égaliseur graphique : une bande par fréquence de kGraphicEqBands.
constexpr int kGraphicEqCount = 10;
extern const double kGraphicEqBands[kGraphicEqCount];
void graphicEq(Buffer &b, const double gainsDb[kGraphicEqCount]);
void bassTreble(Buffer &b, double bassDb, double trebleDb, double volumeDb);

// ----- Dynamique -----
struct Compressor
{
    double thresholdDb = -18;
    double ratio = 4;
    double attackMs = 10;
    double releaseMs = 150;
    double kneeDb = 6;
    double makeupDb = 0;
    bool autoMakeup = true;
};
// Gain (dB) appliqué par le calculateur de gain à un niveau d'entrée (dB). Exposé pour les tests.
double compressorCurve(const Compressor &c, double inputDb);
void compress(Buffer &b, const Compressor &c);
void limit(Buffer &b, double ceilingDb, double releaseMs, double lookaheadMs = 5);
void noiseGate(Buffer &b, double thresholdDb, double reductionDb, double attackMs, double holdMs, double releaseMs);

// ----- Réduction de bruit (soustraction spectrale) -----
struct NoiseProfile
{
    int fftSize = 0;
    int rate = 0;
    std::vector<float> magnitude; // moyenne du bruit par fréquence
    bool isValid() const { return fftSize > 0 && !magnitude.empty(); }
};
NoiseProfile noiseProfile(const Buffer &noise, int fftSize = 2048);
void reduceNoise(Buffer &b, const NoiseProfile &profile, double reductionDb, double sensitivityDb, int smoothingBands);

// ----- Effets temporels -----
struct Reverb
{
    double roomSize = 0.75;   // 0 – 1
    double damping = 0.5;     // 0 – 1
    double wetDb = -8;
    double dryDb = 0;
    double width = 1;         // 0 – 1
    double preDelayMs = 10;
};
void reverb(Buffer &b, const Reverb &r);
void echo(Buffer &b, double delayMs, double feedback, double mix);
void chorus(Buffer &b, double rateHz, double depthMs, double mix);
void phaser(Buffer &b, double rateHz, double depth, double feedback, int stages, double mix);
void tremolo(Buffer &b, double rateHz, double depthPercent);
enum class Distortion { Soft, Hard, Fuzz, Tube };
void distort(Buffer &b, Distortion kind, double driveDb, double mix, double outputDb);
void bitcrush(Buffer &b, int bits, int downsample);

// ----- Temps et hauteur -----
// Rééchantillonnage d'un rapport quelconque (longueur de sortie = longueur × ratio).
Buffer resample(const Buffer &b, double ratio);
// Changement de vitesse façon platine : la hauteur suit (speed 2 = deux fois plus vite, une octave plus haut).
Buffer changeSpeed(const Buffer &b, double speed);
// Tempo sans changer la hauteur (WSOLA) : tempo 2 = deux fois plus court.
Buffer changeTempo(const Buffer &b, double tempo);
// Hauteur sans changer la durée.
Buffer changePitch(const Buffer &b, double semitones);
Buffer convertRate(const Buffer &b, int newRate);

// Raccourcit les silences plus longs que minSilence à maxSilence secondes.
Buffer truncateSilence(const Buffer &b, double thresholdDb, double minSilence, double keepSilence);
Buffer repeat(const Buffer &b, int times);

// ----- Générateurs -----
enum class Wave { Sine, Square, Sawtooth, Triangle };
enum class NoiseColor { White, Pink, Brown };
Buffer tone(int rate, int channels, qint64 frames, Wave wave, double freq, double amplitude);
Buffer chirp(int rate, int channels, qint64 frames, Wave wave, double freqStart, double freqEnd, double amplitude);
Buffer noise(int rate, int channels, qint64 frames, NoiseColor color, double amplitude, quint32 seed = 1);
Buffer dtmf(int rate, int channels, const QString &digits, double toneSeconds, double gapSeconds, double amplitude);

// ----- Analyse -----
void fft(std::vector<std::complex<float>> &data, bool inverse = false); // taille puissance de 2
std::vector<float> hann(int size);
// Spectre moyen (dB) d'un buffer, fftSize/2 + 1 valeurs.
std::vector<float> spectrum(const Buffer &b, int fftSize);

} // namespace dsp
} // namespace mt::audio
