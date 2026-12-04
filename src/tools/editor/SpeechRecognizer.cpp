#include "tools/editor/SpeechRecognizer.h"

#include "core/FFmpeg.h"
#include "tools/editor/RenderGraph.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QCoreApplication>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cstring>

#ifdef MULTITONIC_HAS_WHISPER
#include <whisper.h>
#endif

namespace mt::editor {

// ---------------------------------------------------------------------------
// ModelDownloader
// ---------------------------------------------------------------------------

ModelDownloader::ModelDownloader(QObject *parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {}

ModelDownloader::~ModelDownloader()
{
    cancel();
}

void ModelDownloader::start(const subtitles::Model &model)
{
    cancel();
    QDir().mkpath(subtitles::modelsDirectory());
    m_target = subtitles::modelPath(model);
    m_file = std::make_unique<QFile>(m_target + QStringLiteral(".part"));
    if (!m_file->open(QIODevice::WriteOnly)) {
        const QString path = m_file->fileName();
        m_file.reset();
        emit failed(tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    QNetworkRequest req(QUrl(model.url()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Multitonic/%1").arg(QStringLiteral(MULTITONIC_VERSION)));
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_reply && m_file)
            m_file->write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, &ModelDownloader::progress);
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] {
        reply->deleteLater();
        if (reply != m_reply)
            return;
        m_reply = nullptr;
        if (!m_file)
            return;
        m_file->write(reply->readAll());
        m_file->close();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status >= 400 || m_file->size() < 1024 * 1024) {
            m_file->remove();
            m_file.reset();
            emit failed(reply->error() == QNetworkReply::OperationCanceledError
                            ? tr("Téléchargement annulé.")
                            : tr("Le téléchargement a échoué : %1").arg(reply->errorString()));
            return;
        }
        QFile::remove(m_target);
        const bool ok = m_file->rename(m_target);
        m_file.reset();
        if (ok)
            emit finished(m_target);
        else
            emit failed(tr("Impossible d'enregistrer le modèle dans %1").arg(QDir::toNativeSeparators(m_target)));
    });
}

bool ModelDownloader::isRunning() const
{
    return !m_reply.isNull();
}

void ModelDownloader::cancel()
{
    if (m_reply) {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        r->abort();
        r->deleteLater();
    }
    if (m_file) {
        m_file->close();
        m_file->remove();
        m_file.reset();
    }
}

// ---------------------------------------------------------------------------
// Reconnaissance
// ---------------------------------------------------------------------------

RecognitionResult transcribe(const QVector<float> &pcm, const RecognitionOptions &o,
                             const std::function<void(int)> &progress, const std::atomic_bool *abort)
{
    RecognitionResult r;
#ifdef MULTITONIC_HAS_WHISPER
    if (pcm.isEmpty()) {
        r.error = QObject::tr("Le montage ne contient aucun son.");
        return r;
    }
    if (!QFileInfo(o.modelPath).isFile()) {
        r.error = QObject::tr("Modèle de reconnaissance introuvable : %1").arg(QDir::toNativeSeparators(o.modelPath));
        return r;
    }
    whisper_log_set([](enum ggml_log_level, const char *, void *) {}, nullptr);
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = false;
    const QByteArray modelPath = QFile::encodeName(o.modelPath);
    whisper_context *ctx = whisper_init_from_file_with_params(modelPath.constData(), cparams);
    if (!ctx) {
        r.error = QObject::tr("Impossible de charger le modèle (fichier abîmé ?) : %1")
                      .arg(QDir::toNativeSeparators(o.modelPath));
        return r;
    }

    whisper_full_params p = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    p.beam_search.beam_size = 3;
    const int hw = int(QThread::idealThreadCount());
    p.n_threads = o.threads > 0 ? o.threads : std::clamp(hw - 1, 1, 8);
    p.print_progress = false;
    p.print_realtime = false;
    p.print_special = false;
    p.print_timestamps = false;
    p.translate = o.translate;
    const QByteArray lang = o.language.isEmpty() ? QByteArray("auto") : o.language.toLatin1();
    p.language = lang.constData();
    p.detect_language = false;
    p.token_timestamps = true;
    p.max_len = std::max(8, o.maxChars);
    p.split_on_word = true;
    p.suppress_nst = true;

    struct Callbacks
    {
        const std::function<void(int)> *progress;
        const std::atomic_bool *abort;
    } cb{&progress, abort};
    p.progress_callback = [](whisper_context *, whisper_state *, int value, void *user) {
        auto *c = static_cast<Callbacks *>(user);
        if (*c->progress)
            (*c->progress)(value);
    };
    p.progress_callback_user_data = &cb;
    p.abort_callback = [](void *user) {
        auto *c = static_cast<Callbacks *>(user);
        return c->abort && c->abort->load();
    };
    p.abort_callback_user_data = &cb;

    const int rc = whisper_full(ctx, p, pcm.constData(), int(pcm.size()));
    if (abort && abort->load()) {
        r.error = QObject::tr("Sous-titrage annulé.");
    } else if (rc != 0) {
        r.error = QObject::tr("La reconnaissance vocale a échoué (code %1).").arg(rc);
    } else {
        const int n = whisper_full_n_segments(ctx);
        for (int i = 0; i < n; ++i) {
            subtitles::Segment s;
            s.start = whisper_full_get_segment_t0(ctx, i) * 0.01;
            s.end = whisper_full_get_segment_t1(ctx, i) * 0.01;
            s.text = QString::fromUtf8(whisper_full_get_segment_text(ctx, i)).trimmed();
            if (!s.text.isEmpty())
                r.segments.append(s);
        }
        const int id = whisper_full_lang_id(ctx);
        if (id >= 0)
            r.language = QString::fromLatin1(whisper_lang_str(id));
    }
    whisper_free(ctx);
#else
    Q_UNUSED(pcm)
    Q_UNUSED(o)
    Q_UNUSED(progress)
    Q_UNUSED(abort)
    r.error = QObject::tr("Cette version de Multitonic a été compilée sans reconnaissance vocale.");
#endif
    return r;
}

SpeechRecognizer::SpeechRecognizer(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<RecognitionResult>();
}

SpeechRecognizer::~SpeechRecognizer()
{
    cancel();
    if (m_watcher)
        m_watcher->waitForFinished();
}

bool SpeechRecognizer::isAvailable()
{
#ifdef MULTITONIC_HAS_WHISPER
    return true;
#else
    return false;
#endif
}

void SpeechRecognizer::start(const EditProject &project, const RecognitionOptions &options)
{
    if (m_running)
        return;
    m_options = options;
    QString error;
    const QStringList args = render::speechAudioArguments(project, &error, &m_duration);
    if (args.isEmpty()) {
        emit failed(error);
        return;
    }
    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty()) {
        emit failed(tr("FFmpeg est introuvable : impossible d'extraire le son."));
        return;
    }
    m_running = true;
    m_abort = std::make_shared<std::atomic_bool>(false);
    m_audio.clear();
    emit progress(0, tr("Extraction du son…"));
    auto *process = new QProcess(this);
    m_process = process;
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        m_audio += process->readAllStandardOutput();
        if (m_duration > 0) {
            const double seconds = m_audio.size() / (4.0 * 16000);
            emit progress(int(std::min(10.0, 10 * seconds / m_duration)), tr("Extraction du son…"));
        }
    });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        m_audio += process->readAllStandardOutput();
        const QString err = QString::fromUtf8(process->readAllStandardError()).trimmed();
        process->deleteLater();
        if (!m_running)
            return;
        if (m_abort->load()) {
            m_running = false;
            emit failed(tr("Sous-titrage annulé."));
            return;
        }
        if (code != 0 || status != QProcess::NormalExit) {
            m_running = false;
            emit failed(tr("Impossible d'extraire le son du montage.") + (err.isEmpty() ? QString() : "\n" + err.left(400)));
            return;
        }
        runRecognition(m_audio);
        m_audio.clear();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        process->deleteLater();
        m_running = false;
        emit failed(tr("Impossible de lancer FFmpeg."));
    });
    process->start(program, args);
}

void SpeechRecognizer::runRecognition(const QByteArray &raw)
{
    QVector<float> pcm(raw.size() / int(sizeof(float)));
    if (!pcm.isEmpty())
        std::memcpy(pcm.data(), raw.constData(), size_t(pcm.size()) * sizeof(float));
    emit progress(10, tr("Reconnaissance de la parole…"));
    QPointer<SpeechRecognizer> self(this);
    const auto abort = m_abort;
    const RecognitionOptions options = m_options;
    auto report = [self](int value) {
        QMetaObject::invokeMethod(
            qApp, [self, value] {
                if (self && self->m_running)
                    emit self->progress(10 + value * 90 / 100, tr("Reconnaissance de la parole…"));
            },
            Qt::QueuedConnection);
    };
    if (!m_watcher) {
        m_watcher = new QFutureWatcher<RecognitionResult>(this);
        connect(m_watcher, &QFutureWatcher<RecognitionResult>::finished, this, &SpeechRecognizer::finish);
    }
    m_watcher->setFuture(QtConcurrent::run([pcm, options, report, abort] {
        return transcribe(pcm, options, report, abort.get());
    }));
}

void SpeechRecognizer::finish()
{
    if (!m_running)
        return;
    m_running = false;
    const RecognitionResult r = m_watcher->result();
    if (!r.error.isEmpty())
        emit failed(r.error);
    else
        emit finished(r);
}

void SpeechRecognizer::cancel()
{
    if (m_abort)
        m_abort->store(true);
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
}

} // namespace mt::editor
