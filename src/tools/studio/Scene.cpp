#include "tools/studio/Scene.h"

#include <QPainter>
#include <QUuid>

#include <cmath>

namespace mt::studio {

QVariantMap ItemTransform::toMap() const
{
    return {{"x", pos.x()},           {"y", pos.y()},          {"rot", rotation},
            {"sx", scale.width()},    {"sy", scale.height()},  {"bounds", int(boundsType)},
            {"bw", bounds.width()},   {"bh", bounds.height()}, {"cl", cropLeft},
            {"ct", cropTop},          {"cr", cropRight},       {"cb", cropBottom},
            {"fh", flipH},            {"fv", flipV}};
}

ItemTransform ItemTransform::fromMap(const QVariantMap &m)
{
    ItemTransform t;
    t.pos = QPointF(m.value("x", 0).toDouble(), m.value("y", 0).toDouble());
    t.rotation = m.value("rot", 0).toDouble();
    t.scale = QSizeF(m.value("sx", 1).toDouble(), m.value("sy", 1).toDouble());
    t.boundsType = BoundsType(qBound(0, m.value("bounds", 0).toInt(), int(BoundsType::MaxOnly)));
    t.bounds = QSizeF(m.value("bw", 0).toDouble(), m.value("bh", 0).toDouble());
    t.cropLeft = qMax(0, m.value("cl", 0).toInt());
    t.cropTop = qMax(0, m.value("ct", 0).toInt());
    t.cropRight = qMax(0, m.value("cr", 0).toInt());
    t.cropBottom = qMax(0, m.value("cb", 0).toInt());
    t.flipH = m.value("fh", false).toBool();
    t.flipV = m.value("fv", false).toBool();
    return t;
}

bool ItemTransform::operator==(const ItemTransform &o) const
{
    return pos == o.pos && qFuzzyCompare(rotation + 1, o.rotation + 1) && scale == o.scale
        && boundsType == o.boundsType && bounds == o.bounds && cropLeft == o.cropLeft && cropTop == o.cropTop
        && cropRight == o.cropRight && cropBottom == o.cropBottom && flipH == o.flipH && flipV == o.flipV;
}

ItemGeometry computeGeometry(const ItemTransform &t, const QSize &sourceSize)
{
    ItemGeometry g;
    const int sw = qMax(1, sourceSize.width());
    const int sh = qMax(1, sourceSize.height());
    const int cl = qMin(t.cropLeft, sw - 1), cr = qMin(t.cropRight, sw - 1 - cl);
    const int ct = qMin(t.cropTop, sh - 1), cb = qMin(t.cropBottom, sh - 1 - ct);
    g.sourceRect = QRect(cl, ct, qMax(1, sw - cl - cr), qMax(1, sh - ct - cb));
    const double cw = g.sourceRect.width(), ch = g.sourceRect.height();

    if (t.boundsType == BoundsType::None || t.bounds.width() <= 0 || t.bounds.height() <= 0) {
        g.box = QSizeF(cw * std::fabs(t.scale.width()), ch * std::fabs(t.scale.height()));
        g.drawRect = QRectF(QPointF(0, 0), g.box);
    } else {
        g.box = t.bounds;
        const double bw = t.bounds.width(), bh = t.bounds.height();
        double w = bw, h = bh;
        switch (t.boundsType) {
        case BoundsType::Stretch:
            break;
        case BoundsType::ScaleInner: {
            const double k = std::min(bw / cw, bh / ch);
            w = cw * k;
            h = ch * k;
            break;
        }
        case BoundsType::ScaleOuter: {
            const double k = std::max(bw / cw, bh / ch);
            w = cw * k;
            h = ch * k;
            g.clip = true;
            break;
        }
        case BoundsType::ScaleToWidth:
            w = bw;
            h = ch * bw / cw;
            g.clip = h > bh;
            break;
        case BoundsType::ScaleToHeight:
            h = bh;
            w = cw * bh / ch;
            g.clip = w > bw;
            break;
        case BoundsType::MaxOnly: {
            const double k = std::min(1.0, std::min(bw / cw, bh / ch));
            w = cw * k;
            h = ch * k;
            break;
        }
        case BoundsType::None:
            break;
        }
        g.drawRect = QRectF((bw - w) / 2, (bh - h) / 2, w, h);
    }

    QTransform m;
    m.translate(t.pos.x() + g.box.width() / 2, t.pos.y() + g.box.height() / 2);
    m.rotate(t.rotation);
    m.translate(-g.box.width() / 2, -g.box.height() / 2);
    g.toCanvas = m;
    return g;
}

QVariantMap SceneItem::toMap() const
{
    return {{"id", id},       {"source", sourceId}, {"visible", visible}, {"locked", locked},
            {"transform", transform.toMap()}, {"blend", blend}, {"smooth", smooth}};
}

SceneItem SceneItem::fromMap(const QVariantMap &m)
{
    SceneItem i;
    i.id = m.value("id").toString();
    if (i.id.isEmpty())
        i.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    i.sourceId = m.value("source").toString();
    i.visible = m.value("visible", true).toBool();
    i.locked = m.value("locked", false).toBool();
    i.transform = ItemTransform::fromMap(m.value("transform").toMap());
    i.blend = m.value("blend", QStringLiteral("normal")).toString();
    i.smooth = m.value("smooth", true).toBool();
    return i;
}

QVariantMap Scene::toMap() const
{
    QVariantList list;
    for (const SceneItem &i : items)
        list.append(i.toMap());
    return {{"id", id}, {"name", name}, {"items", list}};
}

Scene Scene::fromMap(const QVariantMap &m)
{
    Scene s;
    s.id = m.value("id").toString();
    if (s.id.isEmpty())
        s.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    s.name = m.value("name").toString();
    for (const QVariant &v : m.value("items").toList())
        s.items.append(SceneItem::fromMap(v.toMap()));
    return s;
}

int Scene::indexOfItem(const QString &itemId) const
{
    for (int i = 0; i < items.size(); ++i)
        if (items.at(i).id == itemId)
            return i;
    return -1;
}

SceneItem *Scene::item(const QString &itemId)
{
    const int i = indexOfItem(itemId);
    return i >= 0 ? &items[i] : nullptr;
}

const SceneItem *Scene::item(const QString &itemId) const
{
    const int i = indexOfItem(itemId);
    return i >= 0 ? &items.at(i) : nullptr;
}

QVariantMap TransitionSpec::toMap() const
{
    return {{"type", type}, {"duration", durationMs}, {"color", color.name()}, {"direction", direction},
            {"softness", softness}};
}

TransitionSpec TransitionSpec::fromMap(const QVariantMap &m)
{
    TransitionSpec t;
    t.type = m.value("type", t.type).toString();
    t.durationMs = qBound(0, m.value("duration", t.durationMs).toInt(), 20000);
    t.color = QColor(m.value("color", QStringLiteral("#000000")).toString());
    t.direction = m.value("direction", t.direction).toString();
    t.softness = qBound(0.0, m.value("softness", t.softness).toDouble(), 1.0);
    return t;
}

QList<TransitionType> transitionTypes()
{
    return {{"cut", QObject::tr("Coupure"), false, false},
            {"fade", QObject::tr("Fondu"), false, false},
            {"fade_color", QObject::tr("Fondu vers une couleur"), false, true},
            {"slide", QObject::tr("Glissement"), true, false},
            {"swipe", QObject::tr("Balayage par-dessus"), true, false},
            {"wipe", QObject::tr("Volet adouci"), true, false},
            {"zoom", QObject::tr("Zoom"), false, false},
            {"blur", QObject::tr("Flou enchaîné"), false, false}};
}

namespace {

double ease(double p)
{
    // Courbe douce (ease-in-out cubique).
    return p < 0.5 ? 4 * p * p * p : 1 - std::pow(-2 * p + 2, 3) / 2;
}

QPointF directionVector(const QString &dir, const QSize &size)
{
    if (dir == QLatin1String("right"))
        return {double(size.width()), 0};
    if (dir == QLatin1String("up"))
        return {0, -double(size.height())};
    if (dir == QLatin1String("down"))
        return {0, double(size.height())};
    return {-double(size.width()), 0};
}

QImage blurred(const QImage &src, double amount)
{
    if (amount <= 0.01)
        return src;
    // Flou rapide par réduction puis agrandissement lissé.
    const double k = 1.0 + amount * 23.0;
    const QSize small(qMax(1, int(src.width() / k)), qMax(1, int(src.height() / k)));
    return src.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

} // namespace

QImage blendTransition(const QImage &from, const QImage &to, const TransitionSpec &spec, double p)
{
    p = qBound(0.0, p, 1.0);
    const QSize size = to.isNull() ? from.size() : to.size();
    if (spec.type == QLatin1String("cut") || p >= 1.0)
        return to;
    if (p <= 0.0)
        return from;
    QImage out(size, QImage::Format_RGB32);
    out.fill(Qt::black);
    QPainter g(&out);
    g.setRenderHint(QPainter::SmoothPixmapTransform);
    const double e = ease(p);

    if (spec.type == QLatin1String("fade_color")) {
        if (p < 0.5) {
            g.drawImage(0, 0, from);
            QColor c = spec.color;
            c.setAlphaF(p * 2);
            g.fillRect(out.rect(), c);
        } else {
            g.drawImage(0, 0, to);
            QColor c = spec.color;
            c.setAlphaF((1 - p) * 2);
            g.fillRect(out.rect(), c);
        }
    } else if (spec.type == QLatin1String("slide")) {
        const QPointF d = directionVector(spec.direction, size);
        g.drawImage(d * e, from);
        g.drawImage(d * e - d, to);
    } else if (spec.type == QLatin1String("swipe")) {
        const QPointF d = directionVector(spec.direction, size);
        g.drawImage(0, 0, from);
        g.drawImage(-d * (1 - e), to);
    } else if (spec.type == QLatin1String("wipe")) {
        g.drawImage(0, 0, from);
        // Masque en dégradé qui balaie l'image d'arrivée.
        QImage masked = to.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter mp(&masked);
        mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        const bool horizontal = spec.direction == QLatin1String("left") || spec.direction == QLatin1String("right");
        const double len = horizontal ? size.width() : size.height();
        const double soft = qMax(1.0, spec.softness * len);
        const double edge = -soft + e * (len + soft * 2);
        QPointF a, b;
        if (spec.direction == QLatin1String("right")) {
            a = {edge - soft, 0};
            b = {edge, 0};
        } else if (spec.direction == QLatin1String("left")) {
            a = {len - edge + soft, 0};
            b = {len - edge, 0};
        } else if (spec.direction == QLatin1String("down")) {
            a = {0, edge - soft};
            b = {0, edge};
        } else {
            a = {0, len - edge + soft};
            b = {0, len - edge};
        }
        QLinearGradient grad(a, b);
        grad.setColorAt(0, QColor(0, 0, 0, 255));
        grad.setColorAt(1, QColor(0, 0, 0, 0));
        mp.fillRect(masked.rect(), grad);
        mp.end();
        g.drawImage(0, 0, masked);
    } else if (spec.type == QLatin1String("zoom")) {
        g.drawImage(0, 0, from);
        const double s = 0.6 + 0.4 * e;
        const QSizeF z(size.width() * s, size.height() * s);
        g.setOpacity(e);
        g.drawImage(QRectF(QPointF((size.width() - z.width()) / 2, (size.height() - z.height()) / 2), z), to);
    } else if (spec.type == QLatin1String("blur")) {
        const double amount = 1 - std::fabs(p * 2 - 1);
        g.drawImage(0, 0, blurred(from, amount));
        g.setOpacity(e);
        g.drawImage(0, 0, blurred(to, amount));
    } else { // fondu
        g.drawImage(0, 0, from);
        g.setOpacity(p);
        g.drawImage(0, 0, to);
    }
    return out;
}

} // namespace mt::studio
