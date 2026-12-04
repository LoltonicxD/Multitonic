#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <functional>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;
class QTimer;

// Publication sur YouTube (API YouTube Data v3).
// Connexion : OAuth 2.0 « application de bureau » avec redirection locale (127.0.0.1) et PKCE.
// L'identifiant et le secret client sont ceux du projet Google Cloud de l'utilisateur :
// Multitonic n'embarque aucun identifiant.
namespace mt::youtube {

struct Endpoints
{
    QUrl auth = QUrl(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
    QUrl token = QUrl(QStringLiteral("https://oauth2.googleapis.com/token"));
    QUrl revoke = QUrl(QStringLiteral("https://oauth2.googleapis.com/revoke"));
    QUrl api = QUrl(QStringLiteral("https://www.googleapis.com/youtube/v3"));
    QUrl upload = QUrl(QStringLiteral("https://www.googleapis.com/upload/youtube/v3"));
};
// Modifiables pour les tests (serveur local simulé).
Endpoints &endpoints();

QStringList scopes();
QString consoleUrl();

// PKCE (RFC 7636).
QByteArray randomVerifier();
QByteArray challengeFor(const QByteArray &verifier);
QUrl authorizationUrl(const QString &clientId, const QString &redirectUri, const QByteArray &challenge,
                      const QString &state);

struct Redirect
{
    QString code;
    QString state;
    QString error;
    bool valid = false; // une requête « /?… » reconnue
};
// Analyse la première ligne de la requête HTTP reçue par le serveur local.
Redirect parseRedirect(const QByteArray &request);

struct Metadata
{
    QString title;
    QString description;
    QStringList tags;
    QString categoryId = QStringLiteral("22");
    QString privacy = QStringLiteral("private"); // public, unlisted, private
    bool madeForKids = false;
    QDateTime publishAt;                          // publication programmée (vidéo privée jusque-là)
    QString thumbnail;                            // image facultative
};
QList<QPair<QString, QString>> categories();
QJsonObject videoResource(const Metadata &m);
// Contrôle avant envoi ; renvoie un message d'erreur ou une chaîne vide.
QString validate(const Metadata &m);
// Message lisible à partir d'une réponse d'erreur Google (JSON) et du code HTTP.
QString errorMessage(int httpStatus, const QByteArray &body);
QString watchUrl(const QString &videoId);

// Compte connecté : jetons stockés dans les réglages de l'utilisateur.
class Account : public QObject
{
    Q_OBJECT
public:
    static Account *instance();

    QString clientId() const;
    QString clientSecret() const;
    void setCredentials(const QString &clientId, const QString &clientSecret);
    bool hasCredentials() const;
    bool isSignedIn() const;
    QString channelTitle() const;
    bool isBusy() const { return m_server != nullptr || m_busy; }

    void signIn();
    void cancelSignIn();
    void signOut();
    // Fournit un jeton d'accès valide (renouvelé si besoin), ou une erreur.
    void withAccessToken(QObject *context, std::function<void(const QString &token, const QString &error)> callback);
    QNetworkAccessManager *network() const { return m_net; }

    // Pour les tests : URL ouverte dans le navigateur (par défaut QDesktopServices).
    std::function<void(const QUrl &)> openBrowser;

signals:
    void stateChanged();
    void signInFailed(const QString &message);
    void signedIn();

private:
    explicit Account(QObject *parent = nullptr);
    void handleRedirect(const Redirect &r);
    void exchangeCode(const QString &code);
    void fetchChannel();
    void storeTokens(const QJsonObject &o);
    void stopServer();

    QNetworkAccessManager *m_net;
    QTcpServer *m_server = nullptr;
    QTimer *m_timeout;
    QByteArray m_verifier;
    QString m_state;
    QString m_redirectUri;
    QString m_accessToken;
    QDateTime m_accessExpiry;
    bool m_busy = false;
    QList<QPair<QPointer<QObject>, std::function<void(const QString &, const QString &)>>> m_waiting;
    bool m_refreshing = false;
};

// Envoi d'une vidéo (protocole « resumable » : reprise automatique après une coupure).
class Uploader : public QObject
{
    Q_OBJECT
public:
    explicit Uploader(QObject *parent = nullptr);
    ~Uploader() override;
    void start(const QString &path, const Metadata &meta);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void status(const QString &message);
    void progress(qint64 sent, qint64 total);
    void finished(const QString &videoId, const QString &warning);
    void failed(const QString &message);

private:
    void initiate(const QString &token);
    void sendFrom(qint64 offset);
    void queryOffset();
    void handleUploadReply(QNetworkReply *reply);
    void uploadThumbnail(const QString &videoId);
    void fail(const QString &message);

    QString m_path;
    Metadata m_meta;
    QString m_token;
    QUrl m_session;
    QFile *m_file = nullptr;
    QPointer<QNetworkReply> m_reply;
    qint64 m_total = 0;
    int m_retries = 0;
    bool m_running = false;
    bool m_canceled = false;
};

} // namespace mt::youtube
