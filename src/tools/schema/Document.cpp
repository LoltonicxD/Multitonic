#include "tools/schema/Document.h"

#include <QDate>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineF>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace mt::schema {

QString newUid()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

// ---------------------------------------------------------------------------
// Element
// ---------------------------------------------------------------------------

QVector<Port> Element::ports() const
{
    const Template *t = tmpl();
    if (!t || t->kind != Kind::Device)
        return {};
    return expandPorts(*t, portCounts);
}

std::optional<Port> Element::port(const QString &id) const
{
    for (const auto &p : ports())
        if (p.id == id)
            return p;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// JSON
// ---------------------------------------------------------------------------

namespace {

QString modeId(Mode m) { return m == Mode::Lighting ? QStringLiteral("lighting") : QStringLiteral("video"); }
Mode modeFromId(const QString &s) { return s == QLatin1String("lighting") ? Mode::Lighting : Mode::Video; }

QString styleId(CableStyle s)
{
    switch (s) {
    case CableStyle::Curved: return QStringLiteral("curved");
    case CableStyle::Straight: return QStringLiteral("straight");
    default: return QStringLiteral("orthogonal");
    }
}

CableStyle styleFromId(const QString &s)
{
    if (s == QLatin1String("curved"))
        return CableStyle::Curved;
    if (s == QLatin1String("straight"))
        return CableStyle::Straight;
    return CableStyle::Orthogonal;
}

QString noteKindId(NoteKind k)
{
    switch (k) {
    case NoteKind::Zone: return QStringLiteral("zone");
    case NoteKind::Legend: return QStringLiteral("legend");
    case NoteKind::TitleBlock: return QStringLiteral("titleblock");
    default: return QStringLiteral("text");
    }
}

NoteKind noteKindFromId(const QString &s)
{
    if (s == QLatin1String("zone"))
        return NoteKind::Zone;
    if (s == QLatin1String("legend"))
        return NoteKind::Legend;
    if (s == QLatin1String("titleblock"))
        return NoteKind::TitleBlock;
    return NoteKind::Text;
}

QString colorStr(const QColor &c) { return c.isValid() ? c.name(QColor::HexArgb) : QString(); }
QColor colorFrom(const QJsonValue &v)
{
    const QString s = v.toString();
    return s.isEmpty() ? QColor() : QColor(s);
}

} // namespace

QJsonObject Document::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("format")] = QStringLiteral("multitonic-schema");
    o[QStringLiteral("version")] = 1;
    o[QStringLiteral("mode")] = modeId(mode);
    o[QStringLiteral("title")] = title;
    o[QStringLiteral("venue")] = venue;
    o[QStringLiteral("author")] = author;
    o[QStringLiteral("date")] = date;
    o[QStringLiteral("revision")] = revision;
    o[QStringLiteral("detailedView")] = detailedView;

    QJsonArray els;
    for (const auto &e : elements) {
        QJsonObject j;
        j[QStringLiteral("uid")] = e.uid;
        j[QStringLiteral("template")] = e.templateId;
        j[QStringLiteral("label")] = e.label;
        j[QStringLiteral("x")] = e.pos.x();
        j[QStringLiteral("y")] = e.pos.y();
        if (e.rotation != 0)
            j[QStringLiteral("rotation")] = e.rotation;
        if (e.color.isValid())
            j[QStringLiteral("color")] = colorStr(e.color);
        if (!e.portCounts.isEmpty()) {
            QJsonObject pc;
            for (auto it = e.portCounts.cbegin(); it != e.portCounts.cend(); ++it)
                pc[it.key()] = it.value();
            j[QStringLiteral("ports")] = pc;
        }
        if (e.channel)
            j[QStringLiteral("channel")] = e.channel;
        if (e.address) {
            j[QStringLiteral("universe")] = e.universe;
            j[QStringLiteral("address")] = e.address;
        }
        if (!e.gel.isEmpty())
            j[QStringLiteral("gel")] = e.gel;
        if (!e.notes.isEmpty())
            j[QStringLiteral("notes")] = e.notes;
        if (e.lengthM > 0)
            j[QStringLiteral("length")] = e.lengthM;
        if (e.depthM > 0)
            j[QStringLiteral("depth")] = e.depthM;
        if (e.detailed)
            j[QStringLiteral("detailed")] = true;
        if (!e.photo.isEmpty())
            j[QStringLiteral("photo")] = QString::fromLatin1(e.photo.toBase64());
        els.append(j);
    }
    o[QStringLiteral("elements")] = els;

    QJsonArray cs;
    for (const auto &c : cables) {
        QJsonObject j;
        j[QStringLiteral("uid")] = c.uid;
        j[QStringLiteral("from")] = c.fromEl;
        j[QStringLiteral("fromPort")] = c.fromPort;
        j[QStringLiteral("to")] = c.toEl;
        j[QStringLiteral("toPort")] = c.toPort;
        if (!c.label.isEmpty())
            j[QStringLiteral("label")] = c.label;
        j[QStringLiteral("style")] = styleId(c.style);
        if (c.bend != 0)
            j[QStringLiteral("bend")] = c.bend;
        if (c.color.isValid())
            j[QStringLiteral("color")] = colorStr(c.color);
        if (c.fromEl.isEmpty()) {
            j[QStringLiteral("ax")] = c.freeA.x();
            j[QStringLiteral("ay")] = c.freeA.y();
        }
        if (c.toEl.isEmpty()) {
            j[QStringLiteral("bx")] = c.freeB.x();
            j[QStringLiteral("by")] = c.freeB.y();
        }
        if (c.isSimple()) {
            j[QStringLiteral("width")] = c.width;
            if (c.dash)
                j[QStringLiteral("dash")] = c.dash;
        }
        cs.append(j);
    }
    o[QStringLiteral("cables")] = cs;

    QJsonArray ns;
    for (const auto &n : notes) {
        QJsonObject j;
        j[QStringLiteral("uid")] = n.uid;
        j[QStringLiteral("kind")] = noteKindId(n.kind);
        j[QStringLiteral("x")] = n.rect.x();
        j[QStringLiteral("y")] = n.rect.y();
        j[QStringLiteral("w")] = n.rect.width();
        j[QStringLiteral("h")] = n.rect.height();
        j[QStringLiteral("text")] = n.text;
        if (n.color.isValid())
            j[QStringLiteral("color")] = colorStr(n.color);
        j[QStringLiteral("size")] = n.fontSize;
        ns.append(j);
    }
    o[QStringLiteral("notes")] = ns;
    return o;
}

Document Document::fromJson(const QJsonObject &o, QString *error)
{
    Document d;
    if (o.value(QStringLiteral("format")).toString() != QLatin1String("multitonic-schema")) {
        if (error)
            *error = QObject::tr("Ce fichier n'est pas un schéma Multitonic.");
        return d;
    }
    d.mode = modeFromId(o.value(QStringLiteral("mode")).toString());
    d.title = o.value(QStringLiteral("title")).toString();
    d.venue = o.value(QStringLiteral("venue")).toString();
    d.author = o.value(QStringLiteral("author")).toString();
    d.date = o.value(QStringLiteral("date")).toString();
    d.revision = o.value(QStringLiteral("revision")).toString(QStringLiteral("A"));
    // Fichiers d'avant la vue photos : tout reste en vue détaillée (ports).
    const bool legacy = !o.contains(QStringLiteral("detailedView"));
    d.detailedView = o.value(QStringLiteral("detailedView")).toBool(legacy);

    for (const auto &v : o.value(QStringLiteral("elements")).toArray()) {
        const QJsonObject j = v.toObject();
        Element e;
        e.uid = j.value(QStringLiteral("uid")).toString();
        if (e.uid.isEmpty())
            e.uid = newUid();
        e.templateId = j.value(QStringLiteral("template")).toString();
        if (!Library::find(e.templateId))
            continue; // modèle inconnu (fichier d'une version plus récente)
        e.label = j.value(QStringLiteral("label")).toString();
        e.pos = QPointF(j.value(QStringLiteral("x")).toDouble(), j.value(QStringLiteral("y")).toDouble());
        e.rotation = j.value(QStringLiteral("rotation")).toDouble();
        e.color = colorFrom(j.value(QStringLiteral("color")));
        const QJsonObject pc = j.value(QStringLiteral("ports")).toObject();
        for (auto it = pc.begin(); it != pc.end(); ++it)
            e.portCounts.insert(it.key(), it.value().toInt());
        e.channel = j.value(QStringLiteral("channel")).toInt();
        e.universe = j.value(QStringLiteral("universe")).toInt(1);
        e.address = j.value(QStringLiteral("address")).toInt();
        e.gel = j.value(QStringLiteral("gel")).toString();
        e.notes = j.value(QStringLiteral("notes")).toString();
        e.lengthM = j.value(QStringLiteral("length")).toDouble();
        e.depthM = j.value(QStringLiteral("depth")).toDouble();
        e.detailed = j.value(QStringLiteral("detailed")).toBool(legacy);
        e.photo = QByteArray::fromBase64(j.value(QStringLiteral("photo")).toString().toLatin1());
        d.elements << e;
    }
    for (const auto &v : o.value(QStringLiteral("cables")).toArray()) {
        const QJsonObject j = v.toObject();
        Cable c;
        c.uid = j.value(QStringLiteral("uid")).toString();
        if (c.uid.isEmpty())
            c.uid = newUid();
        c.fromEl = j.value(QStringLiteral("from")).toString();
        c.fromPort = j.value(QStringLiteral("fromPort")).toString();
        c.toEl = j.value(QStringLiteral("to")).toString();
        c.toPort = j.value(QStringLiteral("toPort")).toString();
        c.label = j.value(QStringLiteral("label")).toString();
        c.style = styleFromId(j.value(QStringLiteral("style")).toString());
        c.bend = j.value(QStringLiteral("bend")).toDouble();
        c.color = colorFrom(j.value(QStringLiteral("color")));
        c.freeA = QPointF(j.value(QStringLiteral("ax")).toDouble(), j.value(QStringLiteral("ay")).toDouble());
        c.freeB = QPointF(j.value(QStringLiteral("bx")).toDouble(), j.value(QStringLiteral("by")).toDouble());
        c.width = std::clamp(j.value(QStringLiteral("width")).toDouble(3), 1.0, 12.0);
        c.dash = std::clamp(j.value(QStringLiteral("dash")).toInt(), 0, 2);
        d.cables << c;
    }
    for (const auto &v : o.value(QStringLiteral("notes")).toArray()) {
        const QJsonObject j = v.toObject();
        Note n;
        n.uid = j.value(QStringLiteral("uid")).toString();
        if (n.uid.isEmpty())
            n.uid = newUid();
        n.kind = noteKindFromId(j.value(QStringLiteral("kind")).toString());
        n.rect = QRectF(j.value(QStringLiteral("x")).toDouble(), j.value(QStringLiteral("y")).toDouble(),
                        j.value(QStringLiteral("w")).toDouble(200), j.value(QStringLiteral("h")).toDouble(40));
        n.text = j.value(QStringLiteral("text")).toString();
        n.color = colorFrom(j.value(QStringLiteral("color")));
        n.fontSize = j.value(QStringLiteral("size")).toDouble(14);
        d.notes << n;
    }
    d.pruneCables();
    return d;
}

bool Document::save(const QString &path, QString *error) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

std::optional<Document> Document::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return std::nullopt;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QObject::tr("Fichier illisible : %1").arg(pe.errorString());
        return std::nullopt;
    }
    QString err;
    Document d = fromJson(doc.object(), &err);
    if (!err.isEmpty()) {
        if (error)
            *error = err;
        return std::nullopt;
    }
    return d;
}

// ---------------------------------------------------------------------------
// Accès
// ---------------------------------------------------------------------------

int Document::indexOfElement(const QString &uid) const
{
    for (int i = 0; i < elements.size(); ++i)
        if (elements[i].uid == uid)
            return i;
    return -1;
}

Element *Document::element(const QString &uid)
{
    const int i = indexOfElement(uid);
    return i < 0 ? nullptr : &elements[i];
}

const Element *Document::element(const QString &uid) const
{
    const int i = indexOfElement(uid);
    return i < 0 ? nullptr : &elements[i];
}

int Document::indexOfCable(const QString &uid) const
{
    for (int i = 0; i < cables.size(); ++i)
        if (cables[i].uid == uid)
            return i;
    return -1;
}

Cable *Document::cable(const QString &uid)
{
    const int i = indexOfCable(uid);
    return i < 0 ? nullptr : &cables[i];
}

int Document::indexOfNote(const QString &uid) const
{
    for (int i = 0; i < notes.size(); ++i)
        if (notes[i].uid == uid)
            return i;
    return -1;
}

Note *Document::note(const QString &uid)
{
    const int i = indexOfNote(uid);
    return i < 0 ? nullptr : &notes[i];
}

// ---------------------------------------------------------------------------
// Édition
// ---------------------------------------------------------------------------

QString Document::nextLabel(const QString &prefix) const
{
    const QRegularExpression re(QStringLiteral("^%1 (\\d+)$").arg(QRegularExpression::escape(prefix)));
    int maxN = 0;
    for (const auto &e : elements) {
        const auto m = re.match(e.label);
        if (m.hasMatch())
            maxN = qMax(maxN, m.captured(1).toInt());
    }
    return QStringLiteral("%1 %2").arg(prefix).arg(maxN + 1);
}

Element &Document::addElement(const QString &templateId, const QPointF &pos)
{
    Element e;
    e.uid = newUid();
    e.templateId = templateId;
    e.pos = pos;
    e.detailed = detailedView;
    if (const Template *t = Library::find(templateId)) {
        e.lengthM = t->lengthM;
        e.depthM = t->depthM;
        const bool single = t->symbol == Symbol::Stage || t->symbol == Symbol::Audience || t->symbol == Symbol::Screen;
        e.label = single ? t->shortName : nextLabel(t->shortName);
    }
    elements << e;
    return elements.last();
}

void Document::removeElement(const QString &uid)
{
    const int i = indexOfElement(uid);
    if (i < 0)
        return;
    elements.removeAt(i);
    cables.erase(std::remove_if(cables.begin(), cables.end(),
                                [&](const Cable &c) { return c.fromEl == uid || c.toEl == uid; }),
                 cables.end());
}

bool Document::portUsed(const QString &el, const QString &port, const QString &ignoreCable) const
{
    for (const auto &c : cables) {
        if (c.uid == ignoreCable)
            continue;
        if ((c.fromEl == el && c.fromPort == port) || (c.toEl == el && c.toPort == port))
            return true;
    }
    return false;
}

bool Document::canConnect(const QString &elA, const QString &portA, const QString &elB, const QString &portB,
                          QString *why) const
{
    auto fail = [&](const QString &msg) {
        if (why)
            *why = msg;
        return false;
    };
    if (elA == elB)
        return fail(QObject::tr("Un appareil ne peut pas être relié à lui-même."));
    const Element *a = element(elA);
    const Element *b = element(elB);
    if (!a || !b)
        return fail(QObject::tr("Appareil introuvable."));
    const auto pa = a->port(portA);
    const auto pb = b->port(portB);
    if (!pa || !pb)
        return fail(QObject::tr("Port introuvable."));
    if (!signalsCompatible(pa->signal, pb->signal))
        return fail(QObject::tr("Signaux incompatibles : %1 et %2. Ajoutez un convertisseur.")
                        .arg(signalInfo(pa->signal).name, signalInfo(pb->signal).name));
    if (pa->dir != Dir::Bidir && pa->dir == pb->dir)
        return fail(pa->dir == Dir::In ? QObject::tr("Deux entrées ne peuvent pas être reliées.")
                                       : QObject::tr("Deux sorties ne peuvent pas être reliées."));
    if (portUsed(elA, portA))
        return fail(QObject::tr("%1 · %2 est déjà câblé.").arg(a->label, pa->label));
    if (portUsed(elB, portB))
        return fail(QObject::tr("%1 · %2 est déjà câblé.").arg(b->label, pb->label));
    return true;
}

QString Document::connect(const QString &elA, const QString &portA, const QString &elB, const QString &portB,
                          QString *why)
{
    if (!canConnect(elA, portA, elB, portB, why))
        return {};
    Cable c;
    c.uid = newUid();
    // Le câble part toujours de la sortie.
    const auto pa = element(elA)->port(portA);
    const auto pb = element(elB)->port(portB);
    const bool swap = pa->dir == Dir::In || (pa->dir == Dir::Bidir && pb->dir == Dir::Out);
    c.fromEl = swap ? elB : elA;
    c.fromPort = swap ? portB : portA;
    c.toEl = swap ? elA : elB;
    c.toPort = swap ? portA : portB;
    cables << c;
    return c.uid;
}

int Document::pruneCables()
{
    const int before = cables.size();
    cables.erase(std::remove_if(cables.begin(), cables.end(),
                                [&](const Cable &c) {
                                    const Element *a = element(c.fromEl);
                                    const Element *b = element(c.toEl);
                                    if (c.isSimple()) {
                                        // Trait libre : chaque extrémité est un appareil existant ou un point.
                                        const bool okA = c.fromEl.isEmpty() || a;
                                        const bool okB = c.toEl.isEmpty() || b;
                                        return !okA || !okB || (c.fromEl.isEmpty() && c.toEl.isEmpty() && c.freeA == c.freeB);
                                    }
                                    return !a || !b || !a->port(c.fromPort) || !b->port(c.toPort);
                                }),
                 cables.end());
    return before - cables.size();
}

QString Document::addLine(const QString &elA, const QPointF &a, const QString &elB, const QPointF &b,
                          const QColor &color, double width)
{
    const bool hasA = !elA.isEmpty() && element(elA), hasB = !elB.isEmpty() && element(elB);
    if (hasA && hasB && elA == elB)
        return {};
    if (!hasA && !hasB && QLineF(a, b).length() < 4)
        return {};
    Cable c;
    c.uid = newUid();
    c.fromEl = hasA ? elA : QString();
    c.toEl = hasB ? elB : QString();
    c.freeA = a;
    c.freeB = b;
    c.color = color.isValid() ? color : QColor(0x3B, 0x82, 0xF6);
    c.width = std::clamp(width, 1.0, 12.0);
    c.style = (hasA && hasB) ? CableStyle::Orthogonal : CableStyle::Straight;
    cables << c;
    return c.uid;
}

void Document::setDetailedView(bool on)
{
    detailedView = on;
    for (Element &e : elements)
        if (e.tmpl() && e.tmpl()->kind == Kind::Device)
            e.detailed = on;
}

Signal Document::cableSignal(const Cable &c) const
{
    if (const Element *a = element(c.fromEl))
        if (const auto p = a->port(c.fromPort))
            return p->signal;
    return Signal::SDI;
}

// ---------------------------------------------------------------------------
// Plan de feu
// ---------------------------------------------------------------------------

namespace {

bool isFixture(const Element &e)
{
    const Template *t = e.tmpl();
    return t && t->kind == Kind::Fixture;
}

} // namespace

void Document::autoNumberChannels(int first)
{
    QVector<Element *> fx;
    for (auto &e : elements)
        if (isFixture(e))
            fx << &e;
    // Rangées : de la face (bas du plan) vers le lointain, puis de jardin (gauche) à cour.
    std::sort(fx.begin(), fx.end(), [](const Element *a, const Element *b) { return a->pos.y() > b->pos.y(); });
    QVector<QVector<Element *>> rows;
    for (Element *e : fx) {
        if (rows.isEmpty() || std::abs(rows.last().first()->pos.y() - e->pos.y()) > 25)
            rows.push_back({});
        rows.last() << e;
    }
    int n = first;
    for (auto &row : rows) {
        std::sort(row.begin(), row.end(), [](const Element *a, const Element *b) { return a->pos.x() < b->pos.x(); });
        for (Element *e : row)
            e->channel = n++;
    }
}

void Document::autoAddress(int universe, int firstAddress)
{
    QVector<Element *> fx;
    for (auto &e : elements)
        if (isFixture(e) && e.tmpl()->dmxChannels > 0)
            fx << &e;
    std::stable_sort(fx.begin(), fx.end(), [](const Element *a, const Element *b) {
        const int ca = a->channel > 0 ? a->channel : INT_MAX;
        const int cb = b->channel > 0 ? b->channel : INT_MAX;
        return ca < cb;
    });
    int u = qMax(1, universe);
    int addr = qBound(1, firstAddress, 512);
    for (Element *e : fx) {
        const int fp = e->tmpl()->dmxChannels;
        if (addr + fp - 1 > 512) {
            ++u;
            addr = 1;
        }
        e->universe = u;
        e->address = addr;
        addr += fp;
    }
}

int Document::totalPower() const
{
    int w = 0;
    for (const auto &e : elements)
        if (isFixture(e))
            w += e.tmpl()->power;
    return w;
}

int Document::fixtureCount() const
{
    return int(std::count_if(elements.begin(), elements.end(), isFixture));
}

QVector<LegendRow> Document::legend() const
{
    QVector<LegendRow> rows;
    if (mode == Mode::Lighting) {
        for (const auto &e : elements) {
            if (!isFixture(e))
                continue;
            auto it = std::find_if(rows.begin(), rows.end(),
                                   [&](const LegendRow &r) { return r.templateId == e.templateId; });
            if (it == rows.end()) {
                LegendRow r;
                r.templateId = e.templateId;
                r.label = e.tmpl()->name;
                rows << r;
                it = rows.end() - 1;
            }
            it->count++;
            it->power += e.tmpl()->power;
        }
    } else {
        // Traits libres : une ligne par couleur, avec le premier nom donné à un trait de cette couleur.
        for (const auto &c : cables) {
            if (!c.isSimple())
                continue;
            auto it = std::find_if(rows.begin(), rows.end(), [&](const LegendRow &r) { return r.color == c.color; });
            if (it == rows.end()) {
                LegendRow r;
                r.color = c.color;
                rows << r;
                it = rows.end() - 1;
            }
            it->count++;
            if (it->label.isEmpty() && !c.label.trimmed().isEmpty())
                it->label = c.label.trimmed();
        }
        for (auto &r : rows)
            if (r.label.isEmpty())
                r.label = QObject::tr("Liaison");
        for (const auto &info : signalInfos()) {
            int n = 0;
            for (const auto &c : cables)
                if (!c.isSimple() && cableSignal(c) == info.signal)
                    ++n;
            if (n) {
                LegendRow r;
                r.signal = info.signal;
                r.label = info.name;
                r.count = n;
                rows << r;
            }
        }
    }
    return rows;
}

QStringList Document::checks() const
{
    QStringList out;
    // Adresses DMX qui se chevauchent.
    QVector<const Element *> fx;
    for (const auto &e : elements)
        if (isFixture(e) && e.address > 0)
            fx << &e;
    for (int i = 0; i < fx.size(); ++i) {
        for (int j = i + 1; j < fx.size(); ++j) {
            const Element *a = fx[i];
            const Element *b = fx[j];
            if (a->universe != b->universe)
                continue;
            const int a1 = a->address, a2 = a->address + qMax(1, a->tmpl()->dmxChannels) - 1;
            const int b1 = b->address, b2 = b->address + qMax(1, b->tmpl()->dmxChannels) - 1;
            if (a1 <= b2 && b1 <= a2)
                out << QObject::tr("Adresses DMX qui se chevauchent : %1 (%2.%3) et %4 (%5.%6).")
                           .arg(a->label).arg(a->universe).arg(a->address, 3, 10, QLatin1Char('0'))
                           .arg(b->label).arg(b->universe).arg(b->address, 3, 10, QLatin1Char('0'));
        }
        if (fx[i]->address + qMax(1, fx[i]->tmpl()->dmxChannels) - 1 > 512)
            out << QObject::tr("%1 dépasse la fin de l'univers %2.").arg(fx[i]->label).arg(fx[i]->universe);
    }
    // Circuits en double.
    QHash<int, QStringList> byChannel;
    for (const auto &e : elements)
        if (isFixture(e) && e.channel > 0)
            byChannel[e.channel] << e.label;
    for (auto it = byChannel.cbegin(); it != byChannel.cend(); ++it)
        if (it.value().size() > 1)
            out << QObject::tr("Circuit %1 utilisé %2 fois.").arg(it.key()).arg(it.value().size());
    // Appareils sans aucun câble.
    for (const auto &e : elements) {
        const Template *t = e.tmpl();
        if (!t || t->kind != Kind::Device || e.ports().isEmpty())
            continue;
        const bool linked = std::any_of(cables.begin(), cables.end(),
                                        [&](const Cable &c) { return c.fromEl == e.uid || c.toEl == e.uid; });
        if (!linked)
            out << QObject::tr("%1 (%2) n'est relié à rien.").arg(e.label, t->name);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Géométrie
// ---------------------------------------------------------------------------

namespace geom {

QSizeF deviceSize(const Element &e)
{
    const Template *t = e.tmpl();
    if (!t)
        return {160, 60};
    if (!e.detailed)
        return {kPictureW, kPictureH};
    int left = 0, right = 0;
    for (const auto &p : e.ports())
        (p.side == Side::Left ? left : right)++;
    const int rows = qMax(1, qMax(left, right));
    return {double(t->width), kHeader + rows * kRow + kPad};
}

QPointF portLocalPos(const Element &e, const Port &p)
{
    const QSizeF s = deviceSize(e);
    const double y = kHeader + kRow * p.row + kRow / 2.0;
    return {p.side == Side::Left ? 0.0 : s.width(), y};
}

QPointF portScenePos(const Element &e, const Port &p)
{
    return e.pos + portLocalPos(e, p);
}

QPointF elementCenter(const Element &e)
{
    const Template *t = e.tmpl();
    if (t && t->kind == Kind::Device) {
        const QSizeF s = deviceSize(e);
        return e.pos + QPointF(s.width() / 2, s.height() / 2);
    }
    return e.pos;
}

QPointF lineAnchor(const Element &e, const QPointF &toward, int *dir)
{
    const Template *t = e.tmpl();
    if (t && t->kind == Kind::Device) {
        const QSizeF s = deviceSize(e);
        const bool right = toward.x() >= e.pos.x() + s.width() / 2;
        if (dir)
            *dir = right ? 1 : -1;
        const double y = e.detailed ? kHeader / 2 : kPictureImageH / 2 + 8;
        return e.pos + QPointF(right ? s.width() : 0, y);
    }
    // Projecteur ou structure : bord du symbole, côté visé.
    const QSizeF s = symbolSize(e);
    const bool right = toward.x() >= e.pos.x();
    if (dir)
        *dir = right ? 1 : -1;
    return e.pos + QPointF((right ? 1 : -1) * std::max(s.width(), s.height()) / 2, 0);
}

bool cableEnds(const Document &d, const Cable &c, QPointF *a, int *da, QPointF *b, int *db)
{
    const Element *ea = d.element(c.fromEl);
    const Element *eb = d.element(c.toEl);
    if (!c.isSimple()) {
        if (!ea || !eb)
            return false;
        const auto pa = ea->port(c.fromPort);
        const auto pb = eb->port(c.toPort);
        if (!pa || !pb)
            return false;
        // Appareil affiché en photo : le câble part du bord, comme un trait libre.
        const QPointF ca = elementCenter(*ea), cb = elementCenter(*eb);
        if (ea->detailed) {
            *a = portScenePos(*ea, *pa);
            *da = portDirection(*pa);
        } else {
            *a = lineAnchor(*ea, eb->detailed ? portScenePos(*eb, *pb) : cb, da);
        }
        if (eb->detailed) {
            *b = portScenePos(*eb, *pb);
            *db = portDirection(*pb);
        } else {
            *b = lineAnchor(*eb, ea->detailed ? *a : ca, db);
        }
        return true;
    }
    if (!c.fromEl.isEmpty() && !ea)
        return false;
    if (!c.toEl.isEmpty() && !eb)
        return false;
    const QPointF refA = ea ? elementCenter(*ea) : c.freeA;
    const QPointF refB = eb ? elementCenter(*eb) : c.freeB;
    if (ea) {
        *a = lineAnchor(*ea, refB, da);
    } else {
        *a = c.freeA;
        *da = refB.x() >= refA.x() ? 1 : -1;
    }
    if (eb) {
        *b = lineAnchor(*eb, refA, db);
    } else {
        *b = c.freeB;
        *db = refA.x() >= refB.x() ? 1 : -1;
    }
    return true;
}

QSizeF symbolSize(const Element &e)
{
    const Template *t = e.tmpl();
    if (!t)
        return {30, 30};
    const double m = kPixelsPerMeter;
    switch (t->symbol) {
    case Symbol::PC: return {34, 42};
    case Symbol::Fresnel: return {38, 44};
    case Symbol::Profile: return {28, 62};
    case Symbol::Par: return {32, 46};
    case Symbol::ParLed: return {32, 32};
    case Symbol::MovingSpot: return {46, 46};
    case Symbol::MovingWash: return {48, 48};
    case Symbol::MovingBeam: return {40, 40};
    case Symbol::LedBar: return {50, 14};
    case Symbol::Strobe: return {46, 24};
    case Symbol::Blinder2: return {44, 24};
    case Symbol::Blinder4: return {44, 44};
    case Symbol::Cyclo: return {42, 34};
    case Symbol::FollowSpot: return {30, 72};
    case Symbol::LedPanel: return {62, 30};
    case Symbol::Fog: return {48, 30};
    case Symbol::Hazer: return {42, 30};
    case Symbol::Sunstrip: return {72, 16};
    case Symbol::Pipe: return {qMax(0.5, e.lengthM) * m, 8};
    case Symbol::Truss: return {qMax(0.5, e.lengthM) * m, 18};
    case Symbol::Tower: return {qMax(0.3, e.lengthM) * m, qMax(0.3, e.depthM) * m};
    case Symbol::Stage:
    case Symbol::Audience: return {qMax(1.0, e.lengthM) * m, qMax(1.0, e.depthM) * m};
    case Symbol::Screen: return {qMax(0.5, e.lengthM) * m, 10};
    default: return {30, 30};
    }
}

QVector<QPointF> orthogonalRoute(const QPointF &a, int da, const QPointF &b, int db, double bend)
{
    const QPointF a1 = a + QPointF(da * kStub, 0);
    const QPointF b1 = b + QPointF(db * kStub, 0);
    if (da == 1 && db == -1 && a1.x() <= b1.x()) {
        // Cas normal : sortie à droite, entrée à gauche plus loin.
        const double mx = (a1.x() + b1.x()) / 2 + bend;
        return {a, {mx, a.y()}, {mx, b.y()}, b};
    }
    if (da == -1 && db == 1 && b1.x() <= a1.x()) {
        const double mx = (a1.x() + b1.x()) / 2 + bend;
        return {a, {mx, a.y()}, {mx, b.y()}, b};
    }
    if (da == db) {
        // Même côté : on contourne par l'extérieur.
        const double x = (da > 0 ? qMax(a1.x(), b1.x()) : qMin(a1.x(), b1.x())) + bend;
        return {a, {x, a.y()}, {x, b.y()}, b};
    }
    // Retour en arrière : on passe entre les deux appareils.
    const double my = (a.y() + b.y()) / 2 + bend;
    return {a, a1, {a1.x(), my}, {b1.x(), my}, b1, b};
}

bool bendIsHorizontalDrag(const QPointF &a, int da, const QPointF &b, int db)
{
    return orthogonalRoute(a, da, b, db, 0).size() == 4;
}

QPainterPath cablePath(const QPointF &a, int da, const QPointF &b, int db, double bend, CableStyle style)
{
    QPainterPath path(a);
    if (style == CableStyle::Straight) {
        path.lineTo(b);
        return path;
    }
    if (style == CableStyle::Curved) {
        const double dx = qMax(60.0, std::abs(b.x() - a.x()) / 2 + std::abs(bend));
        path.cubicTo(a + QPointF(da * dx, 0), b + QPointF(db * dx, 0), b);
        return path;
    }
    // Orthogonal avec coins arrondis.
    QVector<QPointF> pts = orthogonalRoute(a, da, b, db, bend);
    // Retire les segments nuls (points confondus).
    QVector<QPointF> clean;
    for (const auto &p : pts)
        if (clean.isEmpty() || QLineF(clean.last(), p).length() > 0.01)
            clean << p;
    const double radius = 8;
    for (int i = 1; i < clean.size(); ++i) {
        const QPointF p = clean[i];
        if (i == clean.size() - 1) {
            path.lineTo(p);
            break;
        }
        const QPointF prev = clean[i - 1];
        const QPointF next = clean[i + 1];
        const double l1 = QLineF(prev, p).length();
        const double l2 = QLineF(p, next).length();
        const double r = qMin(radius, qMin(l1, l2) / 2);
        const QPointF in = p + (prev - p) * (r / qMax(l1, 0.001));
        const QPointF out = p + (next - p) * (r / qMax(l2, 0.001));
        path.lineTo(in);
        path.quadTo(p, out);
    }
    return path;
}

double snap(double v, double step)
{
    return std::round(v / step) * step;
}

} // namespace geom

// ---------------------------------------------------------------------------
// Modèles
// ---------------------------------------------------------------------------

namespace {

Note makeNote(NoteKind kind, const QRectF &r, const QString &text = {}, const QColor &c = {})
{
    Note n;
    n.uid = newUid();
    n.kind = kind;
    n.rect = r;
    n.text = text;
    n.color = c;
    return n;
}

} // namespace

Document Document::blank(Mode mode)
{
    Document d;
    d.mode = mode;
    d.date = QDate::currentDate().toString(QStringLiteral("dd/MM/yyyy"));
    if (mode == Mode::Video) {
        d.title = QObject::tr("Synoptique de régie");
        d.notes << makeNote(NoteKind::Legend, QRectF(900, 0, 260, 60), QObject::tr("Légende"));
        d.notes << makeNote(NoteKind::TitleBlock, QRectF(900, 420, 340, 130));
    } else {
        d.title = QObject::tr("Plan de feu");
        d.addElement(QStringLiteral("stage"), QPointF(0, 0));
        d.notes << makeNote(NoteKind::Legend, QRectF(380, -200, 280, 60), QObject::tr("Légende"));
        d.notes << makeNote(NoteKind::TitleBlock, QRectF(380, 180, 340, 130));
    }
    return d;
}

Document Document::example(Mode mode)
{
    Document d;
    d.mode = mode;
    d.date = QDate::currentDate().toString(QStringLiteral("dd/MM/yyyy"));
    d.author = QStringLiteral("Multitonic");

    if (mode == Mode::Video) {
        d.title = QObject::tr("Régie multicaméra — exemple");
        d.venue = QObject::tr("Plateau A");
        QHash<int, double> colY;
        auto place = [&](int col, const QString &tid, const QString &label,
                         const QHash<QString, int> &counts = {}) -> QString {
            const double x = col * 330;
            Element &e = d.addElement(tid, QPointF(x, colY.value(col, 0)));
            if (!label.isEmpty())
                e.label = label;
            e.portCounts = counts;
            colY[col] = geom::snap(colY.value(col, 0) + geom::deviceSize(e).height() + 30);
            return e.uid;
        };
        auto link = [&](const QString &a, const QString &pa, const QString &b, const QString &pb,
                        const QString &label = {}) {
            const QString uid = d.connect(a, pa, b, pb);
            if (!uid.isEmpty() && !label.isEmpty())
                d.cable(uid)->label = label;
        };

        // Plateau
        QStringList cams, ccus, rcps;
        for (int i = 1; i <= 3; ++i)
            cams << place(0, QStringLiteral("sony_hdc3500"), QStringLiteral("CAM %1").arg(i));
        const QString ptz1 = place(0, QStringLiteral("pana_ue150"), QStringLiteral("PTZ 1"));
        const QString ptz2 = place(0, QStringLiteral("pana_ue150"), QStringLiteral("PTZ 2"));
        const QString remote = place(0, QStringLiteral("pana_rp150"), QStringLiteral("REMOTE PTZ"));
        const QString mixer = place(0, QStringLiteral("mixer_12fx"), QStringLiteral("MIX SON"));
        // Contrôle caméras
        for (int i = 1; i <= 3; ++i)
            ccus << place(1, QStringLiteral("sony_hdcu3500"), QStringLiteral("CCU %1").arg(i));
        for (int i = 1; i <= 3; ++i)
            rcps << place(1, QStringLiteral("sony_rcp1500"), QStringLiteral("RCP %1").arg(i));
        const QString sw = place(1, QStringLiteral("switch24"), QStringLiteral("SWITCH"),
                                 {{QStringLiteral("a"), 4}, {QStringLiteral("b"), 4}});
        // Infrastructure
        const QString sync = place(2, QStringLiteral("tek_spg8000a"), QStringLiteral("SYNC"));
        const QString da = place(2, QStringLiteral("da_ref"), QStringLiteral("DA REF"));
        const QString hub = place(2, QStringLiteral("bmd_videohub_40"), QStringLiteral("GRILLE"),
                                  {{QStringLiteral("in"), 8}, {QStringLiteral("out"), 8}});
        const QString patch = place(2, QStringLiteral("patch_video"), QStringLiteral("PATCH"),
                                    {{QStringLiteral("in"), 4}, {QStringLiteral("out"), 4}});
        // Production
        const QString xvs = place(3, QStringLiteral("sony_xvs6000"), QStringLiteral("XVS"),
                                  {{QStringLiteral("in"), 12}, {QStringLiteral("out"), 6},
                                   {QStringLiteral("editor"), 1}});
        const QString panel = place(3, QStringLiteral("sony_icpx7000"), QStringLiteral("PUPITRE"));
        const QString gfx = place(3, QStringLiteral("ross_xpression"), QStringLiteral("XPRESSION"));
        const QString evs = place(3, QStringLiteral("evs_xtvia"), QStringLiteral("EVS A"),
                                  {{QStringLiteral("rec"), 4}, {QStringLiteral("play"), 2}, {QStringLiteral("rs422"), 1}});
        const QString lsm = place(3, QStringLiteral("evs_lsm_remote"), QStringLiteral("LSM A"));
        // Sorties
        const QString hd = place(4, QStringLiteral("bmd_hyperdeck_mini"), QStringLiteral("REC PGM"));
        const QString emb = place(4, QStringLiteral("embedder"), QStringLiteral("EMB"));
        const QString web = place(4, QStringLiteral("bmd_web_presenter"), QStringLiteral("STREAM"));
        const QString mv = place(4, QStringLiteral("bmd_multiview16"), QStringLiteral("MV"),
                                 {{QStringLiteral("in"), 8}});
        const QString tv = place(4, QStringLiteral("tv_55"), QStringLiteral("ÉCRAN MV"));
        const QString pvm = place(4, QStringLiteral("sony_pvm"), QStringLiteral("MONITEUR PGM"));

        for (int i = 0; i < 3; ++i) {
            link(cams[i], QStringLiteral("smpte"), ccus[i], QStringLiteral("smpte"));
            link(ccus[i], QStringLiteral("sdi1"), xvs, QStringLiteral("in%1").arg(i + 1), QStringLiteral("CAM %1").arg(i + 1));
            link(ccus[i], QStringLiteral("sdi2"), hub, QStringLiteral("in%1").arg(i + 1));
            link(rcps[i], QStringLiteral("rcp"), ccus[i], QStringLiteral("rcp"));
        }
        link(ptz1, QStringLiteral("sdi12"), xvs, QStringLiteral("in4"), QStringLiteral("PTZ 1"));
        link(ptz2, QStringLiteral("sdi12"), xvs, QStringLiteral("in5"), QStringLiteral("PTZ 2"));
        link(ptz1, QStringLiteral("ip"), sw, QStringLiteral("a1"));
        link(ptz2, QStringLiteral("ip"), sw, QStringLiteral("a2"));
        link(remote, QStringLiteral("lan"), sw, QStringLiteral("a3"));
        link(sync, QStringLiteral("bb1"), da, QStringLiteral("in"));
        link(da, QStringLiteral("out1"), xvs, QStringLiteral("ref"));
        link(da, QStringLiteral("out2"), hub, QStringLiteral("ref"));
        link(da, QStringLiteral("out3"), evs, QStringLiteral("ref"));
        link(hub, QStringLiteral("out1"), evs, QStringLiteral("rec1"));
        link(hub, QStringLiteral("out2"), evs, QStringLiteral("rec2"));
        link(hub, QStringLiteral("out3"), evs, QStringLiteral("rec3"));
        link(hub, QStringLiteral("out4"), patch, QStringLiteral("in1"));
        link(patch, QStringLiteral("out1"), xvs, QStringLiteral("in6"), QStringLiteral("EXT"));
        link(evs, QStringLiteral("play1"), xvs, QStringLiteral("in7"), QStringLiteral("REPLAY"));
        link(gfx, QStringLiteral("fill1"), xvs, QStringLiteral("in8"), QStringLiteral("FILL"));
        link(gfx, QStringLiteral("key1"), xvs, QStringLiteral("in9"), QStringLiteral("KEY"));
        link(lsm, QStringLiteral("rs422"), evs, QStringLiteral("rs4221"));
        link(panel, QStringLiteral("lan"), xvs, QStringLiteral("panel"));
        link(xvs, QStringLiteral("out1"), emb, QStringLiteral("sdi"), QStringLiteral("PGM"));
        link(xvs, QStringLiteral("out2"), hd, QStringLiteral("sdi"), QStringLiteral("PGM"));
        link(xvs, QStringLiteral("out3"), pvm, QStringLiteral("sdi1"), QStringLiteral("PGM"));
        link(xvs, QStringLiteral("out4"), mv, QStringLiteral("in1"), QStringLiteral("PGM"));
        link(xvs, QStringLiteral("out5"), mv, QStringLiteral("in2"), QStringLiteral("PVW"));
        link(hd, QStringLiteral("out1"), xvs, QStringLiteral("in10"), QStringLiteral("PLAY"));
        link(mixer, QStringLiteral("mainl"), emb, QStringLiteral("ana1"));
        link(mixer, QStringLiteral("mainr"), emb, QStringLiteral("ana2"));
        link(emb, QStringLiteral("out"), web, QStringLiteral("sdi"), QStringLiteral("PGM + son"));
        link(mv, QStringLiteral("hdmi"), tv, QStringLiteral("hdmi1"));

        // Zones et cartouche.
        auto bounds = [&](int col) {
            QRectF r;
            for (const auto &e : d.elements)
                if (qFuzzyCompare(e.pos.x() + 1, col * 330.0 + 1))
                    r = r.united(QRectF(e.pos, geom::deviceSize(e)));
            return r;
        };
        const QRectF plateau = bounds(0).adjusted(-30, -50, 30, 30);
        QRectF regie = bounds(1).united(bounds(2)).united(bounds(3)).united(bounds(4)).adjusted(-30, -50, 30, 30);
        d.notes << makeNote(NoteKind::Zone, plateau, QObject::tr("PLATEAU"), QColor(0x3B, 0x82, 0xF6));
        d.notes << makeNote(NoteKind::Zone, regie, QObject::tr("RÉGIE"), QColor(0x8B, 0x5C, 0xF6));
        d.notes << makeNote(NoteKind::Legend, QRectF(regie.right() + 40, regie.top(), 270, 60), QObject::tr("Légende"));
        d.notes << makeNote(NoteKind::TitleBlock, QRectF(regie.right() + 40, regie.bottom() - 130, 340, 130));
        return d;
    }

    // ---- Plan de feu ----------------------------------------------------------------------
    d.title = QObject::tr("Plan de feu — exemple");
    d.venue = QObject::tr("Théâtre municipal");
    const double m = kPixelsPerMeter;
    Element &stage = d.addElement(QStringLiteral("stage"), QPointF(0, 0));
    stage.lengthM = 12;
    stage.depthM = 8;
    Element &cyc = d.addElement(QStringLiteral("screen"), QPointF(0, -4.8 * m));
    cyc.lengthM = 11;
    Element &aud = d.addElement(QStringLiteral("audience"), QPointF(0, 11 * m));
    aud.lengthM = 14;
    aud.depthM = 6;

    struct Pipe { double y; double len; QString label; };
    const QVector<Pipe> pipes = {{6.0, 12, QObject::tr("Face")},
                                 {1.5, 12, QObject::tr("Perche 1")},
                                 {-1.0, 12, QObject::tr("Perche 2")},
                                 {-2.8, 12, QObject::tr("Contre")}};
    for (const auto &p : pipes) {
        Element &e = d.addElement(p.y > 4 ? QStringLiteral("truss") : QStringLiteral("pipe"), QPointF(0, p.y * m));
        e.lengthM = p.len;
        e.label = p.label;
    }
    auto row = [&](const QString &tid, double y, const QVector<double> &xs, double rot, const QString &gel = {},
                   const QColor &c = {}) {
        for (double x : xs) {
            Element &e = d.addElement(tid, QPointF(x * m, y * m));
            e.rotation = rot;
            e.gel = gel;
            e.color = c;
        }
    };
    row(QStringLiteral("decoupe_614"), 6.0, {-4.5, -2.7, -0.9, 0.9, 2.7, 4.5}, 0, QStringLiteral("L201"),
        QColor(0xCF, 0xE3, 0xFF));
    row(QStringLiteral("pc_1k"), 1.5, {-5, -3, -1, 1, 3, 5}, 0, QStringLiteral("L202"), QColor(0xE6, 0xF0, 0xFF));
    row(QStringLiteral("lyre_wash"), -1.0, {-4.5, -1.5, 1.5, 4.5}, 0);
    row(QStringLiteral("lyre_spot"), -1.0, {-3, 0, 3}, 0);
    row(QStringLiteral("par_led"), -2.8, {-5, -3, -1, 1, 3, 5}, 180, {}, QColor(0x60, 0xA5, 0xFA));
    // Les horiziodes éclairent le cyclo, derrière elles.
    row(QStringLiteral("cyclo_1k"), -2.8, {-4, -2, 0, 2, 4}, 0, QStringLiteral("L119"), QColor(0x25, 0x63, 0xEB));
    // Latéraux sur pieds, à jardin et à cour.
    for (double y : {-2.0, 0.5}) {
        Element &j = d.addElement(QStringLiteral("decoupe_s4"), QPointF(-7.2 * m, y * m));
        j.rotation = 90;
        j.gel = QStringLiteral("L162");
        Element &c = d.addElement(QStringLiteral("decoupe_s4"), QPointF(7.2 * m, y * m));
        c.rotation = -90;
        c.gel = QStringLiteral("L162");
    }
    Element &haze = d.addElement(QStringLiteral("hazer"), QPointF(-7.2 * m, -3.6 * m));
    haze.rotation = 90;
    d.autoNumberChannels();
    d.autoAddress();
    d.notes << makeNote(NoteKind::Legend, QRectF(9.4 * m, -5 * m, 290, 60), QObject::tr("Légende"));
    d.notes << makeNote(NoteKind::TitleBlock, QRectF(9.4 * m, 6.2 * m, 340, 130));
    return d;
}

} // namespace mt::schema
