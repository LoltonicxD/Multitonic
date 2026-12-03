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
        QString installerUrl;  // Multitonic-Setup.exe
        qint64 installerSize = 0;
    };

    static Updater *instance();
    static QString repository();
    static QString currentVersion();
    // < 0 si a < b, 0 si égales, > 0 si a > b ("v1.2.0" et "1.2" acceptés).
    static int compareVersions(const QString &a, const QString &b);
    // Analyse la réponse JSON de l'API GitHub « releases/latest ».
    static Release parseRelease(const QByteArray &json);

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

    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_download;
    Release m_latest;
    bool m_checking = false;
};

} // namespace mt
