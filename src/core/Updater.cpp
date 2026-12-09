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
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace mt {

namespace {

QNetworkRequest githubRequest(const QUrl &url)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("%1/%2").arg(Updater::product(), Updater::currentVersion()));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    // HTTP/1.1 : en HTTP/2 le serveur n'envoie pas de libellé d'erreur, et Qt affichait alors
    // « server replied: » sans rien derrière.
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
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

QString &productName()
{
    static QString name = QStringLiteral("Multitonic");
    return name;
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

QString Updater::product()
{
    return productName();
}

void Updater::setProduct(const QString &name)
{
    productName() = name;
}

QString Updater::installerAssetName()
{
    return product() + QStringLiteral("-Setup.exe");
}

QString Updater::apkAssetName()
{
    return product() + QStringLiteral("-Android.apk");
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
        if (a.value("name").toString().compare(installerAssetName(), Qt::CaseInsensitive) == 0) {
            r.installerUrl = a.value("browser_download_url").toString();
            r.installerSize = qint64(a.value("size").toDouble());
        } else if (a.value("name").toString().compare(apkAssetName(), Qt::CaseInsensitive) == 0) {
            r.apkUrl = a.value("browser_download_url").toString();
        }
    }
    return r;
}

Updater::Release Updater::releaseFromLatestUrl(const QString &url)
{
    Release r;
    static const QRegularExpression re(QStringLiteral("/releases/tag/([^/?#]+)"));
    const auto m = re.match(url);
    if (!m.hasMatch())
        return r;
    const QString tag = QUrl::fromPercentEncoding(m.captured(1).toUtf8());
    r.version = tag.startsWith('v', Qt::CaseInsensitive) ? tag.mid(1) : tag;
    r.pageUrl = QStringLiteral("https://github.com/%1/releases/tag/%2").arg(repository(), tag);
    r.installerUrl =
        QStringLiteral("https://github.com/%1/releases/download/%2/%3").arg(repository(), tag, installerAssetName());
    r.apkUrl =
        QStringLiteral("https://github.com/%1/releases/download/%2/%3").arg(repository(), tag, apkAssetName());
    return r;
}

QString Updater::describeError(int httpStatus, const QString &errorString, const QByteArray &rateRemaining,
                               const QByteArray &rateReset)
{
    if ((httpStatus == 403 || httpStatus == 429) && rateRemaining == "0") {
        const qint64 reset = rateReset.toLongLong();
        const qint64 minutes = reset > 0 ? qMax<qint64>(1, (reset - QDateTime::currentSecsSinceEpoch() + 59) / 60) : 0;
        return minutes > 0 ? tr("GitHub limite le nombre de vérifications depuis votre connexion. Réessayez dans "
                                "%n minute(s).", nullptr, int(minutes))
                           : tr("GitHub limite le nombre de vérifications depuis votre connexion. Réessayez plus tard.");
    }
    if (httpStatus >= 500)
        return tr("GitHub est momentanément indisponible (erreur %1). Réessayez plus tard.").arg(httpStatus);
    if (httpStatus >= 400)
        return tr("GitHub a refusé la demande (erreur %1).").arg(httpStatus);
    return tr("Impossible de joindre GitHub : %1").arg(errorString);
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
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError) {
            const Release r = parseRelease(reply->readAll());
            if (!r.version.isEmpty()) {
                finishCheck(r, silent);
                return;
            }
        }
        // L'API a échoué (limite de 60 requêtes par heure et par adresse IP, réseau filtré,
        // réponse illisible…) : on passe par la page publique des releases, sans limite.
        checkViaWebsite(silent, describeError(status, reply->errorString(), reply->rawHeader("X-RateLimit-Remaining"),
                                              reply->rawHeader("X-RateLimit-Reset")));
    });
}

void Updater::checkViaWebsite(bool silent, const QString &apiError)
{
    QNetworkRequest req = githubRequest(
        QUrl(QStringLiteral("https://github.com/%1/releases/latest").arg(repository())));
    req.setRawHeader("Accept", "text/html");
    // On lit nous-mêmes la redirection : elle donne le numéro de la dernière version.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = network()->head(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, silent, apiError] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (status >= 300 && status < 400 && target.isValid()) {
            const Release r = releaseFromLatestUrl(reply->url().resolved(target).toString());
            if (!r.version.isEmpty()) {
                finishCheck(r, silent);
                return;
            }
            // Redirection vers la liste des releases : rien n'est encore publié.
            m_checking = false;
            m_latest = {};
            emit checkFinished(false, tr("Aucune version publiée pour le moment."), silent);
            return;
        }
        m_checking = false;
        if (status == 404) {
            m_latest = {};
            emit checkFinished(false, tr("Aucune version publiée pour le moment."), silent);
            return;
        }
        emit checkFinished(false, apiError, silent);
    });
}

void Updater::finishCheck(const Release &r, bool silent)
{
    m_checking = false;
    m_latest = r;
    QSettings().setValue("updates/lastCheck", QDateTime::currentDateTime());
    emit checkFinished(updateAvailable(), {}, silent);
}

void Updater::downloadAndInstall()
{
    if (!updateAvailable() || m_download)
        return;
    if (!canInstallAutomatically()) {
        // Hors Windows (ou sans installeur publié) : on ouvre la page de téléchargement.
        // Sur téléphone, le navigateur télécharge directement l'APK ; Android propose ensuite
        // de l'installer par-dessus la version actuelle.
        QString url = m_latest.pageUrl;
#ifdef Q_OS_ANDROID
        if (!m_latest.apkUrl.isEmpty())
            url = m_latest.apkUrl;
#endif
        QDesktopServices::openUrl(QUrl(url));
        emit downloadFinished(true, {});
        return;
    }

    const QString target = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("%1-Setup-%2.exe").arg(product(), m_latest.version));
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
        // L'installeur remplace les fichiers puis relance l'application : on quitte pour libérer l'exécutable.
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
