#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <memory>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

namespace mt {

// Dossier où Multitonic range les compléments téléchargés à la demande
// (yt-dlp, ONNX Runtime, modèles de détourage…).
QString toolsDirectory();
// User-Agent envoyé par l'application.
QByteArray userAgent();

// Télécharge un fichier vers le disque (via un .part), avec progression et annulation.
class FileDownload : public QObject
{
    Q_OBJECT
public:
    explicit FileDownload(QObject *parent = nullptr);
    ~FileDownload() override;

    // minimumSize : en dessous, le fichier est considéré comme invalide (page d'erreur…).
    void start(const QUrl &url, const QString &target, qint64 minimumSize = 1024);
    void cancel();
    bool isRunning() const { return !m_reply.isNull(); }
    QString target() const { return m_target; }

signals:
    void progress(qint64 received, qint64 total);
    void finished(const QString &path);
    void failed(const QString &message);

private:
    QNetworkAccessManager *m_net;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QFile> m_file;
    QString m_target;
    qint64 m_minimum = 0;
};

} // namespace mt
