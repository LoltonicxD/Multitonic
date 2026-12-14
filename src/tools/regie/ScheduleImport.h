#pragma once

#include "tools/regie/RegieData.h"

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

// Import d'un emploi du temps (PDF ou texte) dans le planning de la régie (0.18.0).
//  - readScheduleFile : lit le texte d'un PDF (Qt PDF, hors ligne) ou d'un fichier texte ;
//  - ScheduleParser   : retrouve dans ce texte les dates (« lundi 12 janvier », « 12/01/2026 »,
//                       « du 12 au 16 janvier »…), les titres et le type de chaque événement ;
//  - UserEvents       : événements importés, enregistrés dans un fichier de l'utilisateur
//                       (la base data.js du site n'est jamais modifiée).
namespace mt::regie {

// Texte lu dans un fichier.
struct ScheduleText
{
    QString text;
    int pages = 0;          // pages du PDF (0 pour un fichier texte)
    bool scanned = false;   // PDF sans texte (image scannée) : lecture automatique impossible
};

// Vrai si cette version sait lire les PDF (module Qt PDF présent à la compilation).
bool pdfSupported();
// Lit un PDF (texte de chaque page) ou un fichier texte. Renvoie false et *error en cas d'échec.
bool readScheduleFile(const QString &path, ScheduleText *out, QString *error = nullptr);

// Événement trouvé dans l'emploi du temps.
struct Candidate
{
    QDate date;
    QString title;
    QString type;        // id d'un type de la base
    QString source;      // ligne du document d'où il vient
    bool fromRange = false;  // jour d'une période « du … au … »
    bool guessedYear = false;  // année déduite de la saison (absente du document)
};

class ScheduleParser
{
public:
    // La base sert à connaître la saison (année des dates sans année), les types existants
    // et les titres déjà connus (« Gay Lussac » est une location : on reprend ce type).
    explicit ScheduleParser(const Database &db);

    QList<Candidate> parse(const QString &text) const;

    // Type deviné d'après les mots du titre / de la ligne (« scolaire », « installation »…).
    QString guessType(const QString &title, const QString &line = {}) const;

    // Minuscules sans accents, même longueur que le texte d'origine (« Résidence » → « residence »).
    static QString fold(const QString &s);
    // Titres équivalents (casse, accents, espaces et ponctuation ignorés).
    static bool sameTitle(const QString &a, const QString &b);
    // Nettoie un titre : heures, jours de la semaine, séparateurs en trop.
    static QString cleanTitle(const QString &raw);

private:
    int yearFor(int month, int seasonYear) const;

    const Database &m_db;
};

// Événements ajoutés depuis l'application (import de PDF), enregistrés dans
// <données de l'application>/regie-chauny/evenements-importes.json.
class UserEvents
{
public:
    UserEvents();  // charge le fichier

    static QString filePath();

    const QList<Event> &events() const { return m_events; }
    bool isEmpty() const { return m_events.isEmpty(); }
    // Ajoute des événements (un même numéro d'import pour tous) et enregistre.
    QString add(QList<Event> events);
    // Dernier import (pour « Annuler le dernier import ») et nombre d'événements concernés.
    QString lastBatch() const;
    int batchSize(const QString &batch) const;
    int removeBatch(const QString &batch);
    bool remove(const Event &event);
    void clear();
    // Lignes au format de data.js, à recopier dans la base du site.
    QString exportDataJs() const;

    bool load();
    bool save() const;

private:
    QList<Event> m_events;
};

} // namespace mt::regie
