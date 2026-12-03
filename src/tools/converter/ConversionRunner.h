#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>

namespace mt {

// Lance une conversion ffmpeg et suit sa progression (via « -progress pipe:1 »).
class ConversionRunner : public QObject
{
    Q_OBJECT
public:
    explicit ConversionRunner(QObject *parent = nullptr);
    ~ConversionRunner() override;

    void start(const QStringList &ffmpegArgs, double durationSeconds, const QString &outputFile);
    void cancel();
    bool isRunning() const;

    // Analyse une ligne de progression ffmpeg ; renvoie la position en secondes, ou -1.
    static double parseProgressTime(const QByteArray &line);

signals:
    void progress(double ratio, double speed, double etaSeconds);
    void finished(bool success, const QString &error);

private:
    void readProgress();
    QPointer<QProcess> m_process;
    QByteArray m_buffer;
    QByteArray m_errors;
    QString m_output;
    double m_duration = 0;
    double m_speed = 0;
    bool m_canceled = false;
};

} // namespace mt
