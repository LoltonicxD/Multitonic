#include "core/ProcessPool.h"

#include <QProcess>

#include <memory>

namespace mt {

ProcessPool::ProcessPool(int maxConcurrent, QObject *parent)
    : QObject(parent), m_max(qMax(1, maxConcurrent))
{
}

void ProcessPool::run(const QString &program, const QStringList &args, Callback callback)
{
    const bool wasIdle = pendingCount() == 0;
    m_queue.enqueue({program, args, std::move(callback)});
    if (wasIdle)
        emit busyChanged(true);
    startNext();
}

void ProcessPool::startNext()
{
    while (m_running < m_max && !m_queue.isEmpty()) {
        Task task = m_queue.dequeue();
        ++m_running;

        auto *process = new QProcess(this);
        auto done = std::make_shared<bool>(false);
        auto finish = [this, process, done, cb = std::move(task.callback)](int code) {
            if (*done)
                return;
            *done = true;
            const QByteArray out = process->readAllStandardOutput();
            const QByteArray err = process->readAllStandardError();
            process->deleteLater();
            --m_running;
            if (cb)
                cb(code, out, err);
            startNext();
            if (pendingCount() == 0)
                emit busyChanged(false);
        };
        connect(process, &QProcess::finished, this,
                [finish](int code, QProcess::ExitStatus status) {
                    finish(status == QProcess::NormalExit ? code : -1);
                });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish(-1);
        });
        if (task.program.isEmpty()) {
            finish(-1);
            continue;
        }
        process->start(task.program, task.args);
    }
}

} // namespace mt
