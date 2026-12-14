#include "tools/regie/RegieData.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <algorithm>

namespace mt::regie {

QString Database::resourcePath()
{
    return QStringLiteral(":/web/regie-chauny/data.js");
}

Database Database::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QObject::tr("Base de données introuvable : %1").arg(path);
        return {};
    }
    return parse(f.readAll(), error);
}

Database Database::parse(const QByteArray &content, QString *error)
{
    Database db;
    // data.js : « window.REGIE_DATA = { … }; » précédé de commentaires. On garde l'objet JSON.
    const qsizetype assign = content.indexOf("REGIE_DATA");
    const qsizetype open = content.indexOf('{', assign < 0 ? 0 : assign);
    const qsizetype close = content.lastIndexOf('}');
    if (open < 0 || close < open) {
        if (error)
            *error = QObject::tr("Base de données vide ou illisible.");
        return db;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(content.mid(open, close - open + 1), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) {
            // Numéro de ligne dans data.js, pour corriger facilement une virgule en trop.
            const int line = int(content.left(open + pe.offset).count('\n')) + 1;
            *error = QObject::tr("Erreur dans la base (ligne %1) : %2").arg(line).arg(pe.errorString());
        }
        return db;
    }
    const QJsonObject o = doc.object();
    db.venue = o.value(QStringLiteral("salle")).toString();
    const QJsonObject season = o.value(QStringLiteral("saison")).toObject();
    db.seasonYear = season.value(QStringLiteral("anneeDebut")).toInt(2025);
    db.seasonMonth = qBound(1, season.value(QStringLiteral("moisDebut")).toInt(9), 12);

    for (const QJsonValue &v : o.value(QStringLiteral("types")).toArray()) {
        const QJsonObject t = v.toObject();
        EventType et{t.value(QStringLiteral("id")).toString().trimmed().toLower(),
                     t.value(QStringLiteral("nom")).toString(),
                     QColor(t.value(QStringLiteral("couleur")).toString())};
        if (!et.id.isEmpty())
            db.types.append(et);
    }
    for (const QJsonValue &v : o.value(QStringLiteral("stock")).toArray())
        db.stock.append(v.isDouble() ? QString::number(v.toInt()) : v.toString().trimmed());
    for (const QJsonValue &v : o.value(QStringLiteral("gelatines")).toArray()) {
        const QJsonObject g = v.toObject();
        Gel gel{g.value(QStringLiteral("ref")).toString().trimmed(), g.value(QStringLiteral("nom")).toString(),
                QColor(g.value(QStringLiteral("hex")).toString())};
        if (!gel.ref.isEmpty())
            db.gels.append(gel);
    }
    for (const QJsonValue &v : o.value(QStringLiteral("evenements")).toArray()) {
        const QJsonObject e = v.toObject();
        const QString dateText = e.value(QStringLiteral("date")).toString().trimmed();
        Event ev{QDate::fromString(dateText, Qt::ISODate), e.value(QStringLiteral("title")).toString().trimmed(),
                 e.value(QStringLiteral("type")).toString().trimmed().toLower()};
        if (!ev.date.isValid()) {
            db.warnings.append(QObject::tr("Date invalide « %1 » pour « %2 »").arg(dateText, ev.title));
            continue;
        }
        if (db.type(ev.type).id.isEmpty())
            db.warnings.append(QObject::tr("Type inconnu « %1 » pour « %2 »").arg(ev.type, ev.title));
        db.events.append(ev);
    }
    std::stable_sort(db.events.begin(), db.events.end(),
                     [](const Event &a, const Event &b) { return a.date < b.date; });
    if (error)
        error->clear();
    return db;
}

void Database::addEvents(const QList<Event> &more)
{
    events.append(more);
    std::stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.date < b.date; });
}

int Database::refNumber(const QString &ref)
{
    bool ok = false;
    const int n = ref.trimmed().toInt(&ok);
    return ok ? n : -1;
}

bool Database::sameRef(const QString &a, const QString &b)
{
    if (a.trimmed() == b.trimmed())
        return true;
    const int na = refNumber(a);
    return na >= 0 && na == refNumber(b);
}

bool Database::inBaseStock(const QString &ref) const
{
    return std::any_of(stock.begin(), stock.end(), [&](const QString &s) { return sameRef(s, ref); });
}

int Database::indexOfGel(const QString &ref) const
{
    for (int i = 0; i < gels.size(); ++i)
        if (sameRef(gels.at(i).ref, ref))
            return i;
    return -1;
}

EventType Database::type(const QString &id) const
{
    for (const EventType &t : types)
        if (t.id == id)
            return t;
    return {};
}

QList<Event> Database::eventsOn(const QDate &date) const
{
    QList<Event> out;
    for (const Event &e : events)
        if (e.date == date)
            out.append(e);
    return out;
}

QList<Event> Database::eventsInMonth(int year, int month) const
{
    QList<Event> out;
    for (const Event &e : events)
        if (e.date.year() == year && e.date.month() == month)
            out.append(e);
    return out;
}

QList<Event> Database::upcoming(const QDate &from, int max) const
{
    QList<Event> out;
    for (const Event &e : events) {
        if (e.date < from)
            continue;
        if (max >= 0 && out.size() >= max)
            break;
        out.append(e);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Stock
// ---------------------------------------------------------------------------
Stock::Stock(const Database *db)
    : m_db(db)
{
    load();
}

namespace {
bool containsRef(const QStringList &list, const QString &ref)
{
    return std::any_of(list.begin(), list.end(), [&](const QString &s) { return Database::sameRef(s, ref); });
}
void removeRef(QStringList &list, const QString &ref)
{
    list.erase(std::remove_if(list.begin(), list.end(), [&](const QString &s) { return Database::sameRef(s, ref); }),
               list.end());
}
} // namespace

bool Stock::inStock(const QString &ref) const
{
    if (containsRef(m_removed, ref))
        return false;
    return containsRef(m_added, ref) || m_db->inBaseStock(ref);
}

bool Stock::isModified(const QString &ref) const
{
    return containsRef(m_added, ref) || containsRef(m_removed, ref);
}

void Stock::setInStock(const QString &ref, bool in)
{
    removeRef(m_added, ref);
    removeRef(m_removed, ref);
    if (in != m_db->inBaseStock(ref))
        (in ? m_added : m_removed).append(ref);
    save();
}

void Stock::resetLocalChanges()
{
    m_added.clear();
    m_removed.clear();
    save();
}

int Stock::count() const
{
    return int(std::count_if(m_db->gels.begin(), m_db->gels.end(), [this](const Gel &g) { return inStock(g.ref); }));
}

QString Stock::exportList() const
{
    QStringList refs;
    for (const Gel &g : m_db->gels)
        if (inStock(g.ref))
            refs.append(QLatin1Char('"') + g.ref + QLatin1Char('"'));
    return refs.join(QStringLiteral(", "));
}

void Stock::load()
{
    QSettings st;
    m_added = st.value(QStringLiteral("regie/stockAdded")).toStringList();
    m_removed = st.value(QStringLiteral("regie/stockRemoved")).toStringList();
}

void Stock::save() const
{
    QSettings st;
    st.setValue(QStringLiteral("regie/stockAdded"), m_added);
    st.setValue(QStringLiteral("regie/stockRemoved"), m_removed);
}

} // namespace mt::regie
