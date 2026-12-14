#pragma once

#include <QColor>
#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

// Base de données de la régie technique de Chauny (stock de gélatines LEE, planning de saison).
// Source unique : web/regie-chauny/data.js, lue par le site ET compilée dans Multitonic et dans
// l'application « Régie Chauny » (ressource « :/web/regie-chauny/data.js »).
namespace mt::regie {

struct Gel
{
    QString ref;   // « 002 », « 201 »…
    QString name;  // « Rose Pink »
    QColor color;  // couleur approchée du filtre
};

struct EventType
{
    QString id;    // « spectacle », « scolaire », « residence », « location », « maintenance »
    QString name;  // « Spectacle »
    QColor color;
};

struct Event
{
    QDate date;
    QString title;
    QString type;  // id d'un EventType
    QString batch; // non vide : ajouté depuis l'application (import de PDF), numéro de l'import
};

class Database
{
public:
    // Chemin de la base compilée dans l'application.
    static QString resourcePath();
    // Lit la base (fichier data.js ou JSON pur). En cas d'erreur, base vide et message dans *error.
    static Database load(const QString &path = resourcePath(), QString *error = nullptr);
    // Analyse le contenu de data.js : « window.REGIE_DATA = { …JSON… }; » (ou du JSON seul).
    static Database parse(const QByteArray &content, QString *error = nullptr);

    bool isValid() const { return !gels.isEmpty() || !events.isEmpty(); }

    // Ajoute des événements (importés) au planning, en gardant l'ordre des dates.
    void addEvents(const QList<Event> &more);

    // « 7 », « 07 » et « 007 » désignent la même gélatine (comme sur le site).
    static int refNumber(const QString &ref);
    static bool sameRef(const QString &a, const QString &b);

    // Gélatine présente dans le stock de la base (sans les modifications locales).
    bool inBaseStock(const QString &ref) const;
    int indexOfGel(const QString &ref) const;
    EventType type(const QString &id) const;
    QList<Event> eventsOn(const QDate &date) const;
    QList<Event> eventsInMonth(int year, int month) const;
    // Événements à partir de « from » (inclus), triés par date.
    QList<Event> upcoming(const QDate &from, int max = -1) const;

    // Saison : 12 mois à partir de seasonMonth/seasonYear (septembre 2025 → août 2026).
    QDate seasonStart() const { return QDate(seasonYear, seasonMonth, 1); }
    QDate seasonEnd() const { return seasonStart().addMonths(12).addDays(-1); }
    QString seasonLabel() const { return QStringLiteral("%1 / %2").arg(seasonYear).arg(seasonYear + 1); }
    bool inSeason(const QDate &date) const { return date >= seasonStart() && date <= seasonEnd(); }

    QString venue;
    int seasonYear = 2025;
    int seasonMonth = 9;
    QList<EventType> types;
    QStringList stock;
    QList<Gel> gels;
    QList<Event> events;      // triés par date
    QStringList warnings;     // lignes ignorées (date invalide, type inconnu…)
};

// Stock réel = stock de la base + modifications faites dans l'application (enregistrées
// dans les réglages, pour noter une gélatine épuisée ou reçue sans toucher à la base).
class Stock
{
public:
    explicit Stock(const Database *db);

    bool inStock(const QString &ref) const;
    bool isModified(const QString &ref) const;
    bool hasLocalChanges() const { return !m_added.isEmpty() || !m_removed.isEmpty(); }
    void setInStock(const QString &ref, bool inStock);
    void resetLocalChanges();
    int count() const;
    // Liste du stock au format de data.js (« "007", "008", … »), à recopier dans la base.
    QString exportList() const;

    void load();
    void save() const;

private:
    const Database *m_db;
    QStringList m_added;
    QStringList m_removed;
};

} // namespace mt::regie
