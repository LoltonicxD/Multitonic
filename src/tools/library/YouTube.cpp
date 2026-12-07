#include "tools/library/YouTube.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSettings>

#include "core/SecretStore.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace mt::youtube {

Endpoints &endpoints()
{
    static Endpoints e;
    return e;
}

QStringList scopes()
{
    // upload : envoyer des vidéos et des miniatures ; readonly : afficher le nom de la chaîne.
    return {QStringLiteral("https://www.googleapis.com/auth/youtube.upload"),
            QStringLiteral("https://www.googleapis.com/auth/youtube.readonly")};
}

QString consoleUrl()
{
    return QStringLiteral("https://console.cloud.google.com/apis/credentials");
}

QByteArray randomVerifier()
{
    QByteArray bytes(48, Qt::Uninitialized);
    for (char &c : bytes)
        c = char(QRandomGenerator::system()->bounded(256));
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray challengeFor(const QByteArray &verifier)
{
    return QCryptographicHash::hash(verifier, QCryptographicHash::Sha256)
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QUrl authorizationUrl(const QString &clientId, const QString &redirectUri, const QByteArray &challenge,
                      const QString &state)
{
    QUrl url = endpoints().auth;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("client_id"), clientId);
    q.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("scope"), scopes().join(QLatin1Char(' ')));
    q.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(challenge));
    q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    q.addQueryItem(QStringLiteral("state"), state);
    // Jeton de renouvellement : on ne redemande pas l'accès à chaque envoi.
    q.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
    q.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent"));
    url.setQuery(q);
    return url;
}

Redirect parseRedirect(const QByteArray &request)
{
    Redirect r;
    const int eol = request.indexOf("\r\n");
    const QList<QByteArray> parts = request.left(eol < 0 ? request.size() : eol).split(' ');
    if (parts.size() < 2 || parts.at(0) != "GET")
        return r;
    const QUrl url(QStringLiteral("http://127.0.0.1") + QString::fromLatin1(parts.at(1)));
    if (!url.hasQuery())
        return r;
    const QUrlQuery q(url);
    r.code = q.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    r.state = q.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    r.error = q.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    r.valid = !r.code.isEmpty() || !r.error.isEmpty();
    return r;
}

QList<QPair<QString, QString>> categories()
{
    return {
        {QStringLiteral("22"), QObject::tr("Personnes et blogs")},
        {QStringLiteral("24"), QObject::tr("Divertissement")},
        {QStringLiteral("1"), QObject::tr("Films et animations")},
        {QStringLiteral("10"), QObject::tr("Musique")},
        {QStringLiteral("17"), QObject::tr("Sport")},
        {QStringLiteral("19"), QObject::tr("Voyages et événements")},
        {QStringLiteral("20"), QObject::tr("Jeux vidéo")},
        {QStringLiteral("23"), QObject::tr("Humour")},
        {QStringLiteral("25"), QObject::tr("Actualités et politique")},
        {QStringLiteral("26"), QObject::tr("Vie pratique et style")},
        {QStringLiteral("27"), QObject::tr("Éducation")},
        {QStringLiteral("28"), QObject::tr("Science et technologie")},
        {QStringLiteral("29"), QObject::tr("Associations et ONG")},
        {QStringLiteral("2"), QObject::tr("Auto et moto")},
        {QStringLiteral("15"), QObject::tr("Animaux")},
    };
}

QJsonObject videoResource(const Metadata &m)
{
    QJsonObject snippet{
        {"title", m.title.trimmed()},
        {"description", m.description},
        {"categoryId", m.categoryId},
    };
    QStringList tags;
    for (const QString &t : m.tags)
        if (!t.trimmed().isEmpty())
            tags << t.trimmed();
    if (!tags.isEmpty())
        snippet.insert("tags", QJsonArray::fromStringList(tags));
    QJsonObject status{
        {"privacyStatus", m.publishAt.isValid() ? QStringLiteral("private") : m.privacy},
        {"selfDeclaredMadeForKids", m.madeForKids},
        {"embeddable", true},
    };
    if (m.publishAt.isValid())
        status.insert("publishAt", m.publishAt.toUTC().toString(Qt::ISODate));
    return QJsonObject{{"snippet", snippet}, {"status", status}};
}

QString validate(const Metadata &m)
{
    const QString title = m.title.trimmed();
    if (title.isEmpty())
        return QObject::tr("Le titre est obligatoire.");
    if (title.size() > 100)
        return QObject::tr("Le titre ne doit pas dépasser 100 caractères (%1 actuellement).").arg(title.size());
    if (title.contains('<') || title.contains('>') || m.description.contains('<') || m.description.contains('>'))
        return QObject::tr("YouTube refuse les caractères « < » et « > » dans le titre et la description.");
    if (m.description.toUtf8().size() > 5000)
        return QObject::tr("La description ne doit pas dépasser 5 000 octets.");
    int tagLength = 0;
    for (const QString &t : m.tags)
        tagLength += int(t.trimmed().size()) + (t.contains(' ') ? 2 : 0) + 1;
    if (tagLength > 500)
        return QObject::tr("Les mots-clés dépassent 500 caractères au total.");
    if (m.publishAt.isValid() && m.publishAt <= QDateTime::currentDateTime())
        return QObject::tr("La date de publication programmée doit être dans le futur.");
    if (!m.thumbnail.isEmpty()) {
        const QFileInfo fi(m.thumbnail);
        if (!fi.exists())
            return QObject::tr("La miniature est introuvable.");
        if (fi.size() > 2 * 1024 * 1024)
            return QObject::tr("La miniature doit peser moins de 2 Mo (utilisez le redimensionneur d'images).");
        const QString ext = fi.suffix().toLower();
        if (ext != QLatin1String("jpg") && ext != QLatin1String("jpeg") && ext != QLatin1String("png"))
            return QObject::tr("La miniature doit être une image JPEG ou PNG.");
    }
    return {};
}

QString errorMessage(int httpStatus, const QByteArray &body)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    QString reason;
    QString message;
    if (o.value("error").isObject()) {
        const QJsonObject e = o.value("error").toObject();
        message = e.value("message").toString();
        const QJsonArray errors = e.value("errors").toArray();
        if (!errors.isEmpty())
            reason = errors.first().toObject().value("reason").toString();
    } else if (o.value("error").isString()) {
        reason = o.value("error").toString();
        message = o.value("error_description").toString();
    }
    if (reason == QLatin1String("invalid_client") || reason == QLatin1String("unauthorized_client"))
        return QObject::tr("ID client ou secret client refusé par Google : vérifiez-les dans les paramètres.");
    if (reason == QLatin1String("invalid_grant"))
        return QObject::tr("L'autorisation YouTube a expiré ou a été révoquée : reconnectez votre compte.");
    if (reason == QLatin1String("access_denied"))
        return QObject::tr("Accès refusé. Si votre projet Google est « en test », ajoutez votre adresse Google "
                           "dans les utilisateurs test de l'écran de consentement.");
    if (reason == QLatin1String("quotaExceeded") || reason == QLatin1String("rateLimitExceeded"))
        return QObject::tr("Quota de l'API YouTube épuisé pour aujourd'hui. Réessayez demain.");
    if (reason == QLatin1String("uploadLimitExceeded"))
        return QObject::tr("Votre chaîne a atteint sa limite d'envois pour aujourd'hui.");
    if (reason == QLatin1String("youtubeSignupRequired"))
        return QObject::tr("Ce compte Google n'a pas encore de chaîne YouTube : créez-la sur youtube.com.");
    if (reason == QLatin1String("forbidden") && message.contains(QLatin1String("thumbnail"), Qt::CaseInsensitive))
        return QObject::tr("Miniature refusée : les miniatures personnalisées demandent une chaîne validée par téléphone.");
    if (reason == QLatin1String("accessNotConfigured") || message.contains(QLatin1String("has not been used"))
        || message.contains(QLatin1String("is disabled")))
        return QObject::tr("L'API YouTube Data v3 n'est pas activée dans votre projet Google Cloud.");
    if (httpStatus == 401)
        return QObject::tr("Session YouTube expirée : reconnectez votre compte.");
    if (!message.isEmpty())
        return QObject::tr("YouTube : %1").arg(message);
    if (httpStatus > 0)
        return QObject::tr("Erreur YouTube (HTTP %1).").arg(httpStatus);
    return QObject::tr("Pas de réponse de YouTube : vérifiez votre connexion Internet.");
}

QString watchUrl(const QString &videoId)
{
    return QStringLiteral("https://youtu.be/%1").arg(videoId);
}

// ---------------------------------------------------------------------------
// Account
// ---------------------------------------------------------------------------

namespace {
QNetworkRequest formRequest(const QUrl &url)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
    return req;
}

QByteArray formBody(const QList<QPair<QString, QString>> &items)
{
    QByteArray body;
    for (const auto &it : items) {
        if (!body.isEmpty())
            body += '&';
        body += QUrl::toPercentEncoding(it.first) + '=' + QUrl::toPercentEncoding(it.second);
    }
    return body;
}

const char *kPage = "<!doctype html><html lang=\"fr\"><head><meta charset=\"utf-8\"><title>Multitonic</title>"
                    "<style>body{font-family:system-ui,sans-serif;background:#0f1117;color:#e8eaf2;display:flex;"
                    "align-items:center;justify-content:center;height:100vh;margin:0}div{text-align:center}"
                    "h1{font-size:22px}</style></head><body><div><h1>%1</h1><p>%2</p></div></body></html>";
} // namespace

Account *Account::instance()
{
    static Account *account = new Account(QCoreApplication::instance());
    return account;
}

Account::Account(QObject *parent)
    : QObject(parent), m_net(new QNetworkAccessManager(this)), m_timeout(new QTimer(this))
{
    openBrowser = [](const QUrl &url) { QDesktopServices::openUrl(url); };
    m_timeout->setSingleShot(true);
    m_timeout->setInterval(5 * 60 * 1000);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        stopServer();
        emit signInFailed(tr("Connexion abandonnée : aucune réponse du navigateur après 5 minutes."));
        emit stateChanged();
    });
}

QString Account::clientId() const
{
    return QSettings().value("youtube/clientId").toString().trimmed();
}

QString Account::clientSecret() const
{
    return secrets::read(QStringLiteral("youtube/clientSecret")).trimmed();
}

void Account::setCredentials(const QString &clientId, const QString &clientSecret)
{
    QSettings st;
    const bool changed = clientId.trimmed() != this->clientId();
    st.setValue("youtube/clientId", clientId.trimmed());
    secrets::write(QStringLiteral("youtube/clientSecret"), clientSecret.trimmed());
    if (changed) {
        // Les jetons d'un autre projet Google ne sont plus valables.
        st.remove("youtube/refreshToken");
        st.remove("youtube/channel");
        m_accessToken.clear();
    }
    emit stateChanged();
}

bool Account::hasCredentials() const
{
    return !clientId().isEmpty() && !clientSecret().isEmpty();
}

bool Account::isSignedIn() const
{
    return hasCredentials() && !secrets::read(QStringLiteral("youtube/refreshToken")).isEmpty();
}

QString Account::channelTitle() const
{
    return QSettings().value("youtube/channel").toString();
}

void Account::stopServer()
{
    m_timeout->stop();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
}

void Account::cancelSignIn()
{
    if (!m_server)
        return;
    stopServer();
    emit stateChanged();
}

void Account::signIn()
{
    if (!hasCredentials()) {
        emit signInFailed(tr("Renseignez d'abord l'ID client et le secret client de votre projet Google Cloud."));
        return;
    }
    stopServer();
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        const QString err = m_server->errorString();
        stopServer();
        emit signInFailed(tr("Impossible d'ouvrir le port local de connexion : %1").arg(err));
        return;
    }
    m_redirectUri = QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
    m_verifier = randomVerifier();
    m_state = QString::fromLatin1(randomVerifier().left(24));
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (m_server && m_server->hasPendingConnections()) {
            QTcpSocket *socket = m_server->nextPendingConnection();
            // Le serveur est détruit dès le code reçu : la réponse au navigateur doit lui survivre.
            socket->setParent(this);
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QTimer::singleShot(30000, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                QByteArray buffer = socket->property("buffer").toByteArray() + socket->readAll();
                socket->setProperty("buffer", buffer);
                if (!buffer.contains("\r\n\r\n") && buffer.size() < 16384)
                    return;
                const Redirect r = parseRedirect(buffer);
                QByteArray page;
                QByteArray status = "200 OK";
                if (!r.valid) {
                    status = "404 Not Found";
                } else if (!r.error.isEmpty() || r.state != m_state) {
                    page = QString::fromLatin1(kPage)
                               .arg(tr("Connexion annulée"), tr("Vous pouvez fermer cet onglet et revenir à Multitonic."))
                               .toUtf8();
                } else {
                    page = QString::fromLatin1(kPage)
                               .arg(tr("Multitonic est connecté à YouTube"),
                                    tr("Vous pouvez fermer cet onglet et revenir à Multitonic."))
                               .toUtf8();
                }
                socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: "
                              + QByteArray::number(page.size()) + "\r\nConnection: close\r\n\r\n" + page);
                socket->disconnectFromHost();
                if (r.valid)
                    handleRedirect(r);
            });
        }
    });
    m_timeout->start();
    emit stateChanged();
    openBrowser(authorizationUrl(clientId(), m_redirectUri, challengeFor(m_verifier), m_state));
}

void Account::handleRedirect(const Redirect &r)
{
    if (!m_server)
        return;
    stopServer();
    if (!r.error.isEmpty()) {
        emit signInFailed(r.error == QLatin1String("access_denied")
                              ? errorMessage(0, QByteArrayLiteral("{\"error\":\"access_denied\"}"))
                              : tr("Google a refusé la connexion : %1").arg(r.error));
        emit stateChanged();
        return;
    }
    if (r.state != m_state) {
        emit signInFailed(tr("Réponse de connexion inattendue (jeton de sécurité différent)."));
        emit stateChanged();
        return;
    }
    exchangeCode(r.code);
}

void Account::exchangeCode(const QString &code)
{
    m_busy = true;
    emit stateChanged();
    QNetworkReply *reply = m_net->post(formRequest(endpoints().token),
                                       formBody({{"code", code},
                                                 {"client_id", clientId()},
                                                 {"client_secret", clientSecret()},
                                                 {"redirect_uri", m_redirectUri},
                                                 {"grant_type", "authorization_code"},
                                                 {"code_verifier", QString::fromLatin1(m_verifier)}}));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_busy = false;
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (http != 200 || o.value("access_token").toString().isEmpty()) {
            emit signInFailed(errorMessage(http, body));
            emit stateChanged();
            return;
        }
        storeTokens(o);
        fetchChannel();
        emit signedIn();
        emit stateChanged();
    });
}

void Account::storeTokens(const QJsonObject &o)
{
    m_accessToken = o.value("access_token").toString();
    m_accessExpiry = QDateTime::currentDateTimeUtc().addSecs(qMax(60, o.value("expires_in").toInt(3600)));
    const QString refresh = o.value("refresh_token").toString();
    if (!refresh.isEmpty())
        secrets::write(QStringLiteral("youtube/refreshToken"), refresh);
}

void Account::fetchChannel()
{
    withAccessToken(this, [this](const QString &token, const QString &error) {
        if (!error.isEmpty())
            return;
        QUrl url(endpoints().api.toString() + QStringLiteral("/channels"));
        url.setQuery(QStringLiteral("part=snippet&mine=true"));
        QNetworkRequest req(url);
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        QNetworkReply *reply = m_net->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            const QJsonArray items = QJsonDocument::fromJson(reply->readAll()).object().value("items").toArray();
            const QString title = items.isEmpty()
                ? QString()
                : items.first().toObject().value("snippet").toObject().value("title").toString();
            QSettings().setValue("youtube/channel", title);
            emit stateChanged();
        });
    });
}

void Account::signOut()
{
    const QString refresh = secrets::read(QStringLiteral("youtube/refreshToken"));
    if (!refresh.isEmpty()) {
        // Révocation côté Google (au mieux : on oublie les jetons même hors ligne).
        QNetworkReply *reply = m_net->post(formRequest(endpoints().revoke), formBody({{"token", refresh}}));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
    QSettings st;
    st.remove("youtube/refreshToken");
    st.remove("youtube/channel");
    m_accessToken.clear();
    emit stateChanged();
}

void Account::withAccessToken(QObject *context,
                              std::function<void(const QString &token, const QString &error)> callback)
{
    if (!m_accessToken.isEmpty() && QDateTime::currentDateTimeUtc().secsTo(m_accessExpiry) > 90) {
        callback(m_accessToken, QString());
        return;
    }
    const QString refresh = secrets::read(QStringLiteral("youtube/refreshToken"));
    if (refresh.isEmpty() || !hasCredentials()) {
        callback(QString(), tr("Connectez d'abord votre compte YouTube."));
        return;
    }
    m_waiting.append({QPointer<QObject>(context), std::move(callback)});
    if (m_refreshing)
        return;
    m_refreshing = true;
    QNetworkReply *reply = m_net->post(formRequest(endpoints().token),
                                       formBody({{"client_id", clientId()},
                                                 {"client_secret", clientSecret()},
                                                 {"refresh_token", refresh},
                                                 {"grant_type", "refresh_token"}}));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_refreshing = false;
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QString error;
        if (http == 200 && !o.value("access_token").toString().isEmpty()) {
            storeTokens(o);
        } else {
            error = errorMessage(http, body);
            if (o.value("error").toString() == QLatin1String("invalid_grant")) {
                QSettings().remove("youtube/refreshToken");
                emit stateChanged();
            }
        }
        const auto waiting = m_waiting;
        m_waiting.clear();
        for (const auto &w : waiting)
            if (w.first)
                w.second(error.isEmpty() ? m_accessToken : QString(), error);
    });
}

// ---------------------------------------------------------------------------
// Uploader
// ---------------------------------------------------------------------------

Uploader::Uploader(QObject *parent) : QObject(parent) {}

Uploader::~Uploader()
{
    m_canceled = true;
    if (m_reply)
        m_reply->abort();
}

void Uploader::fail(const QString &message)
{
    m_running = false;
    if (m_file) {
        m_file->close();
        m_file->deleteLater();
        m_file = nullptr;
    }
    emit failed(message);
}

void Uploader::cancel()
{
    if (!m_running)
        return;
    m_canceled = true;
    if (m_reply)
        m_reply->abort();
    fail(tr("Envoi annulé."));
}

void Uploader::start(const QString &path, const Metadata &meta)
{
    if (m_running)
        return;
    const QString invalid = validate(meta);
    if (!invalid.isEmpty()) {
        emit failed(invalid);
        return;
    }
    const QFileInfo fi(path);
    if (!fi.exists() || fi.size() <= 0) {
        emit failed(tr("Fichier vidéo introuvable."));
        return;
    }
    m_path = path;
    m_meta = meta;
    m_total = fi.size();
    m_retries = 0;
    m_session.clear();
    m_running = true;
    m_canceled = false;
    emit status(tr("Connexion à YouTube…"));
    Account::instance()->withAccessToken(this, [this](const QString &token, const QString &error) {
        if (m_canceled)
            return;
        if (!error.isEmpty()) {
            fail(error);
            return;
        }
        initiate(token);
    });
}

void Uploader::initiate(const QString &token)
{
    m_token = token;
    QUrl url(endpoints().upload.toString() + QStringLiteral("/videos"));
    url.setQuery(QStringLiteral("uploadType=resumable&part=snippet,status"));
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json; charset=UTF-8"));
    req.setRawHeader("X-Upload-Content-Length", QByteArray::number(m_total));
    req.setRawHeader("X-Upload-Content-Type", QMimeDatabase().mimeTypeForFile(m_path).name().toUtf8());
    const QByteArray body = QJsonDocument(videoResource(m_meta)).toJson(QJsonDocument::Compact);
    m_reply = Account::instance()->network()->post(req, body);
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] {
        reply->deleteLater();
        if (m_canceled)
            return;
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray location = reply->rawHeader("Location");
        if (http != 200 || location.isEmpty()) {
            fail(errorMessage(http, reply->readAll()));
            return;
        }
        m_session = QUrl::fromEncoded(location);
        sendFrom(0);
    });
}

void Uploader::sendFrom(qint64 offset)
{
    if (!m_file) {
        m_file = new QFile(m_path, this);
        if (!m_file->open(QIODevice::ReadOnly)) {
            fail(tr("Lecture impossible : %1").arg(m_file->errorString()));
            return;
        }
    }
    m_file->seek(offset);
    emit status(offset > 0 ? tr("Reprise de l'envoi…") : tr("Envoi de la vidéo…"));
    QNetworkRequest req(m_session);
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QMimeDatabase().mimeTypeForFile(m_path).name().toUtf8());
    req.setHeader(QNetworkRequest::ContentLengthHeader, m_total - offset);
    req.setRawHeader("Content-Range", QStringLiteral("bytes %1-%2/%3").arg(offset).arg(m_total - 1).arg(m_total).toLatin1());
    m_reply = Account::instance()->network()->put(req, m_file);
    connect(m_reply, &QNetworkReply::uploadProgress, this, [this, offset](qint64 sent, qint64) {
        emit progress(offset + sent, m_total);
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] { handleUploadReply(reply); });
}

void Uploader::queryOffset()
{
    QNetworkRequest req(m_session);
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setHeader(QNetworkRequest::ContentLengthHeader, 0);
    req.setRawHeader("Content-Range", QStringLiteral("bytes */%1").arg(m_total).toLatin1());
    m_reply = Account::instance()->network()->put(req, QByteArray());
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] { handleUploadReply(reply); });
}

void Uploader::handleUploadReply(QNetworkReply *reply)
{
    reply->deleteLater();
    if (m_canceled)
        return;
    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    if (http == 200 || http == 201) {
        const QString id = QJsonDocument::fromJson(body).object().value("id").toString();
        if (id.isEmpty()) {
            fail(tr("Réponse de YouTube inattendue (pas d'identifiant de vidéo)."));
            return;
        }
        if (m_file) {
            m_file->close();
            m_file->deleteLater();
            m_file = nullptr;
        }
        emit progress(m_total, m_total);
        if (!m_meta.thumbnail.isEmpty()) {
            uploadThumbnail(id);
            return;
        }
        m_running = false;
        emit finished(id, QString());
        return;
    }
    if (http == 308) {
        // Envoi partiel : on repart après le dernier octet reçu par YouTube.
        const QByteArray range = reply->rawHeader("Range"); // « bytes=0-12345 »
        const qint64 next = range.isEmpty() ? 0 : range.mid(range.indexOf('-') + 1).toLongLong() + 1;
        sendFrom(next);
        return;
    }
    const bool transient = http == 0 || http >= 500 || http == 401;
    if (transient && m_retries < 6) {
        const int delay = 1000 << m_retries; // 1 s, 2 s, 4 s… jusqu'à ~1 min
        ++m_retries;
        emit status(tr("Connexion interrompue, nouvelle tentative dans %1 s…").arg(delay / 1000));
        QTimer::singleShot(delay, this, [this, http] {
            if (m_canceled)
                return;
            if (http == 401) {
                Account::instance()->withAccessToken(this, [this](const QString &token, const QString &error) {
                    if (!error.isEmpty()) {
                        fail(error);
                        return;
                    }
                    m_token = token;
                    queryOffset();
                });
            } else {
                queryOffset();
            }
        });
        return;
    }
    fail(errorMessage(http, body));
}

void Uploader::uploadThumbnail(const QString &videoId)
{
    emit status(tr("Envoi de la miniature…"));
    QFile f(m_meta.thumbnail);
    if (!f.open(QIODevice::ReadOnly)) {
        m_running = false;
        emit finished(videoId, tr("Miniature illisible : la vidéo est en ligne sans elle."));
        return;
    }
    QUrl url(endpoints().upload.toString() + QStringLiteral("/thumbnails/set"));
    url.setQuery(QStringLiteral("videoId=%1&uploadType=media").arg(videoId));
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QMimeDatabase().mimeTypeForFile(m_meta.thumbnail).name().toUtf8());
    m_reply = Account::instance()->network()->post(req, f.readAll());
    connect(m_reply, &QNetworkReply::finished, this, [this, videoId, reply = m_reply.data()] {
        reply->deleteLater();
        m_running = false;
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (http == 200)
            emit finished(videoId, QString());
        else
            emit finished(videoId, tr("Vidéo en ligne, mais miniature refusée : %1").arg(errorMessage(http, reply->readAll())));
    });
}

} // namespace mt::youtube
