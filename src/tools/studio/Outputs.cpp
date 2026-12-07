#include "tools/studio/Outputs.h"

#include "core/FFmpeg.h"
#include "tools/studio/AudioMixer.h"
#include "tools/studio/Compositor.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <algorithm>

namespace mt::studio {

// ===========================================================================
// OutputSession
// ===========================================================================
OutputSession::OutputSession()
{
    static const int registered = qRegisterMetaType<mt::studio::OutputStats>("mt::studio::OutputStats");
    Q_UNUSED(registered)
}

OutputSession::~OutputSession()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

void OutputSession::begin(const QString &ffmpeg, const Planner &planner, int frameBytes)
{
    m_frameBytes = frameBytes;
    auto fail = [this](const QString &msg) {
        if (!m_finishedEmitted) {
            m_finishedEmitted = true;
            emit finished(false, msg);
        }
    };
    if (ffmpeg.isEmpty()) {
        fail(tr("FFmpeg est introuvable : indiquez son dossier dans les paramètres de Multitonic."));
        return;
    }
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        fail(tr("Impossible d'ouvrir le canal audio local : %1").arg(m_server->errorString()));
        return;
    }
    const QString url = QStringLiteral("tcp://127.0.0.1:%1").arg(m_server->serverPort());
    m_plan = planner(url);
    if (!m_plan.ok()) {
        fail(m_plan.error);
        return;
    }
    for (int i = 0; i < m_plan.tracks.size(); ++i)
        m_pendingAudio.append(QByteArray());
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (m_server->hasPendingConnections()) {
            QTcpSocket *s = m_server->nextPendingConnection();
            // FFmpeg ouvre ses entrées dans l'ordre : la n-ième connexion est la n-ième piste.
            if (m_sockets.size() >= m_plan.tracks.size()) {
                s->close();
                s->deleteLater();
                continue;
            }
            s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            m_sockets.append(s);
            flushAudio(m_sockets.size() - 1);
        }
    });

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_progressBuf += m_process->readAllStandardOutput();
        int nl;
        bool block = false;
        while ((nl = m_progressBuf.indexOf('\n')) >= 0) {
            block |= parseProgressLine(m_progressBuf.left(nl), m_stats);
            m_progressBuf.remove(0, nl + 1);
        }
        if (block)
            emit statsUpdated(m_stats, m_skipped);
    });
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray chunk = m_process->readAllStandardError();
        m_errors += chunk;
        if (m_errors.size() > 16000)
            m_errors = m_errors.right(8000);
        // Multi-diffusion : repérer une plateforme qui décroche pendant que les autres continuent.
        if (m_plan.destinations.size() > 1) {
            m_errorLine += chunk;
            int nl;
            while ((nl = m_errorLine.indexOf('\n')) >= 0) {
                const QString line = QString::fromUtf8(m_errorLine.left(nl)).trimmed();
                m_errorLine.remove(0, nl + 1);
                QString reason;
                const int idx = parseTeeFailure(line, &reason);
                if (idx >= 0)
                    emit destinationFailed(idx, maskSecrets(reason));
            }
            if (m_errorLine.size() > 8000)
                m_errorLine.clear();
        }
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_running = false;
        if (m_killTimer)
            m_killTimer->stop();
        QStringList lines = QString::fromUtf8(m_errors).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        // Ne pas afficher la clé de flux dans les messages.
        for (QString &l : lines)
            l = maskSecrets(l);
        const QString tail = lines.mid(qMax(0, lines.size() - 4)).join(QLatin1Char('\n')).trimmed();
        const bool ok = status == QProcess::NormalExit && code == 0;
        if (!m_finishedEmitted) {
            m_finishedEmitted = true;
            emit finished(ok, ok ? QString() : (tail.isEmpty() ? tr("FFmpeg s'est arrêté (code %1).").arg(code) : tail));
        }
    });
    m_process->start(ffmpeg, m_plan.args);
    if (!m_process->waitForStarted(10000)) {
        fail(tr("Impossible de lancer FFmpeg."));
        return;
    }
    m_running = true;
    emit started(m_plan.displayTarget);
}

QString OutputSession::maskSecrets(QString text) const
{
    for (const PlannedDestination &d : m_plan.destinations) {
        if (!d.url.isEmpty() && d.url != d.displayUrl) {
            text.replace(teeEscape(d.url), d.displayUrl);
            text.replace(d.url, d.displayUrl);
        }
    }
    if (!m_plan.target.isEmpty() && m_plan.target != m_plan.displayTarget)
        text.replace(m_plan.target, m_plan.displayTarget);
    return text;
}

void OutputSession::flushAudio(int input)
{
    if (input < 0 || input >= m_sockets.size() || input >= m_pendingAudio.size())
        return;
    if (!m_pendingAudio[input].isEmpty()) {
        m_sockets[input]->write(m_pendingAudio[input]);
        m_pendingAudio[input].clear();
    }
}

void OutputSession::onVideo(const QImage &frame, qint64)
{
    if (!m_running || m_ending || m_paused || !m_process)
        return;
    if (frame.sizeInBytes() != m_frameBytes || frame.bytesPerLine() != frame.width() * 4) {
        ++m_skipped;
        return;
    }
    // Encodeur trop lent : on saute l'image plutôt que d'accumuler de la mémoire.
    if (m_process->bytesToWrite() > qint64(m_frameBytes) * 8) {
        ++m_skipped;
        return;
    }
    m_process->write(reinterpret_cast<const char *>(frame.constBits()), m_frameBytes);
}

void OutputSession::onAudio(const QVector<QByteArray> &tracks, qint64)
{
    if (!m_running || m_ending || m_paused)
        return;
    for (int i = 0; i < m_plan.tracks.size(); ++i) {
        const int t = m_plan.tracks.at(i) - 1;
        if (t < 0 || t >= tracks.size())
            continue;
        if (i < m_sockets.size()) {
            m_sockets[i]->write(tracks.at(t));
        } else if (m_pendingAudio[i].size() < 32 * 1024 * 1024) {
            m_pendingAudio[i] += tracks.at(t);
        }
    }
}

void OutputSession::end()
{
    if (m_ending)
        return;
    m_ending = true;
    if (!m_process || m_process->state() == QProcess::NotRunning) {
        if (!m_finishedEmitted) {
            m_finishedEmitted = true;
            emit finished(true, QString());
        }
        return;
    }
    // Fin de flux sur toutes les entrées : FFmpeg termine proprement le fichier.
    m_process->closeWriteChannel();
    for (QTcpSocket *s : std::as_const(m_sockets)) {
        s->flush();
        s->disconnectFromHost();
    }
    if (m_server)
        m_server->close();
    m_killTimer = new QTimer(this);
    m_killTimer->setSingleShot(true);
    connect(m_killTimer, &QTimer::timeout, this, [this] {
        if (m_process && m_process->state() != QProcess::NotRunning)
            m_process->kill();
    });
    m_killTimer->start(20000);
}

// ===========================================================================
// OutputManager
// ===========================================================================
OutputManager::OutputManager(RenderThread *render, AudioMixer *mixer, QObject *parent)
    : QObject(parent), m_render(render), m_mixer(mixer)
{
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this] {
        QString err;
        ++m_retries;
        emit message(tr("Reconnexion au serveur de diffusion (essai %1)…").arg(m_retries), false);
        if (!startStream(m_streamSettings, &err)) {
            emit message(err, true);
            emit stateChanged();
        }
    });
    m_replayDir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                      .filePath(QStringLiteral("MultitonicReplay-%1").arg(QCoreApplication::applicationPid()));
}

OutputManager::~OutputManager()
{
    m_reconnectTimer.stop();
    for (int k = 0; k < 3; ++k) {
        Handle &h = m_h[k];
        if (!h.thread)
            continue;
        QObject::disconnect(h.video);
        QObject::disconnect(h.audio);
        OutputSession *s = h.session;
        h.session->disconnect(this);
        // Arrêt propre (le fichier doit rester lisible), avec une attente bornée.
        QMetaObject::invokeMethod(s, [s] { s->end(); }, Qt::BlockingQueuedConnection);
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 8000) {
            bool done = false;
            QMetaObject::invokeMethod(s, [s, &done] {
                const auto procs = s->findChildren<QProcess *>();
                done = procs.isEmpty() || procs.first()->state() == QProcess::NotRunning;
                if (!done)
                    procs.first()->waitForFinished(200);
            }, Qt::BlockingQueuedConnection);
            if (done)
                break;
        }
        QMetaObject::invokeMethod(s, [s] { delete s; }, Qt::BlockingQueuedConnection);
        h.thread->quit();
        h.thread->wait();
        delete h.thread;
    }
    QDir(m_replayDir).removeRecursively();
}

bool OutputManager::isActive(Kind k) const
{
    return m_h[k].thread != nullptr;
}

qint64 OutputManager::elapsedMs(Kind k) const
{
    const Handle &h = m_h[k];
    if (!h.thread || !h.clock.isValid())
        return 0;
    qint64 paused = h.pausedMs;
    if (k == Record && m_recordPaused && h.pauseClock.isValid())
        paused += h.pauseClock.elapsed();
    return h.clock.elapsed() - paused;
}

OutputStats OutputManager::stats(Kind k) const
{
    return m_h[k].stats;
}

qint64 OutputManager::skippedFrames(Kind k) const
{
    return m_h[k].skipped;
}

bool OutputManager::launch(Kind k, const StudioSettings &s, const OutputSession::Planner &planner,
                           const QString &target, QString *error)
{
    if (m_h[k].thread) {
        if (error)
            *error = tr("Cette sortie est déjà active.");
        return false;
    }
    const QString ffmpeg = ffmpeg::ffmpegPath();
    if (ffmpeg.isEmpty()) {
        if (error)
            *error = tr("FFmpeg est introuvable : indiquez son dossier dans les paramètres de Multitonic.");
        return false;
    }
    Handle &h = m_h[k];
    h = Handle();
    h.settings = s;
    h.target = target;
    h.thread = new QThread;
    h.thread->setObjectName(QStringLiteral("StudioOutput"));
    h.session = new OutputSession;
    h.session->moveToThread(h.thread);
    h.thread->start();
    OutputSession *session = h.session;
    connect(session, &OutputSession::started, this, [this, k](const QString &) {
        m_h[k].running = true;
        m_h[k].clock.start();
        emit stateChanged();
    });
    connect(session, &OutputSession::statsUpdated, this, [this, k](const OutputStats &st, qint64 skipped) {
        m_h[k].stats = st;
        m_h[k].skipped = skipped;
        if (k == Stream && st.frames > 0) {
            bool changed = false;
            for (DestinationState &d : m_destinations)
                if (d.state == DestinationState::Connecting) {
                    d.state = DestinationState::Live;
                    changed = true;
                }
            if (changed)
                emit stateChanged();
        }
    });
    if (k == Stream) {
        connect(session, &OutputSession::destinationFailed, this, [this](int index, const QString &reason) {
            if (index < 0 || index >= m_destinations.size())
                return;
            DestinationState &d = m_destinations[index];
            d.state = DestinationState::Failed;
            d.message = reason;
            emit message(tr("%1 : la diffusion a décroché%2. Les autres plateformes continuent ; "
                            "redémarrez le streaming pour la reconnecter.")
                             .arg(d.name, reason.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(reason)),
                         true);
            emit stateChanged();
        });
    }
    connect(session, &OutputSession::finished, this,
            [this, k](bool ok, const QString &msg) { onFinished(k, ok, msg); });
    h.video = connect(m_render, &RenderThread::programFrame, session, &OutputSession::onVideo, Qt::QueuedConnection);
    h.audio = connect(m_mixer, &AudioMixer::audioBlock, session, &OutputSession::onAudio, Qt::QueuedConnection);
    const int frameBytes = s.video.base.width() * s.video.base.height() * 4;
    QMetaObject::invokeMethod(session, [session, ffmpeg, planner, frameBytes] {
        session->begin(ffmpeg, planner, frameBytes);
    }, Qt::QueuedConnection);
    emit stateChanged();
    return true;
}

bool OutputManager::startStream(const StudioSettings &s, QString *error)
{
    // Vérification immédiate de la configuration (clé, serveur, encodeur).
    const OutputPlan check = planStream(s, QStringLiteral("tcp://127.0.0.1:1"));
    if (!check.ok()) {
        if (error)
            *error = check.error;
        return false;
    }
    m_streamSettings = s;
    m_destinations.clear();
    for (const PlannedDestination &d : check.destinations)
        m_destinations.append({d.name, d.displayUrl, DestinationState::Connecting, QString()});
    return launch(Stream, s, [s](const QString &url) { return planStream(s, url); }, check.displayTarget, error);
}

void OutputManager::stopStream()
{
    m_reconnectTimer.stop();
    m_retries = 0;
    stop(Stream);
    emit stateChanged();
}

bool OutputManager::startRecord(const StudioSettings &s, QString *error)
{
    if (!QDir().mkpath(s.record.folder)) {
        if (error)
            *error = tr("Impossible de créer le dossier d'enregistrement : %1").arg(s.record.folder);
        return false;
    }
    const QString file = recordingPath(s, QDateTime::currentDateTime());
    const OutputPlan check = planRecord(s, QStringLiteral("tcp://127.0.0.1:1"), file);
    if (!check.ok()) {
        if (error)
            *error = check.error;
        return false;
    }
    m_recordFile = file;
    m_recordPaused = false;
    return launch(Record, s, [s, file](const QString &url) { return planRecord(s, url, file); }, file, error);
}

void OutputManager::stopRecord()
{
    if (m_recordPaused)
        setRecordPaused(false);
    stop(Record);
}

void OutputManager::setRecordPaused(bool paused)
{
    Handle &h = m_h[Record];
    if (!h.session || paused == m_recordPaused)
        return;
    m_recordPaused = paused;
    if (paused)
        h.pauseClock.start();
    else if (h.pauseClock.isValid())
        h.pausedMs += h.pauseClock.elapsed();
    OutputSession *s = h.session;
    QMetaObject::invokeMethod(s, [s, paused] { s->setPaused(paused); }, Qt::QueuedConnection);
    emit stateChanged();
}

bool OutputManager::startReplay(const StudioSettings &s, QString *error)
{
    QDir(m_replayDir).removeRecursively();
    if (!QDir().mkpath(m_replayDir)) {
        if (error)
            *error = tr("Impossible de créer le dossier temporaire de relecture.");
        return false;
    }
    const QString dir = m_replayDir;
    return launch(Replay, s, [s, dir](const QString &url) { return planReplay(s, url, dir); }, dir, error);
}

void OutputManager::stopReplay()
{
    stop(Replay);
}

void OutputManager::saveReplay()
{
    const Handle &h = m_h[Replay];
    if (!h.thread) {
        emit message(tr("Le tampon de relecture n'est pas actif."), true);
        return;
    }
    QFileInfoList files = QDir(m_replayDir).entryInfoList({QStringLiteral("replay_*.ts")}, QDir::Files, QDir::Time | QDir::Reversed);
    if (files.isEmpty()) {
        emit message(tr("Le tampon de relecture est encore vide."), true);
        return;
    }
    const int keep = h.settings.record.replaySeconds / 2 + 1;
    files = files.mid(qMax(0, files.size() - keep));
    QStringList segs;
    for (const QFileInfo &f : files)
        segs.append(f.absoluteFilePath());
    QDir().mkpath(h.settings.record.folder);
    const QString ext = h.settings.record.format == QLatin1String("mp4") ? QStringLiteral("mp4") : QStringLiteral("mkv");
    const QString out = QDir(h.settings.record.folder)
                            .filePath(tr("Relecture %1.%2")
                                          .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")), ext));
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, out](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st == QProcess::NormalExit && code == 0) {
            emit replaySaved(out);
            emit message(tr("Relecture enregistrée : %1").arg(QFileInfo(out).fileName()), false);
        } else {
            emit message(tr("Échec de l'enregistrement de la relecture : %1")
                             .arg(QString::fromUtf8(p->readAllStandardError()).trimmed()),
                         true);
        }
    });
    p->start(ffmpeg::ffmpegPath(), concatArgs(segs, out));
}

void OutputManager::stop(Kind k)
{
    Handle &h = m_h[k];
    if (!h.thread)
        return;
    h.userStop = true;
    QObject::disconnect(h.video);
    QObject::disconnect(h.audio);
    OutputSession *s = h.session;
    QMetaObject::invokeMethod(s, [s] { s->end(); }, Qt::QueuedConnection);
    emit stateChanged();
}

void OutputManager::teardown(Kind k)
{
    Handle &h = m_h[k];
    if (!h.thread)
        return;
    QObject::disconnect(h.video);
    QObject::disconnect(h.audio);
    OutputSession *s = h.session;
    QThread *t = h.thread;
    s->disconnect(this);
    connect(t, &QThread::finished, s, &QObject::deleteLater);
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    QMetaObject::invokeMethod(s, [t] { t->quit(); }, Qt::QueuedConnection);
    const OutputStats last = h.stats;
    h = Handle();
    h.stats = last;
}

void OutputManager::onFinished(Kind k, bool ok, const QString &msg)
{
    const bool user = m_h[k].userStop;
    const bool wasRunning = m_h[k].running;
    const StudioSettings s = m_h[k].settings;
    const QString target = m_h[k].target;
    teardown(k);

    if (k == Stream) {
        for (DestinationState &d : m_destinations) {
            if (d.state == DestinationState::Failed)
                continue;
            d.state = (user || ok) ? DestinationState::Stopped : DestinationState::Failed;
            if (!user && !ok)
                d.message = msg;
        }
        if (!user && s.advanced.autoReconnect && m_retries < s.advanced.maxRetries && wasRunning) {
            emit message(tr("Diffusion interrompue : %1\nNouvelle tentative dans %2 s.")
                             .arg(msg.isEmpty() ? tr("connexion perdue") : msg)
                             .arg(s.advanced.retryDelaySec),
                         true);
            m_reconnectTimer.start(s.advanced.retryDelaySec * 1000);
        } else if (!user) {
            m_retries = 0;
            emit message(tr("La diffusion s'est arrêtée : %1").arg(msg.isEmpty() ? tr("erreur inconnue") : msg), true);
        } else {
            m_retries = 0;
            emit message(tr("Diffusion terminée."), false);
        }
    } else if (k == Record) {
        m_recordPaused = false;
        const bool exists = QFileInfo(target).size() > 0;
        if (exists) {
            m_lastRecording = target;
            emit recordingSaved(target);
            emit message(ok ? tr("Enregistrement terminé : %1").arg(QFileInfo(target).fileName())
                            : tr("Enregistrement interrompu (%1) ; le fichier a été conservé.").arg(msg),
                         !ok);
            if (s.record.remuxToMp4 && target.endsWith(QLatin1String(".mkv"), Qt::CaseInsensitive))
                remux(target);
        } else {
            emit message(tr("L'enregistrement a échoué : %1").arg(msg), true);
        }
    } else if (!user) {
        emit message(tr("Le tampon de relecture s'est arrêté : %1").arg(msg), true);
    }
    emit stateChanged();
}

void OutputManager::remux(const QString &file)
{
    const QString out = file.left(file.size() - 4) + QStringLiteral(".mp4");
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, out](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st == QProcess::NormalExit && code == 0) {
            emit recordingSaved(out);
            emit message(tr("Copie MP4 créée : %1").arg(QFileInfo(out).fileName()), false);
        } else {
            emit message(tr("La conversion en MP4 a échoué."), true);
        }
    });
    p->start(ffmpeg::ffmpegPath(), remuxArgs(file, out));
}

} // namespace mt::studio
