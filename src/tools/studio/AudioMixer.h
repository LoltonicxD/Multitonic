#pragma once

#include "tools/studio/AudioDsp.h"
#include "tools/studio/StudioSettings.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <functional>
#include <memory>

class QAudioSink;
class QIODevice;

namespace mt::studio {

class Source;

// Mixeur : lit le son de chaque source à cadence d'horloge, applique filtres, volume,
// balance et décalage, alimente les 6 pistes de sortie, l'écoute (monitoring) et les vumètres.
class AudioMixer : public QObject
{
    Q_OBJECT
public:
    using SourceProvider = std::function<QList<std::shared_ptr<Source>>()>;
    using ActiveProvider = std::function<QSet<QString>()>;

    explicit AudioMixer(QObject *parent = nullptr);
    ~AudioMixer() override;

    void setProviders(SourceProvider sources, ActiveProvider active);
    void configure(const AudioSettings &audio);
    int sampleRate() const { return m_rate; }
    int channels() const { return m_channels; }

    void start();
    void stop();
    bool isRunning() const { return m_timer.isActive(); }

    // Traite exactement « frames » trames (utilisé par la minuterie et par les tests).
    void processBlock(int frames);

    MeterLevels levels(const QString &sourceId) const;
    MeterLevels masterLevels() const { return m_master.levels(); }
    // Débit total produit (trames) depuis le démarrage.
    qint64 producedFrames() const { return m_produced; }

signals:
    // Un bloc pour chaque piste (1 à 6) : float entrelacés, « channels » canaux.
    void audioBlock(const QVector<QByteArray> &tracks, qint64 startFrame);
    void levelsUpdated();

private:
    void tick();
    void openMonitor();

    struct Channel
    {
        AudioFilterChain chain;
        DelayLine delay;
        LevelMeter meter;
        QString signature;
    };

    SourceProvider m_sources;
    ActiveProvider m_active;
    QHash<QString, std::shared_ptr<Channel>> m_channelsState;
    LevelMeter m_master;
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_produced = 0;
    qint64 m_lastLevels = 0;
    int m_rate = 48000;
    int m_channels = 2;
    QString m_decay = QStringLiteral("fast");
    QString m_monitorDevice = QStringLiteral("default");
    QAudioSink *m_monitor = nullptr;
    QPointer<QIODevice> m_monitorIo;
};

} // namespace mt::studio
