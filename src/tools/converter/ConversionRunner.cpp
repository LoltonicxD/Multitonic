#include "tools/converter/ConversionRunner.h"

#include "core/FFmpeg.h"

#include <QFile>

namespace mt {

ConversionRunner::ConversionRunner(QObject *parent) : QObject(parent) {}

ConversionRunner::~ConversionRunner()
{
    if (isRunning()) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

bool ConversionRunner::isRunning() const
{
    return m_process && m_process->state() != QProcess::NotRunning;
}

double ConversionRunner::parseProgressTime(const QByteArray &line)
{
    // ffmpeg écrit out_time_us (et out_time_ms, en microsecondes lui aussi pour
    // des raisons historiques) ainsi que out_time=HH:MM:SS.micro
    if (line.startsWith("out_time_us=") || line.startsWith("out_time_ms=")) {
        bool ok = false;
        const qint64 us = line.mid(line.indexOf('=') + 1).trimmed().toLongLong(&ok);
        return ok && us >= 0 ? us / 1e6 : -1;
    }
    if (line.startsWith("out_time=")) {
        const QList<QByteArray> p = line.mid(9).trimmed().split(':');
        if (p.size() == 3) {
            bool ok1, ok2, ok3;
            const double t = p[0].toDouble(&ok1) * 3600 + p[1].toDouble(&ok2) * 60 + p[2].toDouble(&ok3);
            return ok1 && ok2 && ok3 && t >= 0 ? t : -1;
        }
    }
    return -1;
}

void ConversionRunner::start(const QStringList &ffmpegArgs, double durationSeconds,
                             const QString &outputFile)
{
    if (isRunning())
        return;
    m_buffer.clear();
    m_errors.clear();
    m_output = outputFile;
    m_duration = durationSeconds;
    m_speed = 0;
    m_canceled = false;

    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty()) {
        emit finished(false, tr("FFmpeg est introuvable. Indiquez son dossier dans les Paramètres."));
        return;
    }

    QStringList args = ffmpegArgs;
    // Rapport de progression lisible par machine sur la sortie standard.
    args.insert(args.size() - 1, QStringLiteral("-progress"));
    args.insert(args.size() - 1, QStringLiteral("pipe:1"));
    args.insert(args.size() - 1, QStringLiteral("-nostats"));
    args.insert(args.size() - 1, QStringLiteral("-loglevel"));
    args.insert(args.size() - 1, QStringLiteral("error"));

    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &ConversionRunner::readProgress);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        m_errors += m_process->readAllStandardError();
        if (m_errors.size() > 64 * 1024)
            m_errors = m_errors.right(32 * 1024);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            m_process->deleteLater();
            emit finished(false, tr("Impossible de lancer FFmpeg."));
        }
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readProgress();
        m_process->deleteLater();
        if (m_canceled) {
            QFile::remove(m_output);
            emit finished(false, tr("Annulée"));
            return;
        }
        if (status == QProcess::NormalExit && code == 0) {
            emit progress(1.0, m_speed, 0);
            emit finished(true, {});
            return;
        }
        QString err = QString::fromUtf8(m_errors).trimmed();
        const QStringList lines = err.split('\n', Qt::SkipEmptyParts);
        err = lines.mid(qMax(0, lines.size() - 4)).join('\n');
        if (err.isEmpty())
            err = tr("FFmpeg s'est arrêté avec le code %1.").arg(code);
        QFile::remove(m_output);
        emit finished(false, err);
    });
    if (!m_workingDirectory.isEmpty())
        m_process->setWorkingDirectory(m_workingDirectory);
    m_process->start(program, args);
}

void ConversionRunner::cancel()
{
    if (!isRunning())
        return;
    m_canceled = true;
    m_process->kill();
}

void ConversionRunner::readProgress()
{
    if (!m_process)
        return;
    m_buffer += m_process->readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (line.startsWith("speed=")) {
            QByteArray v = line.mid(6).trimmed();
            if (v.endsWith('x'))
                v.chop(1);
            m_speed = v.toDouble();
            continue;
        }
        const double t = parseProgressTime(line);
        if (t >= 0 && m_duration > 0) {
            const double ratio = qBound(0.0, t / m_duration, 1.0);
            const double eta = m_speed > 0 ? (m_duration - t) / m_speed : -1;
            emit progress(ratio, m_speed, eta);
        }
    }
}

} // namespace mt
