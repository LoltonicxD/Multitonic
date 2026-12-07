#pragma once

#include <QColor>
#include <QDate>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

// Calculs de TempTaff (suivi d'heures base 35h des techniciens du spectacle).
// Ils reproduisent à l'identique ceux du site web : mêmes champs, mêmes règles
// de nuit (22h-6h, majoration x2), d'heures supplémentaires et de solde.
namespace mt::temptaff {

inline const QString kWork = QStringLiteral("Travail");
inline const QString kRecovery = QStringLiteral("Récupération");
constexpr int kWeekBaseMins = 35 * 60;  // 2100
constexpr int kDailyBaseMins = 7 * 60;  // 420

// Une semaine = la liste des entrées (objets JSON tels que stockés dans Firestore).
// Les entrées sont gardées telles quelles pour ne perdre aucun champ inconnu.
using Weeks = QMap<QString, QJsonArray>; // clé "2026-W49"

QStringList categories();
QColor categoryColor(const QString &category);
QStringList roles();
QString roleEmoji(const QString &role);

struct ShiftCalc
{
    int dayMins = 0;
    int nightMins = 0;
    int realMins = 0;
    int countedMins = 0;
};

// start / end au format "HH:MM" ; fin <= début = passage de minuit.
ShiftCalc calculateShift(const QString &start, const QString &end, int breakMins, const QString &type,
                         bool nightMult = true);

// "7h05", "-35h00"…
QString formatMinutes(double minutes);
// "2026-W49" (semaine ISO).
QString isoWeekKey(const QDate &date);
// Lundi de la semaine "AAAA-Wss" (date invalide si la clé est mal formée).
QDate mondayOfWeek(const QString &weekKey);
// Libellé lisible : "Semaine 49 — du 30/11 au 06/12/2026".
QString weekLabel(const QString &weekKey);

// Construit une entrée complète (avec ses minutes calculées).
QJsonObject makeShift(const QString &id, const QDate &date, const QString &type, bool nightMult,
                      const QString &start, const QString &end, int breakMins, const QString &category,
                      const QString &role, const QString &showName, const QString &patch);
QString newShiftId(); // horodatage en millisecondes, comme Date.now() côté web

// Entrée enrichie (lecture seule) avec ses heures supplémentaires.
struct Entry
{
    QJsonObject raw;
    QString weekKey;
    QString id, date, type, start, end, category, role, showName, patch;
    bool nightMult = true;
    int breakMins = 0, dayMins = 0, nightMins = 0, realMins = 0, countedMins = 0;
    int overtimeMins = 0, normalMins = 0;
    bool isRecovery() const { return type == kRecovery; }
};

Entry toEntry(const QJsonObject &shift, const QString &weekKey);
// Entrées d'une semaine triées par date (tri stable, comme le site).
QList<Entry> weekEntries(const Weeks &weeks, const QString &weekKey);
// Toutes les entrées avec leurs heures supplémentaires calculées semaine par semaine.
QList<Entry> enrich(const Weeks &weeks);

struct WeekTotals
{
    int realMins = 0;
    int nightMins = 0;
    int countedMins = 0;
    int balanceMins = -kWeekBaseMins;
};
WeekTotals weekTotals(const Weeks &weeks, const QString &weekKey);
// Solde global : total compté - 35h par semaine non vide.
int globalBalance(const Weeks &weeks);

enum class Period { Week, Month, Year, All };
QString periodName(Period p);
struct Series
{
    QStringList labels;
    QVector<double> normalHours;
    QVector<double> overtimeHours;
    QList<Entry> entries; // entrées de la période (pour les exports)
};
Series periodSeries(const Weeks &weeks, Period period, const QDate &reference);

struct ShowRank
{
    QString name;
    QString category;
    int countedMins = 0;
    int overtimeMins = 0;
    int count = 0;
};
QList<ShowRank> showRanking(const QList<Entry> &entries, bool byOvertime);
// Heures supp par catégorie (catégories non vides, dans l'ordre de categories()).
QList<QPair<QString, int>> overtimeByCategory(const QList<Entry> &entries);

QString csvExport(const QList<Entry> &entries);
QString reportHtml(const QString &user, const QString &periodText, const QList<Entry> &entries);

// Statut affiché dans le radar crew.
QString radarStatus(const Weeks &weeks, const QDate &today);

// Ajoute (ou remplace, à id égal) une entrée dans la bonne semaine. Si l'entrée existait
// dans une autre semaine (date modifiée), elle y est retirée ; *previousWeek reçoit alors sa clé.
void upsertShift(Weeks &weeks, const QJsonObject &shift, QString *previousWeek = nullptr);
bool removeShift(Weeks &weeks, const QString &weekKey, const QString &id);

// Sauvegarde JSON locale (sans PIN).
QJsonObject exportJson(const QString &user, const Weeks &weeks);
bool parseExport(const QJsonObject &root, Weeks &weeks, QString *user = nullptr, QString *error = nullptr);
// Fusionne sans doublon (clé = id de l'entrée). Renvoie les semaines modifiées.
QStringList mergeWeeks(Weeks &target, const Weeks &incoming, int *added = nullptr);

// Identifiants : minuscules, sans espaces autour, sans « / » (chemin Firestore).
QString normalizeUser(const QString &user);
bool isValidUser(const QString &user);
// Empreinte du PIN (SHA-256 de "temptaff:<identifiant>:<pin>", en hexadécimal).
QString pinHash(const QString &user, const QString &pin);
// Vérifie le PIN d'un document utilisateur : champ pinHash s'il existe, sinon pin (en clair).
bool checkPin(const QJsonObject &userDoc, const QString &user, const QString &pin);

} // namespace mt::temptaff
