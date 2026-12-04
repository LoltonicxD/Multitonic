#include "core/Download.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>

namespace mt {

QString toolsDirectory()
{
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                            .filePath(QStringLiteral("tools"));
    QDir().mkpath(dir);
    return dir;
}

QByteArray userAgent()
{
    return QByteArrayLiteral("Multitonic/") + QByteArrayLiteral(MULTITONIC_VERSION);
}

FileDownload::FileDownload(QObject *parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {}

FileDownload::~FileDownload()
{
    cancel();
}

void FileDownload::start(const QUrl &url, const QString &target, qint64 minimumSize)
{
    cancel();
    m_target = target;
    m_minimum = minimumSize;
    QDir().mkpath(QFileInfo(target).absolutePath());
    m_file = std::make_unique<QFile>(target + QStringLiteral(".part"));
    if (!m_file->open(QIODevice::WriteOnly)) {
        const QString path = m_file->fileName();
        m_file.reset();
        emit failed(tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_reply && m_file)
            m_file->write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, &FileDownload::progress);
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
        if (reply->error() != QNetworkReply::NoError || status >= 400 || m_file->size() < m_minimum) {
            m_file->remove();
            m_file.reset();
            emit failed(reply->error() == QNetworkReply::OperationCanceledError
                            ? tr("Téléchargement annulé.")
                            : tr("Le téléchargement a échoué : %1")
                                  .arg(reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                                                 : tr("réponse inattendue du serveur")));
            return;
        }
        QFile::remove(m_target);
        const bool ok = m_file->rename(m_target);
        m_file.reset();
        if (ok)
            emit finished(m_target);
        else
            emit failed(tr("Impossible d'enregistrer %1").arg(QDir::toNativeSeparators(m_target)));
    });
}

void FileDownload::cancel()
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

} // namespace mt
