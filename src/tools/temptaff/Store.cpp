#include "tools/temptaff/Store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <memory>

namespace mt::temptaff {

Store::Store(Mode mode, const FirebaseConfig &config, const QString &localDir, QObject *parent)
    : QObject(parent)
    , m_mode(mode)
    , m_db(new FirestoreClient(config, this))
    , m_localDir(localDir)
{
}

QString Store::localFile(const QString &user) const
{
    return QDir(m_localDir).filePath(QString::fromLatin1(QUrl::toPercentEncoding(user)) + QStringLiteral(".json"));
}

bool Store::loadLocal(const QString &user, QJsonObject *root, QString *error) const
{
    QFile f(localFile(user));
    if (!f.exists())
        return false;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (!doc.isObject()) {
        if (error)
            *error = QStringLiteral("Fichier local illisible : %1").arg(pe.errorString());
        return false;
    }
    *root = doc.object();
    return true;
}

bool Store::saveLocal(QString *error) const
{
    QDir().mkpath(m_localDir);
    QJsonObject root = m_localRoot;
    root.insert(QStringLiteral("weeks"), exportJson(m_user, m_weeks).value(QLatin1String("weeks")));
    QSaveFile f(localFile(m_user));
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

void Store::login(const QString &rawUser, const QString &rawPin, Done done)
{
    const QString user = normalizeUser(rawUser);
    const QString pin = rawPin.trimmed();
    if (!isValidUser(user) || pin.isEmpty()) {
        done(false, QStringLiteral("Renseigne un identifiant et un code PIN."));
        return;
    }
    if (m_mode == Mode::Local) {
        QJsonObject root;
        QString err;
        if (!loadLocal(user, &root, &err)) {
            done(false, err.isEmpty() ? QStringLiteral("Incorrect.") : err);
            return;
        }
        if (!checkPin(root, user, pin)) {
            done(false, QStringLiteral("Incorrect."));
            return;
        }
        resume(user);
        done(true, QString());
        return;
    }
    m_db->getDocument(QStringLiteral("users/") + user, [this, user, pin, done](const FirestoreClient::Result &r,
                                                                               const QJsonObject &doc) {
        if (r.status == FirestoreClient::Status::NotFound || (r.ok() && !checkPin(doc, user, pin))) {
            done(false, QStringLiteral("Incorrect."));
            return;
        }
        if (!r.ok()) {
            done(false, FirestoreClient::describe(r));
            return;
        }
        resume(user);
        done(true, QString());
    });
}

void Store::registerUser(const QString &rawUser, const QString &rawPin, Done done)
{
    const QString user = normalizeUser(rawUser);
    const QString pin = rawPin.trimmed();
    if (!isValidUser(user) || pin.isEmpty()) {
        done(false, QStringLiteral("Renseigne un identifiant (sans « / ») et un code PIN."));
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_mode == Mode::Local) {
        QJsonObject existing;
        if (loadLocal(user, &existing, nullptr)) {
            done(false, QStringLiteral("Existe déjà."));
            return;
        }
        m_user = user;
        m_weeks.clear();
        m_localRoot = QJsonObject{{QStringLiteral("format"), QStringLiteral("temptaff-local")},
                                  {QStringLiteral("user"), user},
                                  {QStringLiteral("pinHash"), pinHash(user, pin)},
                                  {QStringLiteral("createdAt"), double(now)}};
        QString err;
        if (!saveLocal(&err)) {
            m_user.clear();
            done(false, err);
            return;
        }
        resume(user);
        done(true, QString());
        return;
    }
    // Même format que le site : { pin, createdAt }. Le document n'est créé que s'il n'existe pas.
    const QJsonObject doc{{QStringLiteral("pin"), pin}, {QStringLiteral("createdAt"), double(now)}};
    m_db->setDocument(
        QStringLiteral("users/") + user, doc,
        [this, user, done](const FirestoreClient::Result &r) {
            if (r.status == FirestoreClient::Status::AlreadyExists) {
                done(false, QStringLiteral("Existe déjà."));
                return;
            }
            if (!r.ok()) {
                done(false, FirestoreClient::describe(r));
                return;
            }
            resume(user);
            done(true, QString());
        },
        true);
}

void Store::resume(const QString &user)
{
    m_user = normalizeUser(user);
    m_weeks.clear();
    m_radar.clear();
    if (m_mode == Mode::Local) {
        QJsonObject root;
        if (loadLocal(m_user, &root, nullptr)) {
            m_localRoot = root;
            m_localRoot.remove(QStringLiteral("weeks"));
            parseExport(root, m_weeks);
        }
    }
    emit weeksChanged();
    emit radarChanged();
}

void Store::logout()
{
    m_user.clear();
    m_localRoot = {};
    m_weeks.clear();
    m_radar.clear();
    emit weeksChanged();
    emit radarChanged();
}

void Store::refresh(Done done)
{
    if (!isLoggedIn()) {
        if (done)
            done(false, QStringLiteral("Non connecté."));
        return;
    }
    if (m_mode == Mode::Local) {
        resume(m_user);
        if (done)
            done(true, QString());
        return;
    }
    const QString user = m_user;
    m_db->listDocuments(QStringLiteral("users/%1/weeks").arg(user),
                        [this, user, done](const FirestoreClient::Result &r,
                                           const QList<QPair<QString, QJsonObject>> &docs) {
                            if (user != m_user)
                                return; // déconnecté entre-temps
                            if (!r.ok()) {
                                if (done)
                                    done(false, FirestoreClient::describe(r));
                                return;
                            }
                            m_weeks.clear();
                            for (const auto &d : docs)
                                m_weeks.insert(d.first, d.second.value(QLatin1String("shifts")).toArray());
                            emit weeksChanged();
                            if (done)
                                done(true, QString());
                        });
}

void Store::writeWeeks(const QStringList &keys, Done done)
{
    if (keys.isEmpty()) {
        done(true, QString());
        return;
    }
    if (m_mode == Mode::Local) {
        QString err;
        const bool ok = saveLocal(&err);
        done(ok, err);
        return;
    }
    const QString key = keys.first();
    const QStringList rest = keys.mid(1);
    const QJsonObject doc{{QStringLiteral("shifts"), m_weeks.value(key)}};
    m_db->setDocument(QStringLiteral("users/%1/weeks/%2").arg(m_user, key), doc,
                      [this, rest, done](const FirestoreClient::Result &r) {
                          if (!r.ok()) {
                              done(false, FirestoreClient::describe(r));
                              return;
                          }
                          writeWeeks(rest, done);
                      });
}

void Store::mutate(std::function<QStringList(Weeks &)> change, Done done)
{
    if (!isLoggedIn()) {
        done(false, QStringLiteral("Non connecté."));
        return;
    }
    // Relire d'abord la base : une saisie faite entre-temps sur le site n'est pas écrasée.
    refresh([this, change, done](bool ok, const QString &err) {
        if (!ok) {
            done(false, err);
            return;
        }
        const QStringList keys = change(m_weeks);
        writeWeeks(keys, [this, done](bool ok2, const QString &err2) {
            emit weeksChanged();
            if (ok2 && m_mode == Mode::Cloud)
                publishRadar();
            done(ok2, err2);
        });
    });
}

void Store::saveShift(const QJsonObject &shift, Done done)
{
    mutate(
        [shift](Weeks &w) {
            QString previous;
            upsertShift(w, shift, &previous);
            QStringList keys{isoWeekKey(QDate::fromString(shift.value(QLatin1String("date")).toString(), Qt::ISODate))};
            if (!previous.isEmpty() && !keys.contains(previous))
                keys << previous;
            return keys;
        },
        std::move(done));
}

void Store::deleteShift(const QString &weekKey, const QString &id, Done done)
{
    mutate(
        [weekKey, id](Weeks &w) { return removeShift(w, weekKey, id) ? QStringList{weekKey} : QStringList{}; },
        std::move(done));
}

void Store::importWeeks(const Weeks &incoming, std::function<void(bool, const QString &, int)> done)
{
    auto added = std::make_shared<int>(0);
    mutate([incoming, added](Weeks &w) { return mergeWeeks(w, incoming, added.get()); },
           [done, added](bool ok, const QString &err) { done(ok, err, *added); });
}

void Store::refreshRadar()
{
    if (m_mode != Mode::Cloud || !isLoggedIn())
        return;
    m_db->listDocuments(QStringLiteral("radar"), [this](const FirestoreClient::Result &r,
                                                        const QList<QPair<QString, QJsonObject>> &docs) {
        if (!r.ok())
            return;
        m_radar.clear();
        for (const auto &d : docs) {
            RadarEntry e;
            e.user = d.second.value(QLatin1String("user")).toString(d.first);
            e.status = d.second.value(QLatin1String("status")).toString();
            e.timestamp = qint64(d.second.value(QLatin1String("timestamp")).toDouble());
            m_radar.append(e);
        }
        emit radarChanged();
    });
}

void Store::publishRadar(const QDate &today)
{
    if (m_mode != Mode::Cloud || !isLoggedIn())
        return;
    const QJsonObject doc{{QStringLiteral("user"), m_user},
                          {QStringLiteral("status"), radarStatus(m_weeks, today)},
                          {QStringLiteral("timestamp"), double(QDateTime::currentMSecsSinceEpoch())}};
    m_db->setDocument(QStringLiteral("radar/") + m_user, doc, [this](const FirestoreClient::Result &r) {
        if (r.ok())
            refreshRadar();
    });
}

} // namespace mt::temptaff
