#include "core/Updater.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace mt {

namespace {

QNetworkRequest githubRequest(const QUrl &url)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Multitonic/%1").arg(Updater::currentVersion()));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    return req;
}

QList<int> versionParts(QString v)
{
    v = v.trimmed();
    if (v.startsWith('v', Qt::CaseInsensitive))
        v.remove(0, 1);
    v = v.section('-', 0, 0);
    QList<int> parts;
    for (const QString &p : v.split('.'))
        parts << p.toInt();
    while (parts.size() < 3)
        parts << 0;
    return parts;
}

} // namespace

Updater::Updater(QObject *parent) : QObject(parent) {}

Updater *Updater::instance()
{
    static Updater *updater = new Updater(qApp);
    return updater;
}

QString Updater::repository()
{
    return QStringLiteral("LoltonicxD/Multitonic");
}

QString Updater::currentVersion()
{
    return QStringLiteral(MULTITONIC_VERSION);
}

int Updater::compareVersions(const QString &a, const QString &b)
{
    const QList<int> pa = versionParts(a), pb = versionParts(b);
    for (int i = 0; i < qMax(pa.size(), pb.size()); ++i) {
        const int x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}

Updater::Release Updater::parseRelease(const QByteArray &json)
{
    Release r;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    QString tag = o.value("tag_name").toString();
    if (tag.startsWith('v', Qt::CaseInsensitive))
        tag.remove(0, 1);
    r.version = tag;
    r.notes = o.value("body").toString();
    r.pageUrl = o.value("html_url").toString();
    for (const QJsonValue &v : o.value("assets").toArray()) {
        const QJsonObject a = v.toObject();
        if (a.value("name").toString().compare(QLatin1String("Multitonic-Setup.exe"), Qt::CaseInsensitive) == 0) {
            r.installerUrl = a.value("browser_download_url").toString();
            r.installerSize = qint64(a.value("size").toDouble());
        }
    }
    return r;
}

bool Updater::autoCheck() const
{
    return QSettings().value("updates/autoCheck", true).toBool();
}

void Updater::setAutoCheck(bool on)
{
    QSettings().setValue("updates/autoCheck", on);
}

bool Updater::updateAvailable() const
{
    return !m_latest.version.isEmpty() && compareVersions(m_latest.version, currentVersion()) > 0;
}

bool Updater::canInstallAutomatically() const
{
#ifdef Q_OS_WIN
    return !m_latest.installerUrl.isEmpty();
#else
    return false;
#endif
}

QNetworkAccessManager *Updater::network()
{
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    return m_network;
}

void Updater::check(bool silent)
{
    if (m_checking)
        return;
    m_checking = true;
    emit checkStarted();
    const QUrl url(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repository()));
    QNetworkReply *reply = network()->get(githubRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, silent] {
        reply->deleteLater();
        m_checking = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            m_latest = {};
            emit checkFinished(false, tr("Aucune version publiée pour le moment."), silent);
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            emit checkFinished(false, tr("Impossible de joindre GitHub : %1").arg(reply->errorString()), silent);
            return;
        }
        m_latest = parseRelease(reply->readAll());
        QSettings().setValue("updates/lastCheck", QDateTime::currentDateTime());
        emit checkFinished(updateAvailable(), {}, silent);
    });
}

void Updater::downloadAndInstall()
{
    if (!updateAvailable() || m_download)
        return;
    if (!canInstallAutomatically()) {
        // Hors Windows (ou sans installeur publié) : on ouvre la page de téléchargement.
        QDesktopServices::openUrl(QUrl(m_latest.pageUrl));
        emit downloadFinished(true, {});
        return;
    }

    const QString target = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("Multitonic-Setup-%1.exe").arg(m_latest.version));
    auto *file = new QFile(target, this);
    if (!file->open(QIODevice::WriteOnly)) {
        file->deleteLater();
        emit downloadFinished(false, tr("Impossible d'écrire le fichier %1").arg(QDir::toNativeSeparators(target)));
        return;
    }
    QNetworkRequest req = githubRequest(QUrl(m_latest.installerUrl));
    req.setRawHeader("Accept", "application/octet-stream");
    req.setTransferTimeout(0);
    m_download = network()->get(req);
    connect(m_download, &QNetworkReply::readyRead, this, [this, file] { file->write(m_download->readAll()); });
    connect(m_download, &QNetworkReply::downloadProgress, this, &Updater::downloadProgress);
    connect(m_download, &QNetworkReply::finished, this, [this, file, target] {
        QNetworkReply *reply = m_download;
        m_download = nullptr;
        reply->deleteLater();
        file->write(reply->readAll());
        file->close();
        file->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            QFile::remove(target);
            emit downloadFinished(false, reply->error() == QNetworkReply::OperationCanceledError
                                             ? tr("Téléchargement annulé.")
                                             : tr("Échec du téléchargement : %1").arg(reply->errorString()));
            return;
        }
        // L'installeur remplace les fichiers puis relance Multitonic : on quitte pour libérer l'exécutable.
        const bool started = QProcess::startDetached(
            target, {"/SILENT", "/SP-", "/NOCANCEL", "/CLOSEAPPLICATIONS", "/NORESTART"});
        if (!started) {
            emit downloadFinished(false, tr("Impossible de lancer l'installeur."));
            return;
        }
        emit downloadFinished(true, {});
        QCoreApplication::quit();
    });
}

void Updater::cancelDownload()
{
    if (m_download)
        m_download->abort();
}

} // namespace mt
