#include "tools/temptaff/Firestore.h"

#include "core/Download.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrlQuery>

#include <cmath>

namespace mt::temptaff {

FirebaseConfig loadFirebaseConfig()
{
    QSettings st;
    const FirebaseConfig defaults;
    FirebaseConfig c;
    c.projectId = st.value(QStringLiteral("temptaff/projectId"), defaults.projectId).toString().trimmed();
    c.apiKey = st.value(QStringLiteral("temptaff/apiKey"), defaults.apiKey).toString().trimmed();
    if (c.projectId.isEmpty())
        c.projectId = defaults.projectId;
    if (c.apiKey.isEmpty())
        c.apiKey = defaults.apiKey;
    return c;
}

void saveFirebaseConfig(const FirebaseConfig &config)
{
    QSettings st;
    st.setValue(QStringLiteral("temptaff/projectId"), config.projectId.trimmed());
    st.setValue(QStringLiteral("temptaff/apiKey"), config.apiKey.trimmed());
}

QJsonObject toFirestoreValue(const QJsonValue &v)
{
    QJsonObject o;
    switch (v.type()) {
    case QJsonValue::Bool:
        o.insert(QStringLiteral("booleanValue"), v.toBool());
        break;
    case QJsonValue::Double: {
        const double d = v.toDouble();
        if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 9007199254740992.0)
            o.insert(QStringLiteral("integerValue"), QString::number(qint64(d)));
        else
            o.insert(QStringLiteral("doubleValue"), d);
        break;
    }
    case QJsonValue::String:
        o.insert(QStringLiteral("stringValue"), v.toString());
        break;
    case QJsonValue::Array: {
        QJsonArray values;
        for (const QJsonValue &x : v.toArray())
            values.append(toFirestoreValue(x));
        QJsonObject arr;
        if (!values.isEmpty())
            arr.insert(QStringLiteral("values"), values);
        o.insert(QStringLiteral("arrayValue"), arr);
        break;
    }
    case QJsonValue::Object: {
        QJsonObject map;
        map.insert(QStringLiteral("fields"), toFirestoreFields(v.toObject()));
        o.insert(QStringLiteral("mapValue"), map);
        break;
    }
    default:
        o.insert(QStringLiteral("nullValue"), QJsonValue::Null);
        break;
    }
    return o;
}

QJsonValue fromFirestoreValue(const QJsonObject &v)
{
    if (v.contains(QLatin1String("stringValue")))
        return v.value(QLatin1String("stringValue")).toString();
    if (v.contains(QLatin1String("integerValue"))) {
        const QJsonValue raw = v.value(QLatin1String("integerValue"));
        return raw.isString() ? double(raw.toString().toLongLong()) : raw.toDouble();
    }
    if (v.contains(QLatin1String("doubleValue")))
        return v.value(QLatin1String("doubleValue")).toDouble();
    if (v.contains(QLatin1String("booleanValue")))
        return v.value(QLatin1String("booleanValue")).toBool();
    if (v.contains(QLatin1String("arrayValue"))) {
        QJsonArray out;
        for (const QJsonValue &x : v.value(QLatin1String("arrayValue")).toObject().value(QLatin1String("values")).toArray())
            out.append(fromFirestoreValue(x.toObject()));
        return out;
    }
    if (v.contains(QLatin1String("mapValue")))
        return fromFirestoreFields(v.value(QLatin1String("mapValue")).toObject().value(QLatin1String("fields")).toObject());
    if (v.contains(QLatin1String("timestampValue")))
        return v.value(QLatin1String("timestampValue")).toString();
    if (v.contains(QLatin1String("referenceValue")))
        return v.value(QLatin1String("referenceValue")).toString();
    if (v.contains(QLatin1String("geoPointValue")))
        return v.value(QLatin1String("geoPointValue")).toObject();
    return QJsonValue::Null;
}

QJsonObject toFirestoreFields(const QJsonObject &data)
{
    QJsonObject fields;
    for (auto it = data.begin(); it != data.end(); ++it)
        fields.insert(it.key(), toFirestoreValue(it.value()));
    return fields;
}

QJsonObject fromFirestoreFields(const QJsonObject &fields)
{
    QJsonObject data;
    for (auto it = fields.begin(); it != fields.end(); ++it)
        data.insert(it.key(), fromFirestoreValue(it.value().toObject()));
    return data;
}

FirestoreClient::FirestoreClient(const FirebaseConfig &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_net(new QNetworkAccessManager(this))
{
}

QUrl FirestoreClient::documentUrl(const QString &path) const
{
    QByteArray encoded;
    for (const QString &seg : path.split(QLatin1Char('/'), Qt::SkipEmptyParts))
        encoded += '/' + QUrl::toPercentEncoding(seg);
    QByteArray base = m_config.baseUrl.toUtf8();
    while (base.endsWith('/'))
        base.chop(1);
    const QByteArray full = base + "/projects/" + QUrl::toPercentEncoding(m_config.projectId)
                            + "/databases/(default)/documents" + encoded;
    QUrl url = QUrl::fromEncoded(full);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("key"), m_config.apiKey);
    url.setQuery(q);
    return url;
}

QNetworkReply *FirestoreClient::send(const QByteArray &verb, const QUrl &url, const QByteArray &body)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setTransferTimeout(20000);
    if (!body.isEmpty())
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    return m_net->sendCustomRequest(req, verb, body);
}

FirestoreClient::Result FirestoreClient::resultOf(QNetworkReply *reply, const QByteArray &body)
{
    Result r;
    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject err = QJsonDocument::fromJson(body).object().value(QLatin1String("error")).toObject();
    const QString status = err.value(QLatin1String("status")).toString();
    r.message = err.value(QLatin1String("message")).toString();
    if (http >= 200 && http < 300) {
        r.status = Status::Ok;
    } else if (http == 404 || status == QLatin1String("NOT_FOUND")) {
        r.status = Status::NotFound;
    } else if (http == 409 || status == QLatin1String("ALREADY_EXISTS")
               || status == QLatin1String("FAILED_PRECONDITION")) {
        r.status = Status::AlreadyExists;
    } else if (http == 401 || http == 403 || status == QLatin1String("PERMISSION_DENIED")) {
        r.status = Status::Denied;
    } else if (http == 0) {
        r.status = Status::NetworkError;
        r.message = reply->errorString();
    } else {
        r.status = Status::Error;
        if (r.message.isEmpty())
            r.message = QStringLiteral("HTTP %1").arg(http);
    }
    return r;
}

QString FirestoreClient::describe(const Result &r)
{
    switch (r.status) {
    case Status::Ok: return QStringLiteral("OK");
    case Status::NotFound: return QStringLiteral("Introuvable.");
    case Status::AlreadyExists: return QStringLiteral("Existe déjà.");
    case Status::Denied:
        return QStringLiteral("Accès refusé par les règles de la base Firebase (%1).").arg(r.message);
    case Status::NetworkError:
        return QStringLiteral("Erreur réseau : impossible de joindre Firebase (%1).").arg(r.message);
    case Status::Error: return QStringLiteral("Erreur Firebase : %1").arg(r.message);
    }
    return r.message;
}

void FirestoreClient::getDocument(const QString &path, DocCallback done)
{
    QNetworkReply *reply = send("GET", documentUrl(path));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const Result r = resultOf(reply, body);
        QJsonObject data;
        if (r.ok())
            data = fromFirestoreFields(QJsonDocument::fromJson(body).object().value(QLatin1String("fields")).toObject());
        done(r, data);
    });
}

void FirestoreClient::setDocument(const QString &path, const QJsonObject &data, WriteCallback done, bool mustNotExist)
{
    QUrl url = documentUrl(path);
    if (mustNotExist) {
        QUrlQuery q(url);
        q.addQueryItem(QStringLiteral("currentDocument.exists"), QStringLiteral("false"));
        url.setQuery(q);
    }
    QJsonObject body;
    body.insert(QStringLiteral("fields"), toFirestoreFields(data));
    QNetworkReply *reply = send("PATCH", url, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        done(resultOf(reply, reply->readAll()));
    });
}

void FirestoreClient::listDocuments(const QString &collectionPath, ListCallback done)
{
    listPage(collectionPath, QString(), {}, std::move(done));
}

void FirestoreClient::listPage(const QString &collectionPath, const QString &pageToken,
                               QList<QPair<QString, QJsonObject>> acc, ListCallback done)
{
    QUrl url = documentUrl(collectionPath);
    QUrlQuery q(url);
    q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("300"));
    if (!pageToken.isEmpty())
        q.addQueryItem(QStringLiteral("pageToken"), pageToken);
    url.setQuery(q);
    QNetworkReply *reply = send("GET", url);
    connect(reply, &QNetworkReply::finished, this, [this, reply, collectionPath, acc, done]() mutable {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const Result r = resultOf(reply, body);
        if (!r.ok()) {
            done(r, acc);
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(body).object();
        for (const QJsonValue &v : root.value(QLatin1String("documents")).toArray()) {
            const QJsonObject d = v.toObject();
            const QString id = QUrl::fromPercentEncoding(
                d.value(QLatin1String("name")).toString().section(QLatin1Char('/'), -1).toUtf8());
            acc.append({id, fromFirestoreFields(d.value(QLatin1String("fields")).toObject())});
        }
        const QString next = root.value(QLatin1String("nextPageToken")).toString();
        if (!next.isEmpty())
            listPage(collectionPath, next, acc, done);
        else
            done(r, acc);
    });
}

} // namespace mt::temptaff
