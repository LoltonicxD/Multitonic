#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QStringList>

#include <functional>

class QProcess;
class QThread;
class QTimer;

namespace mt::studio {

// Lit la sortie brute d'un processus FFmpeg dans un fil dédié : images BGRA de taille fixe,
// ou PCM float stéréo. Relance automatique optionnelle (périphérique débranché, fin de flux…).
class FFmpegReader : public QObject
{
    Q_OBJECT
public:
    struct Config
    {
        QString program;
        QStringList args;
        QSize frameSize;         // vidéo : taille des images (args doivent forcer cette taille)
        bool audio = false;      // sinon vidéo
        bool restart = true;
        int restartDelayMs = 2000;
    };
    using FrameFn = std::function<void(const QImage &)>;
    using AudioFn = std::function<void(const float *, int)>;
    // Appelé à la fin du processus : code, dernières lignes d'erreur, durée de vie (ms).
    using ExitFn = std::function<void(int, const QString &, qint64)>;

    FFmpegReader(FrameFn onFrame, AudioFn onAudio, ExitFn onExit);
    ~FFmpegReader() override;

    void startProcess(const Config &config);
    void stopProcess();

private:
    void launch();
    void readVideo();
    void readAudio();

    FrameFn m_onFrame;
    AudioFn m_onAudio;
    ExitFn m_onExit;
    Config m_config;
    QPointer<QProcess> m_process;
    QTimer *m_restartTimer = nullptr;
    QByteArray m_pending;
    QByteArray m_errors;
    QElapsedTimer m_life;
    bool m_stopping = false;
};

// Possède un fil et un lecteur ; utilisable depuis le fil de l'interface.
class CaptureProcess
{
public:
    CaptureProcess(FFmpegReader::FrameFn onFrame, FFmpegReader::AudioFn onAudio, FFmpegReader::ExitFn onExit);
    ~CaptureProcess();
    void start(const FFmpegReader::Config &config);
    void stop();

private:
    QThread *m_thread = nullptr;
    FFmpegReader *m_reader = nullptr;
};

} // namespace mt::studio
