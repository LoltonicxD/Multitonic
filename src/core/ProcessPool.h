#pragma once

#include <QByteArray>
#include <QObject>
#include <QQueue>
#include <QStringList>

#include <functional>

namespace mt {

// Exécute des processus externes (ffprobe, ffmpeg…) avec un nombre limité
// d'exécutions simultanées, sans bloquer l'interface.
class ProcessPool : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(int exitCode, const QByteArray &out, const QByteArray &err)>;

    explicit ProcessPool(int maxConcurrent = 2, QObject *parent = nullptr);

    void run(const QString &program, const QStringList &args, Callback callback);
    int pendingCount() const { return m_queue.size() + m_running; }

signals:
    void busyChanged(bool busy);

private:
    struct Task
    {
        QString program;
        QStringList args;
        Callback callback;
    };
    void startNext();

    QQueue<Task> m_queue;
    int m_running = 0;
    int m_max;
};

} // namespace mt
