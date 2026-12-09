#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

class QNetworkAccessManager;
#include <QNetworkReply>


namespace mt {

// Mises à jour : interroge la dernière Release GitHub du dépôt, télécharge
// l'installeur Windows et le lance (installation silencieuse puis redémarrage).
class Updater : public QObject
{
    Q_OBJECT
public:
    struct Release
    {
        QString version;       // ex. "0.2.0"
        QString notes;         // notes de version (Markdown)
        QString pageUrl;       // page web de la release
        QString installerUrl;  // <produit>-Setup.exe
        qint64 installerSize = 0;
        QString apkUrl;        // <produit>-Android.apk (téléphone)
    };

    static Updater *instance();
    static QString repository();
    // Application mise à jour : « Multitonic » (par défaut) ou « TempTaff ». Elle donne le nom
    // des fichiers cherchés dans la release : <produit>-Setup.exe et <produit>-Android.apk.
    static QString product();
    static void setProduct(const QString &name);
    static QString installerAssetName();
    static QString apkAssetName();
    static QString currentVersion();
    // < 0 si a < b, 0 si égales, > 0 si a > b ("v1.2.0" et "1.2" acceptés).
    static int compareVersions(const QString &a, const QString &b);
    // Analyse la réponse JSON de l'API GitHub « releases/latest ».
    static Release parseRelease(const QByteArray &json);
    // Release déduite de l'adresse vers laquelle redirige « github.com/<dépôt>/releases/latest »
    // (…/releases/tag/v0.9.1). Sert quand l'API GitHub refuse de répondre (limite de requêtes,
    // réseau filtré) ; version vide s'il n'y a pas encore de release.
    static Release releaseFromLatestUrl(const QString &url);
    // Message lisible pour une réponse en erreur (code HTTP, limite de l'API…).
    static QString describeError(int httpStatus, const QString &errorString, const QByteArray &rateRemaining = {},
                                 const QByteArray &rateReset = {});

    bool autoCheck() const;
    void setAutoCheck(bool on);

    void check(bool silent = false);
    void downloadAndInstall();
    void cancelDownload();

    bool isChecking() const { return m_checking; }
    bool isDownloading() const { return m_download != nullptr; }
    bool updateAvailable() const;
    Release latest() const { return m_latest; }
    bool canInstallAutomatically() const;

signals:
    void checkStarted();
    void checkFinished(bool updateAvailable, const QString &error, bool silent);
    void downloadProgress(qint64 received, qint64 total);
    void downloadFinished(bool success, const QString &error);

private:
    explicit Updater(QObject *parent = nullptr);
    QNetworkAccessManager *network();
    // Repli sans l'API : suit la redirection publique de la dernière release.
    void checkViaWebsite(bool silent, const QString &apiError);
    void finishCheck(const Release &r, bool silent);

    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_download;
    Release m_latest;
    bool m_checking = false;
};

} // namespace mt
