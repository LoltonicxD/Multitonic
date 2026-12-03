#pragma once

#include "tools/audio/AudioProject.h"

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <memory>

class QAudioSink;
class QAudioSource;
class QIODevice;

namespace mt::audio {

class MixSource;

// Lecture (mixage en temps réel de toutes les pistes) et enregistrement depuis un micro.
// Repose sur Qt Multimedia ; sans lui, l'éditeur reste utilisable mais muet.
class AudioEngine : public QObject
{
    Q_OBJECT
public:
    explicit AudioEngine(QObject *parent = nullptr);
    ~AudioEngine() override;

    static bool isSupported();

    struct Device
    {
        QByteArray id;
        QString name;
        bool isDefault = false;
    };
    static QList<Device> outputDevices();
    static QList<Device> inputDevices();
    QByteArray outputDevice() const { return m_outputId; }
    QByteArray inputDevice() const { return m_inputId; }
    void setOutputDevice(const QByteArray &id);
    void setInputDevice(const QByteArray &id);

    // ----- Lecture -----
    // Joue [from, to) du projet (to < 0 : jusqu'à la fin). Le projet est copié (le son est partagé).
    bool play(const Project &project, qint64 from, qint64 to, bool loop);
    // Joue un buffer isolé (aperçu d'un effet).
    bool playBuffer(const Buffer &b);
    void stop();
    bool isPlaying() const;
    qint64 position() const; // échantillons, en temps projet
    void setMasterGain(double db);
    double masterGain() const { return m_masterDb; }
    void setSpeed(double speed);   // vitesse de lecture (la hauteur suit)
    double speed() const { return m_speed; }

    // ----- Enregistrement -----
    // Ouvre le micro ; le son capté est ajouté à « channels » (créés ici, partagés avec la piste).
    bool startRecording(int rate, int channels, QString *error = nullptr);
    void stopRecording();
    bool isRecording() const;
    // Canaux en cours d'enregistrement (grandissent pendant la prise).
    std::vector<std::shared_ptr<Channel>> recordedChannels() const { return m_recorded; }
    int recordingRate() const { return m_recordRate; }
    // Vumètre d'entrée sans enregistrer.
    void startMonitoring();
    void stopMonitoring();
    bool isMonitoring() const;

signals:
    void playbackStarted();
    void playbackStopped();
    void positionChanged(qint64 position);
    void outputLevels(float left, float right);
    void inputLevels(float left, float right);
    void recordingGrew();
    void problem(const QString &message);

private:
    void tick();
    bool openInput(int rate, int channels, bool record, QString *error);
    void closeInput();
    void readInput();

    QByteArray m_outputId, m_inputId;
    double m_masterDb = 0;
    double m_speed = 1;
    QTimer m_ticker;
    QPointer<QAudioSink> m_sink;
    std::unique_ptr<MixSource> m_mix;
    qint64 m_from = 0, m_to = 0;
    bool m_loop = false;
    bool m_previewing = false;
    int m_outRate = 44100;
    int m_projectRate = 44100;

    QPointer<QAudioSource> m_source;
    QIODevice *m_input = nullptr;
    bool m_recording = false;
    int m_recordRate = 44100;
    int m_inputChannels = 2;
    bool m_inputFloat = false;
    std::vector<std::shared_ptr<Channel>> m_recorded;
};

} // namespace mt::audio
