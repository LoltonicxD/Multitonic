#pragma once

#include "tools/temptaff/Firestore.h"
#include "tools/temptaff/TimeCalc.h"

#include <QObject>

#include <functional>

namespace mt::temptaff {

struct RadarEntry
{
    QString user;
    QString status;
    qint64 timestamp = 0;
};

// Données d'un compte TempTaff : soit dans la base Firebase du site (même format,
// les comptes du site fonctionnent tels quels), soit dans un fichier sur cet ordinateur.
//   users/{identifiant}                 { pin, createdAt }
//   users/{identifiant}/weeks/{semaine} { shifts: [...] }
//   radar/{identifiant}                 { user, status, timestamp }
class Store : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Cloud, Local };
    using Done = std::function<void(bool ok, const QString &error)>;

    Store(Mode mode, const FirebaseConfig &config, const QString &localDir, QObject *parent = nullptr);

    Mode mode() const { return m_mode; }
    QString user() const { return m_user; }
    bool isLoggedIn() const { return !m_user.isEmpty(); }
    const Weeks &weeks() const { return m_weeks; }
    const QList<RadarEntry> &radar() const { return m_radar; }
    QString localFile(const QString &user) const;

    void login(const QString &user, const QString &pin, Done done);
    void registerUser(const QString &user, const QString &pin, Done done);
    // Reprend une session mémorisée sans redemander le PIN (comme le site).
    void resume(const QString &user);
    void logout();

    void refresh(Done done = {});
    void saveShift(const QJsonObject &shift, Done done);
    void deleteShift(const QString &weekKey, const QString &id, Done done);
    void importWeeks(const Weeks &incoming, std::function<void(bool ok, const QString &error, int added)> done);

    void refreshRadar();
    void publishRadar(const QDate &today = QDate::currentDate());

signals:
    void weeksChanged();
    void radarChanged();

private:
    // Relit les semaines, applique change() (qui renvoie les semaines modifiées), puis les écrit.
    void mutate(std::function<QStringList(Weeks &)> change, Done done);
    void writeWeeks(const QStringList &keys, Done done);
    bool loadLocal(const QString &user, QJsonObject *root, QString *error) const;
    bool saveLocal(QString *error) const;

    Mode m_mode;
    FirestoreClient *m_db;
    QString m_localDir;
    QString m_user;
    QJsonObject m_localRoot; // compte local : { user, pinHash, createdAt }
    Weeks m_weeks;
    QList<RadarEntry> m_radar;
};

} // namespace mt::temptaff
