#pragma once

#include "tools/editor/EditProject.h"
#include "tools/editor/Subtitles.h"

#include <QFile>
#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

namespace mt::editor {

// Téléchargement d'un modèle de reconnaissance vocale (fichier .part renommé à la fin).
class ModelDownloader : public QObject
{
    Q_OBJECT
public:
    explicit ModelDownloader(QObject *parent = nullptr);
    ~ModelDownloader() override;
    void start(const subtitles::Model &model);
    void cancel();
    bool isRunning() const;

signals:
    void progress(qint64 received, qint64 total);
    void finished(const QString &path);
    void failed(const QString &message);

private:
    QNetworkAccessManager *m_net;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QFile> m_file;
    QString m_target;
};

struct RecognitionOptions
{
    QString modelPath;
    QString language;       // vide = détection automatique
    bool translate = false; // traduire en anglais
    int maxChars = 42;      // longueur maximale d'une réplique
    int threads = 0;        // 0 = automatique
};

struct RecognitionResult
{
    QVector<subtitles::Segment> segments;
    QString language;       // langue détectée ou choisie
    QString error;
};

// Reconnaissance vocale hors ligne (whisper.cpp) sur un son mono 16 kHz. Bloquant : à lancer
// dans un fil d'exécution séparé. « progress » reçoit 0 – 100, « abort » interrompt le calcul.
RecognitionResult transcribe(const QVector<float> &pcm16k, const RecognitionOptions &options,
                             const std::function<void(int)> &progress = {}, const std::atomic_bool *abort = nullptr);

// Sous-titrage d'un montage : extraction du son de toute la timeline (FFmpeg), puis reconnaissance
// en arrière-plan. Les minutages renvoyés sont ceux de la timeline.
class SpeechRecognizer : public QObject
{
    Q_OBJECT
public:
    explicit SpeechRecognizer(QObject *parent = nullptr);
    ~SpeechRecognizer() override;

    // La reconnaissance vocale est-elle compilée dans l'application ?
    static bool isAvailable();

    void start(const EditProject &project, const RecognitionOptions &options);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progress(int percent, const QString &stage);
    void finished(const mt::editor::RecognitionResult &result);
    void failed(const QString &message);

private:
    void runRecognition(const QByteArray &raw);
    void finish();

    RecognitionOptions m_options;
    QPointer<QProcess> m_process;
    QByteArray m_audio;
    double m_duration = 0;
    std::shared_ptr<std::atomic_bool> m_abort;
    QFutureWatcher<RecognitionResult> *m_watcher = nullptr;
    bool m_running = false;
};

} // namespace mt::editor

Q_DECLARE_METATYPE(mt::editor::RecognitionResult)
