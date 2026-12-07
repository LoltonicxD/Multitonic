#pragma once

#include "tools/studio/OutputArgs.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include <functional>
#include <memory>

class QProcess;
class QTcpServer;
class QTcpSocket;
class QThread;

namespace mt::studio {

class RenderThread;
class AudioMixer;

// Une sortie FFmpeg (diffusion, enregistrement ou relecture) dans son propre fil :
// images brutes sur l'entrée standard, une connexion TCP locale par piste audio.
class OutputSession : public QObject
{
    Q_OBJECT
public:
    using Planner = std::function<OutputPlan(const QString &audioUrl)>;
    OutputSession();
    ~OutputSession() override;

    // À appeler dans le fil de la session.
    void begin(const QString &ffmpeg, const Planner &planner, int frameBytes);
    void onVideo(const QImage &frame, qint64 index);
    void onAudio(const QVector<QByteArray> &tracks, qint64 start);
    void end();
    void setPaused(bool paused) { m_paused = paused; }

signals:
    void started(const QString &displayTarget);
    void statsUpdated(const mt::studio::OutputStats &stats, qint64 skippedFrames);
    void finished(bool ok, const QString &message);
    // Multi-diffusion : la destination n° index (ordre du plan) a décroché, les autres continuent.
    void destinationFailed(int index, const QString &reason);

private:
    void flushAudio(int input);
    QString maskSecrets(QString text) const;

    QProcess *m_process = nullptr;
    QTcpServer *m_server = nullptr;
    QList<QTcpSocket *> m_sockets;
    QList<QByteArray> m_pendingAudio;
    OutputPlan m_plan;
    OutputStats m_stats;
    QByteArray m_progressBuf;
    QByteArray m_errors;
    QByteArray m_errorLine;
    QTimer *m_killTimer = nullptr;
    int m_frameBytes = 0;
    qint64 m_skipped = 0;
    bool m_running = false;
    bool m_ending = false;
    bool m_paused = false;
    bool m_finishedEmitted = false;
};

// Pilote les sorties depuis le fil de l'interface.
class OutputManager : public QObject
{
    Q_OBJECT
public:
    enum Kind { Stream = 0, Record = 1, Replay = 2 };

    OutputManager(RenderThread *render, AudioMixer *mixer, QObject *parent = nullptr);
    ~OutputManager() override;

    bool startStream(const StudioSettings &s, QString *error);
    void stopStream();
    bool startRecord(const StudioSettings &s, QString *error);
    void stopRecord();
    void setRecordPaused(bool paused);
    bool startReplay(const StudioSettings &s, QString *error);
    void stopReplay();
    // Assemble les dernières secondes du tampon dans un fichier ; renvoie son chemin.
    void saveReplay();

    // État de chaque plateforme de la diffusion en cours (ou de la dernière).
    struct DestinationState
    {
        enum State { Connecting, Live, Failed, Stopped };
        QString name;
        QString displayUrl;
        State state = Connecting;
        QString message;
    };
    QList<DestinationState> destinations() const { return m_destinations; }

    bool isActive(Kind k) const;
    bool isReconnecting() const { return m_reconnectTimer.isActive(); }
    bool isRecordPaused() const { return m_recordPaused; }
    qint64 elapsedMs(Kind k) const;
    OutputStats stats(Kind k) const;
    qint64 skippedFrames(Kind k) const;
    QString recordingFile() const { return m_recordFile; }
    QString lastRecording() const { return m_lastRecording; }

signals:
    void stateChanged();
    void message(const QString &text, bool error);
    void recordingSaved(const QString &path);
    void replaySaved(const QString &path);

private:
    struct Handle
    {
        QThread *thread = nullptr;
        OutputSession *session = nullptr;
        QMetaObject::Connection video;
        QMetaObject::Connection audio;
        bool userStop = false;
        bool running = false;
        OutputStats stats;
        qint64 skipped = 0;
        QElapsedTimer clock;
        qint64 pausedMs = 0;
        QElapsedTimer pauseClock;
        QString target;
        StudioSettings settings;
    };
    bool launch(Kind k, const StudioSettings &s, const OutputSession::Planner &planner, const QString &target,
                QString *error);
    void stop(Kind k);
    void onFinished(Kind k, bool ok, const QString &msg);
    void teardown(Kind k);
    void remux(const QString &file);

    RenderThread *m_render;
    AudioMixer *m_mixer;
    Handle m_h[3];
    bool m_recordPaused = false;
    QString m_recordFile;
    QString m_lastRecording;
    QString m_replayDir;
    QTimer m_reconnectTimer;
    int m_retries = 0;
    StudioSettings m_streamSettings;
    QList<DestinationState> m_destinations;
};

} // namespace mt::studio

Q_DECLARE_METATYPE(mt::studio::OutputStats)
