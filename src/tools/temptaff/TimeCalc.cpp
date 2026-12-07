#include "tools/temptaff/TimeCalc.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace mt::temptaff {

namespace {

int num(const QJsonObject &o, const char *key)
{
    const double v = o.value(QLatin1String(key)).toDouble();
    return std::isfinite(v) ? int(std::llround(v)) : 0;
}

int minutesOf(const QString &hhmm, bool *ok)
{
    const QStringList p = hhmm.split(QLatin1Char(':'));
    bool okH = false, okM = false;
    const int h = p.value(0).toInt(&okH);
    const int m = p.value(1).toInt(&okM);
    *ok = p.size() >= 2 && okH && okM;
    return h * 60 + m;
}

double hours2(int mins)
{
    return std::round(mins / 60.0 * 100.0) / 100.0;
}

QString escape(const QString &s)
{
    return s.toHtmlEscaped();
}

} // namespace

QStringList categories()
{
    return {QStringLiteral("Théâtre"),         QStringLiteral("Concert"),
            QStringLiteral("Spectacle Humour"), QStringLiteral("Spectacle Danse"),
            QStringLiteral("Spectacle Communal"), QStringLiteral("Préparation"),
            QStringLiteral("Autres")};
}

QColor categoryColor(const QString &category)
{
    static const QHash<QString, QColor> colors = {
        {QStringLiteral("Théâtre"), QColor(0x63, 0x66, 0xF1)},
        {QStringLiteral("Concert"), QColor(0xF5, 0x9E, 0x0B)},
        {QStringLiteral("Spectacle Humour"), QColor(0xEC, 0x48, 0x99)},
        {QStringLiteral("Spectacle Danse"), QColor(0x10, 0xB9, 0x81)},
        {QStringLiteral("Spectacle Communal"), QColor(0x3B, 0x82, 0xF6)},
        {QStringLiteral("Préparation"), QColor(0x8B, 0x5C, 0xF6)},
        {QStringLiteral("Autres"), QColor(0x64, 0x74, 0x8B)},
    };
    return colors.value(category, QColor(0x63, 0x66, 0xF1));
}

QStringList roles()
{
    return {QStringLiteral("Lumière"), QStringLiteral("Son"), QStringLiteral("Plateau"),
            QStringLiteral("Régie Générale"), QStringLiteral("Polyvalent")};
}

QString roleEmoji(const QString &role)
{
    if (role == QLatin1String("Lumière"))
        return QStringLiteral("💡");
    if (role == QLatin1String("Son"))
        return QStringLiteral("🔊");
    if (role == QLatin1String("Plateau"))
        return QStringLiteral("🏗️");
    if (role == QLatin1String("Régie Générale"))
        return QStringLiteral("📋");
    if (role == QLatin1String("Polyvalent"))
        return QStringLiteral("🔧");
    return QString();
}

ShiftCalc calculateShift(const QString &startStr, const QString &endStr, int breakMins, const QString &type,
                         bool nightMult)
{
    bool ok1 = false, ok2 = false;
    const int start = minutesOf(startStr, &ok1);
    int end = minutesOf(endStr, &ok2);
    ShiftCalc c;
    if (!ok1 || !ok2)
        return c;
    if (end <= start)
        end += 1440;
    const int duration = end - start;
    int remBreak = breakMins;
    if (type == kRecovery) {
        c.countedMins = std::max(0, duration - remBreak);
        return c;
    }
    for (int m = start; m < end; ++m) {
        const int t = m % 1440;
        if (t >= 1320 || t < 360)
            ++c.nightMins;
        else
            ++c.dayMins;
    }
    // La pause est retirée d'abord des heures de jour, puis des heures de nuit.
    if (c.dayMins >= remBreak) {
        c.dayMins -= remBreak;
    } else {
        remBreak -= c.dayMins;
        c.dayMins = 0;
        c.nightMins = std::max(0, c.nightMins - remBreak);
    }
    c.realMins = c.dayMins + c.nightMins;
    c.countedMins = nightMult ? c.dayMins + c.nightMins * 2 : c.dayMins + c.nightMins;
    return c;
}

QString formatMinutes(double minutes)
{
    const bool neg = minutes < 0;
    const qint64 abs = qint64(std::floor(std::fabs(minutes) + 0.5));
    return QStringLiteral("%1%2h%3")
        .arg(neg ? QStringLiteral("-") : QString())
        .arg(abs / 60)
        .arg(abs % 60, 2, 10, QLatin1Char('0'));
}

QString isoWeekKey(const QDate &date)
{
    int year = 0;
    const int week = date.weekNumber(&year);
    return QStringLiteral("%1-W%2").arg(year).arg(week, 2, 10, QLatin1Char('0'));
}

QDate mondayOfWeek(const QString &weekKey)
{
    static const QRegularExpression re(QStringLiteral("^(\\d{4})-W(\\d{1,2})$"));
    const auto m = re.match(weekKey);
    if (!m.hasMatch())
        return {};
    const int y = m.captured(1).toInt();
    const int w = m.captured(2).toInt();
    if (w < 1 || w > 53)
        return {};
    const QDate jan4(y, 1, 4);
    return jan4.addDays(1 - jan4.dayOfWeek()).addDays((w - 1) * 7);
}

QString weekLabel(const QString &weekKey)
{
    const QDate mon = mondayOfWeek(weekKey);
    if (!mon.isValid())
        return weekKey;
    const QDate sun = mon.addDays(6);
    return QStringLiteral("Semaine %1 — du %2 au %3")
        .arg(mon.weekNumber())
        .arg(mon.toString(QStringLiteral("dd/MM")), sun.toString(QStringLiteral("dd/MM/yyyy")));
}

QString newShiftId()
{
    static qint64 last = 0;
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now <= last)
        now = last + 1; // deux entrées dans la même milliseconde gardent des id distincts
    last = now;
    return QString::number(now);
}

QJsonObject makeShift(const QString &id, const QDate &date, const QString &type, bool nightMult,
                      const QString &start, const QString &end, int breakMins, const QString &category,
                      const QString &role, const QString &showName, const QString &patch)
{
    const bool recovery = type == kRecovery;
    const bool mult = recovery ? false : nightMult;
    const ShiftCalc c = calculateShift(start, end, breakMins, type, mult);
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("date"), date.toString(Qt::ISODate));
    o.insert(QStringLiteral("type"), type);
    o.insert(QStringLiteral("nightMult"), mult);
    o.insert(QStringLiteral("start"), start);
    o.insert(QStringLiteral("end"), end);
    o.insert(QStringLiteral("breakMins"), breakMins);
    o.insert(QStringLiteral("category"), category);
    o.insert(QStringLiteral("role"), role);
    o.insert(QStringLiteral("showName"), showName);
    o.insert(QStringLiteral("patch"), patch);
    o.insert(QStringLiteral("note"), showName);
    o.insert(QStringLiteral("dayMins"), c.dayMins);
    o.insert(QStringLiteral("nightMins"), c.nightMins);
    o.insert(QStringLiteral("realMins"), c.realMins);
    o.insert(QStringLiteral("countedMins"), c.countedMins);
    return o;
}

Entry toEntry(const QJsonObject &s, const QString &weekKey)
{
    Entry e;
    e.raw = s;
    e.weekKey = weekKey;
    e.id = s.value(QLatin1String("id")).isString() ? s.value(QLatin1String("id")).toString()
                                                    : QString::number(s.value(QLatin1String("id")).toDouble(), 'f', 0);
    e.date = s.value(QLatin1String("date")).toString();
    e.type = s.value(QLatin1String("type")).toString();
    e.start = s.value(QLatin1String("start")).toString();
    e.end = s.value(QLatin1String("end")).toString();
    const QString cat = s.value(QLatin1String("category")).toString();
    e.category = categories().contains(cat) ? cat : QStringLiteral("Autres");
    const QString role = s.value(QLatin1String("role")).toString();
    e.role = role.isEmpty() ? QStringLiteral("Non défini") : role;
    QString show = s.value(QLatin1String("showName")).toString();
    if (show.isEmpty())
        show = s.value(QLatin1String("note")).toString();
    e.showName = show.trimmed();
    e.patch = s.value(QLatin1String("patch")).toString();
    // Anciennes entrées sans le champ : majoration de nuit appliquée.
    e.nightMult = s.contains(QLatin1String("nightMult")) && !s.value(QLatin1String("nightMult")).isNull()
                      ? s.value(QLatin1String("nightMult")).toBool()
                      : true;
    e.breakMins = num(s, "breakMins");
    e.dayMins = num(s, "dayMins");
    e.nightMins = num(s, "nightMins");
    e.realMins = num(s, "realMins");
    e.countedMins = num(s, "countedMins");
    return e;
}

QList<Entry> weekEntries(const Weeks &weeks, const QString &weekKey)
{
    QList<Entry> list;
    for (const QJsonValue &v : weeks.value(weekKey))
        list.append(toEntry(v.toObject(), weekKey));
    std::stable_sort(list.begin(), list.end(), [](const Entry &a, const Entry &b) { return a.date < b.date; });
    return list;
}

QList<Entry> enrich(const Weeks &weeks)
{
    QList<Entry> all;
    for (auto it = weeks.constBegin(); it != weeks.constEnd(); ++it) {
        int running = 0;
        for (Entry e : weekEntries(weeks, it.key())) {
            const int prev = running;
            running += e.countedMins;
            int daily = std::max(0, e.countedMins - kDailyBaseMins);
            if (e.nightMult && e.nightMins > 0)
                daily = std::max(daily, e.nightMins);
            int over = std::max(std::max(0, running - std::max(kWeekBaseMins, prev)), daily);
            if (e.isRecovery())
                over = 0;
            e.overtimeMins = over;
            e.normalMins = std::max(0, e.countedMins - over);
            all.append(e);
        }
    }
    return all;
}

WeekTotals weekTotals(const Weeks &weeks, const QString &weekKey)
{
    WeekTotals t;
    for (const QJsonValue &v : weeks.value(weekKey)) {
        const QJsonObject s = v.toObject();
        t.realMins += num(s, "realMins");
        t.nightMins += num(s, "nightMins");
        t.countedMins += num(s, "countedMins");
    }
    t.balanceMins = t.countedMins - kWeekBaseMins;
    return t;
}

int globalBalance(const Weeks &weeks)
{
    int total = 0, count = 0;
    for (const QJsonArray &shifts : weeks) {
        if (shifts.isEmpty())
            continue;
        ++count;
        for (const QJsonValue &v : shifts)
            total += num(v.toObject(), "countedMins");
    }
    return total - count * kWeekBaseMins;
}

QString periodName(Period p)
{
    switch (p) {
    case Period::Week: return QStringLiteral("Semaine");
    case Period::Month: return QStringLiteral("Mois");
    case Period::Year: return QStringLiteral("Année");
    case Period::All: return QStringLiteral("Période complète");
    }
    return {};
}

Series periodSeries(const Weeks &weeks, Period period, const QDate &ref)
{
    Series s;
    const QList<Entry> all = enrich(weeks);
    auto addBucket = [&s](const QList<Entry> &bucket) {
        int n = 0, o = 0;
        for (const Entry &e : bucket) {
            n += e.normalMins;
            o += e.overtimeMins;
        }
        s.normalHours.append(hours2(n));
        s.overtimeHours.append(hours2(o));
    };
    auto filter = [&all](auto pred) {
        QList<Entry> out;
        for (const Entry &e : all)
            if (pred(e))
                out.append(e);
        return out;
    };

    switch (period) {
    case Period::Week: {
        static const QStringList names = {QStringLiteral("Lun"), QStringLiteral("Mar"), QStringLiteral("Mer"),
                                          QStringLiteral("Jeu"), QStringLiteral("Ven"), QStringLiteral("Sam"),
                                          QStringLiteral("Dim")};
        const QDate mon = ref.addDays(1 - ref.dayOfWeek());
        QStringList days;
        for (int i = 0; i < 7; ++i) {
            const QDate d = mon.addDays(i);
            days << d.toString(Qt::ISODate);
            s.labels << QStringLiteral("%1 %2").arg(names[i], d.toString(QStringLiteral("dd")));
        }
        s.entries = filter([&](const Entry &e) { return days.contains(e.date); });
        for (const QString &d : days)
            addBucket(filter([&](const Entry &e) { return e.date == d; }));
        break;
    }
    case Period::Month: {
        const QString prefix = ref.toString(QStringLiteral("yyyy-MM-"));
        s.entries = filter([&](const Entry &e) { return e.date.startsWith(prefix); });
        for (int i = 1; i <= ref.daysInMonth(); ++i) {
            const QString iso = prefix + QStringLiteral("%1").arg(i, 2, 10, QLatin1Char('0'));
            s.labels << QStringLiteral("%1/%2").arg(i, 2, 10, QLatin1Char('0')).arg(ref.month(), 2, 10, QLatin1Char('0'));
            addBucket(filter([&](const Entry &e) { return e.date == iso; }));
        }
        break;
    }
    case Period::Year: {
        static const QStringList names = {QStringLiteral("Jan"), QStringLiteral("Fév"), QStringLiteral("Mar"),
                                          QStringLiteral("Avr"), QStringLiteral("Mai"), QStringLiteral("Juin"),
                                          QStringLiteral("Juil"), QStringLiteral("Août"), QStringLiteral("Sep"),
                                          QStringLiteral("Oct"), QStringLiteral("Nov"), QStringLiteral("Déc")};
        QStringList months;
        const QDate first(ref.year(), ref.month(), 1);
        for (int i = 11; i >= 0; --i) {
            const QDate d = first.addMonths(-i);
            months << d.toString(QStringLiteral("yyyy-MM"));
            s.labels << QStringLiteral("%1 %2").arg(names[d.month() - 1], d.toString(QStringLiteral("yy")));
        }
        s.entries = filter([&](const Entry &e) {
            const QString ym = e.date.left(7);
            return ym >= months.first() && ym <= months.last();
        });
        for (const QString &ym : months)
            addBucket(filter([&](const Entry &e) { return e.date.left(7) == ym; }));
        break;
    }
    case Period::All: {
        QStringList years;
        for (int y = ref.year() - 4; y <= ref.year(); ++y) {
            years << QString::number(y);
            s.labels << QString::number(y);
        }
        s.entries = filter([&](const Entry &e) { return years.contains(e.date.left(4)); });
        for (const QString &y : years)
            addBucket(filter([&](const Entry &e) { return e.date.left(4) == y; }));
        break;
    }
    }
    return s;
}

QList<ShowRank> showRanking(const QList<Entry> &entries, bool byOvertime)
{
    QList<ShowRank> list;
    QHash<QString, int> index;
    for (const Entry &e : entries) {
        if (e.showName.isEmpty() || e.isRecovery())
            continue;
        const QString key = e.showName.toLower();
        if (!index.contains(key)) {
            index.insert(key, list.size());
            list.append({e.showName, e.category, 0, 0, 0});
        }
        ShowRank &r = list[index.value(key)];
        r.countedMins += e.countedMins;
        r.overtimeMins += e.overtimeMins;
        ++r.count;
    }
    std::stable_sort(list.begin(), list.end(), [byOvertime](const ShowRank &a, const ShowRank &b) {
        return byOvertime ? a.overtimeMins > b.overtimeMins : a.countedMins > b.countedMins;
    });
    return list;
}

QList<QPair<QString, int>> overtimeByCategory(const QList<Entry> &entries)
{
    QHash<QString, int> by;
    for (const Entry &e : entries)
        if (!e.isRecovery())
            by[e.category] += e.overtimeMins;
    QList<QPair<QString, int>> out;
    for (const QString &c : categories())
        if (by.value(c) > 0)
            out.append({c, by.value(c)});
    return out;
}

QString csvExport(const QList<Entry> &entries)
{
    QString csv = QStringLiteral("﻿Date;Semaine;Type;Poste;Catégorie;Spectacle;Début;Fin;Pause (min);Heures "
                                 "Réelles;Heures Nuit (Majoration);Total Compté (Format H);Total Compté (Décimal "
                                 "Excel);Heures Supp (Décimal);Patch & Notes\n");
    auto dec = [](int mins) { return QString::number(mins / 60.0, 'f', 2).replace(QLatin1Char('.'), QLatin1Char(',')); };
    for (const Entry &e : entries) {
        QString show = e.showName;
        show.replace(QLatin1Char(';'), QLatin1Char(','));
        QString patch = e.patch;
        patch.replace(QRegularExpression(QStringLiteral("[\\r\\n;]")), QStringLiteral(" "));
        csv += QStringList{e.date,
                           e.weekKey,
                           e.type,
                           e.role,
                           e.category,
                           show,
                           e.start,
                           e.end,
                           QString::number(e.breakMins),
                           formatMinutes(e.realMins),
                           formatMinutes(e.nightMins) + (e.nightMult ? QStringLiteral(" (x2)") : QStringLiteral(" (x1)")),
                           formatMinutes(e.countedMins),
                           dec(e.countedMins),
                           dec(e.overtimeMins),
                           patch}
                   .join(QLatin1Char(';'))
            + QLatin1Char('\n');
    }
    return csv;
}

QString reportHtml(const QString &user, const QString &periodText, const QList<Entry> &entries)
{
    QString h;
    h += QStringLiteral("<html><body style='font-family:sans-serif; color:#0f172a;'>");
    h += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='0' style='border-bottom:2px solid #333;'>"
                        "<tr><td><h1 style='margin:0; font-size:20pt; color:#1e1b4b;'>RELEVÉ DES HEURES "
                        "SUPPLÉMENTAIRES</h1><p style='color:#475569;'>Technicien : <b>%1</b></p></td>"
                        "<td align='right' valign='bottom'><p style='color:#64748b; font-size:9pt;'>Généré par "
                        "TempTaff (Multitonic)</p><p><b>Période : %2</b></p></td></tr></table><br/>")
             .arg(escape(user), escape(periodText));
    h += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='6' style='border-collapse:collapse; "
                        "font-size:9pt;'><thead><tr style='background-color:#f1f5f9; color:#334155;'>"
                        "<th align='left'>Date</th><th align='left'>Horaires</th><th align='left'>Spectacle / "
                        "Catégorie</th><th align='left'>Poste</th><th align='right'>Total Compté</th>"
                        "<th align='right' style='color:#d97706;'>Heures Supp</th></tr></thead><tbody>");
    int tCounted = 0, tOver = 0;
    bool any = false;
    for (const Entry &e : entries) {
        if (e.overtimeMins <= 0)
            continue;
        any = true;
        tCounted += e.countedMins;
        tOver += e.overtimeMins;
        const QString spect = e.isRecovery() ? QStringLiteral("<i>Repos</i>")
                              : e.showName.isEmpty()
                                  ? escape(e.category)
                                  : QStringLiteral("%1 (%2)").arg(escape(e.showName), escape(e.category));
        h += QStringLiteral("<tr style='border-bottom:1px solid #e2e8f0;'><td>%1</td><td>%2 - %3</td><td>%4</td>"
                            "<td>%5</td><td align='right'>%6</td><td align='right' style='color:#d97706;'><b>+ "
                            "%7</b></td></tr>")
                 .arg(escape(e.date), escape(e.start), escape(e.end), spect,
                      escape(e.role), formatMinutes(e.countedMins),
                      formatMinutes(e.overtimeMins));
    }
    if (!any)
        h += QStringLiteral("<tr><td colspan='6' align='center' style='color:#64748b;'><i>Aucune heure "
                            "supplémentaire.</i></td></tr>");
    h += QStringLiteral("</tbody><tfoot><tr style='background-color:#fffbeb; font-size:11pt;'><td colspan='4' "
                        "align='right' style='color:#92400e;'><b>TOTAL DES HEURES SUPP (Période)</b></td>"
                        "<td align='right'><b>%1</b></td><td align='right' style='color:#d97706;'><b>+ "
                        "%2</b></td></tr></tfoot></table>")
             .arg(formatMinutes(tCounted), formatMinutes(tOver));
    h += QStringLiteral("<br/><br/><br/><table width='100%' cellpadding='8'><tr>"
                        "<td width='40%' align='center' style='border-top:1px solid #94a3b8; color:#475569;'>"
                        "Signature Employé</td><td width='20%'></td>"
                        "<td width='40%' align='center' style='border-top:1px solid #94a3b8; color:#475569;'>"
                        "Signature Direction</td></tr></table>");
    h += QStringLiteral("</body></html>");
    return h;
}

QString radarStatus(const Weeks &weeks, const QDate &today)
{
    const QString iso = today.toString(Qt::ISODate);
    QJsonObject found;
    bool has = false;
    for (const QJsonArray &shifts : weeks) {
        for (const QJsonValue &v : shifts) {
            if (v.toObject().value(QLatin1String("date")).toString() == iso) {
                found = v.toObject();
                has = true;
                break;
            }
        }
    }
    if (!has)
        return QStringLiteral("En attente / Off");
    if (found.value(QLatin1String("type")).toString() == kRecovery)
        return QStringLiteral("En Repos");
    QString what = found.value(QLatin1String("showName")).toString();
    if (what.isEmpty())
        what = found.value(QLatin1String("category")).toString();
    return QStringLiteral("Sur : ") + what;
}

static QString idOf(const QJsonObject &o)
{
    const QJsonValue v = o.value(QLatin1String("id"));
    return v.isString() ? v.toString() : QString::number(v.toDouble(), 'f', 0);
}

void upsertShift(Weeks &weeks, const QJsonObject &shift, QString *previousWeek)
{
    const QString id = idOf(shift);
    const QString target = isoWeekKey(QDate::fromString(shift.value(QLatin1String("date")).toString(), Qt::ISODate));
    if (previousWeek)
        previousWeek->clear();
    for (auto it = weeks.begin(); it != weeks.end(); ++it) {
        QJsonArray &arr = it.value();
        for (int i = 0; i < arr.size(); ++i) {
            if (idOf(arr.at(i).toObject()) != id)
                continue;
            if (it.key() == target) {
                arr.replace(i, shift);
                return;
            }
            arr.removeAt(i);
            if (previousWeek)
                *previousWeek = it.key();
            break;
        }
    }
    weeks[target].append(shift);
}

bool removeShift(Weeks &weeks, const QString &weekKey, const QString &id)
{
    if (!weeks.contains(weekKey))
        return false;
    QJsonArray &arr = weeks[weekKey];
    for (int i = 0; i < arr.size(); ++i) {
        if (idOf(arr.at(i).toObject()) == id) {
            arr.removeAt(i);
            return true;
        }
    }
    return false;
}

QJsonObject exportJson(const QString &user, const Weeks &weeks)
{
    QJsonObject w;
    for (auto it = weeks.constBegin(); it != weeks.constEnd(); ++it)
        w.insert(it.key(), it.value());
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("temptaff-export"));
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("user"), user);
    root.insert(QStringLiteral("exportedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.insert(QStringLiteral("weeks"), w);
    return root;
}

bool parseExport(const QJsonObject &root, Weeks &weeks, QString *user, QString *error)
{
    weeks.clear();
    const QJsonValue w = root.value(QLatin1String("weeks"));
    if (!w.isObject()) {
        if (error)
            *error = QStringLiteral("Ce fichier n'est pas une sauvegarde TempTaff (champ « weeks » absent).");
        return false;
    }
    static const QRegularExpression keyRe(QStringLiteral("^\\d{4}-W\\d{2}$"));
    const QJsonObject obj = w.toObject();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (!keyRe.match(it.key()).hasMatch())
            continue;
        // Accepte un tableau d'entrées ou un document { shifts: [...] }.
        QJsonArray arr = it.value().isArray() ? it.value().toArray()
                                              : it.value().toObject().value(QLatin1String("shifts")).toArray();
        QJsonArray clean;
        for (const QJsonValue &v : arr)
            if (v.isObject() && v.toObject().contains(QLatin1String("date")))
                clean.append(v);
        weeks.insert(it.key(), clean);
    }
    if (user)
        *user = root.value(QLatin1String("user")).toString();
    return true;
}

QStringList mergeWeeks(Weeks &target, const Weeks &incoming, int *added)
{
    QSet<QString> known;
    for (const QJsonArray &arr : target)
        for (const QJsonValue &v : arr)
            known.insert(idOf(v.toObject()));
    QStringList changed;
    int count = 0;
    for (auto it = incoming.constBegin(); it != incoming.constEnd(); ++it) {
        for (const QJsonValue &v : it.value()) {
            const QString id = idOf(v.toObject());
            if (known.contains(id))
                continue;
            known.insert(id);
            target[it.key()].append(v);
            ++count;
            if (!changed.contains(it.key()))
                changed << it.key();
        }
    }
    if (added)
        *added = count;
    return changed;
}

QString normalizeUser(const QString &user)
{
    return user.trimmed().toLower();
}

bool isValidUser(const QString &user)
{
    return !user.isEmpty() && user.size() <= 64 && !user.contains(QLatin1Char('/')) && user != QLatin1String(".")
           && user != QLatin1String("..") && !user.startsWith(QLatin1String("__"));
}

QString pinHash(const QString &user, const QString &pin)
{
    const QByteArray data = QStringLiteral("temptaff:%1:%2").arg(user, pin).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool checkPin(const QJsonObject &doc, const QString &user, const QString &pin)
{
    const QString hash = doc.value(QLatin1String("pinHash")).toString();
    if (!hash.isEmpty())
        return hash == pinHash(user, pin);
    const QJsonValue plain = doc.value(QLatin1String("pin"));
    if (plain.isString())
        return plain.toString() == pin;
    if (plain.isDouble()) // un PIN saisi à la main dans la console Firebase peut être un nombre
        return QString::number(plain.toDouble(), 'f', 0) == pin;
    return false;
}

} // namespace mt::temptaff
