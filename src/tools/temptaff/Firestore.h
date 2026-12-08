#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace mt::temptaff {

// Projet Firebase utilisé par le site TempTaff (la clé « apiKey » est une clé web publique).
struct FirebaseConfig
{
    QString projectId = QStringLiteral("heuretaf");
    QString apiKey = QStringLiteral("AIzaSyAqqTa7m1cP_5RM9vl4zA6V4pGJHnx7_Fo");
    QString baseUrl = QStringLiteral("https://firestore.googleapis.com/v1"); // remplacé dans les tests
};

// Projet choisi dans les Paramètres (par défaut : la base du site TempTaff).
FirebaseConfig loadFirebaseConfig();
void saveFirebaseConfig(const FirebaseConfig &config);

// Conversion JSON <-> valeurs typées de l'API REST Firestore
// (mêmes types que le SDK web : entier -> integerValue, décimal -> doubleValue…).
QJsonObject toFirestoreValue(const QJsonValue &value);
QJsonValue fromFirestoreValue(const QJsonObject &value);
QJsonObject toFirestoreFields(const QJsonObject &data);
QJsonObject fromFirestoreFields(const QJsonObject &fields);

// Client minimal de l'API REST Firestore (lecture, écriture complète, liste d'une collection).
class FirestoreClient : public QObject
{
    Q_OBJECT
public:
    enum class Status { Ok, NotFound, AlreadyExists, Denied, NetworkError, Error };
    struct Result
    {
        Status status = Status::Error;
        QString message;
        bool ok() const { return status == Status::Ok; }
    };
    using DocCallback = std::function<void(const Result &, const QJsonObject &data)>;
    using WriteCallback = std::function<void(const Result &)>;
    using ListCallback = std::function<void(const Result &, const QList<QPair<QString, QJsonObject>> &docs)>;

    explicit FirestoreClient(const FirebaseConfig &config, QObject *parent = nullptr);

    const FirebaseConfig &config() const { return m_config; }
    // path : "users/theandre", "users/theandre/weeks/2026-W49"… (segments encodés ici).
    void getDocument(const QString &path, DocCallback done);
    // Remplace tout le document (équivalent de setDoc). mustNotExist : échoue s'il existe déjà.
    void setDocument(const QString &path, const QJsonObject &data, WriteCallback done, bool mustNotExist = false);
    void listDocuments(const QString &collectionPath, ListCallback done);

    static QString describe(const Result &r);

private:
    QUrl documentUrl(const QString &path) const;
    QNetworkReply *send(const QByteArray &verb, const QUrl &url, const QByteArray &body = {});
    static Result resultOf(QNetworkReply *reply, const QByteArray &body);
    void listPage(const QString &collectionPath, const QString &pageToken,
                  QList<QPair<QString, QJsonObject>> acc, ListCallback done);

    FirebaseConfig m_config;
    QNetworkAccessManager *m_net;
};

} // namespace mt::temptaff
