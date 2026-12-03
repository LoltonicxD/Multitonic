#pragma once

#include "tools/studio/Properties.h"

#include <QAudioFormat>
#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QVariantMap>

#include <cmath>
#include <memory>
#include <vector>

namespace mt::studio {

// Conversions de niveau.
inline float dbToLinear(float db) { return db <= -96.f ? 0.f : std::pow(10.f, db / 20.f); }
inline float linearToDb(float v) { return v <= 1e-6f ? -120.f : 20.f * std::log10(v); }

// File circulaire d'échantillons stéréo float entrelacés, partagée entre un fil de capture
// (écriture) et le mixeur (lecture).
class AudioRing
{
public:
    explicit AudioRing(int capacityFrames = 48000 * 2);
    void push(const float *stereo, int frames);
    // Lit jusqu'à « frames » trames ; complète par du silence. Renvoie le nombre de trames réelles.
    int read(float *out, int frames);
    int available() const;
    // Supprime l'excédent au-delà de « keepFrames » (latence bornée).
    void trim(int keepFrames);
    void clear();
    qint64 underruns() const { return m_underruns; }

private:
    mutable QMutex m_mutex;
    std::vector<float> m_data;
    int m_capacity;
    int m_read = 0;
    int m_count = 0;
    qint64 m_underruns = 0;
};

// Convertit des échantillons d'un format Qt quelconque en stéréo float.
std::vector<float> toStereoFloat(const char *data, qint64 bytes, const QAudioFormat &format);

// Rééchantillonnage linéaire stéréo (suffisant pour la voix et le contrôle ; les flux FFmpeg
// arrivent déjà à la bonne fréquence).
class LinearResampler
{
public:
    void setRates(int from, int to);
    std::vector<float> process(const std::vector<float> &stereo);
    bool passthrough() const { return m_from == m_to; }

private:
    int m_from = 48000;
    int m_to = 48000;
    double m_pos = 0;
    float m_last[2] = {0, 0};
};

// ---------------------------------------------------------------------------
// Filtres audio
// ---------------------------------------------------------------------------
struct FilterInstance
{
    QString id;
    QString type;
    QString name;
    bool enabled = true;
    QVariantMap settings;

    QVariantMap toMap() const;
    static FilterInstance fromMap(const QVariantMap &m);
};

struct FilterTypeInfo
{
    QString id;
    QString label;
    bool audio = false;
};
QList<FilterTypeInfo> audioFilterTypes();
PropertyList audioFilterProperties(const QString &type);

// Traitement d'un filtre audio : état conservé entre les blocs.
class AudioFilter
{
public:
    virtual ~AudioFilter() = default;
    virtual void configure(const QVariantMap &settings, int sampleRate) = 0;
    virtual void process(float *stereo, int frames) = 0;
};
std::unique_ptr<AudioFilter> createAudioFilter(const QString &type);

// Chaîne de filtres d'une source ; se reconstruit quand la liste change.
class AudioFilterChain
{
public:
    void update(const QList<FilterInstance> &filters, int sampleRate);
    void process(float *stereo, int frames);
    bool isEmpty() const { return m_filters.empty(); }

private:
    struct Entry
    {
        QString id;
        QString type;
        QVariantMap settings;
        std::unique_ptr<AudioFilter> filter;
    };
    std::vector<Entry> m_filters;
    int m_rate = 0;
};

// Filtre biquad (formules du « Audio EQ Cookbook »).
class Biquad
{
public:
    enum Kind { LowShelf, HighShelf, Peak, LowPass, HighPass };
    void set(Kind kind, double sampleRate, double freq, double q, double gainDb);
    float process(float x, int ch);
    void reset();

private:
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] = {0, 0}, z2[2] = {0, 0};
};

// Vumètre : crête, RMS et maintien de crête par canal (en linéaire).
struct MeterLevels
{
    float peak[2] = {0, 0};
    float rms[2] = {0, 0};
    float hold[2] = {0, 0};
};

class LevelMeter
{
public:
    void setDecay(const QString &speed); // fast, medium, slow
    void process(const float *stereo, int frames, int sampleRate);
    MeterLevels levels() const { return m_levels; }
    void reset() { m_levels = {}; m_holdAge[0] = m_holdAge[1] = 0; }

private:
    MeterLevels m_levels;
    double m_decayDbPerSec = 23.5;
    double m_holdAge[2] = {0, 0};
};

// Ligne à retard (décalage de synchronisation d'une source).
class DelayLine
{
public:
    void setDelay(int frames);
    void process(float *stereo, int frames);

private:
    std::vector<float> m_buffer;
    int m_delay = 0;
    int m_pos = 0;
};

} // namespace mt::studio
