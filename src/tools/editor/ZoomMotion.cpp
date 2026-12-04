#include "tools/editor/ZoomMotion.h"

#include "tools/editor/RenderGraph.h"

#include <QObject>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

QJsonObject ZoomKey::toJson() const
{
    return {{"t", time}, {"scale", scale}, {"x", center.x()}, {"y", center.y()}, {"ease", zoom::easeKey(ease)}};
}

ZoomKey ZoomKey::fromJson(const QJsonObject &o)
{
    ZoomKey k;
    k.time = o.value("t").toDouble();
    k.scale = o.value("scale").toDouble(1);
    k.center = QPointF(o.value("x").toDouble(0.5), o.value("y").toDouble(0.5));
    k.ease = zoom::easeFrom(o.value("ease").toString());
    return k;
}

namespace zoom {

const QVector<EaseKind> &eases()
{
    static const QVector<EaseKind> list{
        {ZoomEase::Smooth, QStringLiteral("smooth"), QObject::tr("Douce")},
        {ZoomEase::Linear, QStringLiteral("linear"), QObject::tr("Linéaire")},
        {ZoomEase::EaseIn, QStringLiteral("in"), QObject::tr("Accélère")},
        {ZoomEase::EaseOut, QStringLiteral("out"), QObject::tr("Freine (punch)")},
        {ZoomEase::Hold, QStringLiteral("hold"), QObject::tr("Saut net")},
    };
    return list;
}

QString easeKey(ZoomEase e)
{
    for (const EaseKind &k : eases())
        if (k.id == e)
            return k.key;
    return QStringLiteral("smooth");
}

ZoomEase easeFrom(const QString &key)
{
    for (const EaseKind &k : eases())
        if (k.key == key)
            return k.id;
    return ZoomEase::Smooth;
}

double ease(ZoomEase e, double p)
{
    p = std::clamp(p, 0.0, 1.0);
    switch (e) {
    case ZoomEase::Linear: return p;
    case ZoomEase::Smooth: return (1 - std::cos(kPi * p)) / 2;
    case ZoomEase::EaseIn: return 1 - std::cos(kPi * p / 2);
    case ZoomEase::EaseOut: return std::sin(kPi * p / 2);
    case ZoomEase::Hold: return p >= 1 ? 1 : 0;
    }
    return p;
}

void normalize(QVector<ZoomKey> &keys)
{
    for (ZoomKey &k : keys) {
        k.time = std::isfinite(k.time) ? std::max(0.0, k.time) : 0.0;
        k.scale = std::clamp(std::isfinite(k.scale) ? k.scale : 1.0, kMinScale, kMaxScale);
        k.center = QPointF(std::clamp(k.center.x(), 0.0, 1.0), std::clamp(k.center.y(), 0.0, 1.0));
    }
    std::stable_sort(keys.begin(), keys.end(), [](const ZoomKey &a, const ZoomKey &b) { return a.time < b.time; });
    // Deux images clés au même instant : la dernière l'emporte.
    QVector<ZoomKey> out;
    for (const ZoomKey &k : keys) {
        if (!out.isEmpty() && std::abs(out.last().time - k.time) < 1e-3)
            out.last() = k;
        else
            out.append(k);
    }
    if (out.size() > kMaxKeys)
        out.resize(kMaxKeys);
    keys = out;
}

State evaluate(const QVector<ZoomKey> &keys, double t)
{
    State s;
    if (keys.isEmpty())
        return s;
    if (t <= keys.first().time)
        return {keys.first().scale, keys.first().center};
    if (t >= keys.last().time)
        return {keys.last().scale, keys.last().center};
    for (int i = 0; i + 1 < keys.size(); ++i) {
        const ZoomKey &a = keys.at(i), &b = keys.at(i + 1);
        if (t >= b.time)
            continue;
        const double dt = b.time - a.time;
        const double e = dt > 1e-9 ? ease(a.ease, (t - a.time) / dt) : 1.0;
        s.scale = a.scale + (b.scale - a.scale) * e;
        s.center = a.center + (b.center - a.center) * e;
        return s;
    }
    return {keys.last().scale, keys.last().center};
}

QRectF sourceRect(const State &s)
{
    const double z = std::clamp(s.scale, kMinScale, kMaxScale);
    const double w = 1 / z;
    const double left = std::clamp(s.center.x() - w / 2, 0.0, 1 - w);
    const double top = std::clamp(s.center.y() - w / 2, 0.0, 1 - w);
    return QRectF(left, top, w, w);
}

bool isActive(const QVector<ZoomKey> &keys)
{
    for (const ZoomKey &k : keys)
        if (k.scale > 1.0005)
            return true;
    return false;
}

void apply(QImage &image, const QVector<ZoomKey> &keys, double t)
{
    if (!isActive(keys) || image.isNull())
        return;
    const QRectF r = sourceRect(evaluate(keys, t));
    if (r.width() > 0.9999)
        return;
    const QImage src = image.copy();
    const double W = image.width(), H = image.height();
    QPainter p(&image);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(QRectF(0, 0, W, H), src, QRectF(r.x() * W, r.y() * H, r.width() * W, r.height() * H));
}

namespace {

using render::number;

QString easeExpr(ZoomEase e, const QString &p)
{
    switch (e) {
    case ZoomEase::Linear: return p;
    case ZoomEase::Smooth: return QStringLiteral("(1-cos(PI*%1))/2").arg(p);
    case ZoomEase::EaseIn: return QStringLiteral("(1-cos(PI*%1/2))").arg(p);
    case ZoomEase::EaseOut: return QStringLiteral("sin(PI*%1/2)").arg(p);
    case ZoomEase::Hold: return QStringLiteral("gte(%1,1)").arg(p);
    }
    return p;
}

// Expression d'une grandeur (zoom, x ou y du point visé) en fonction du numéro d'image « in ».
// Somme des variations de chaque segment : v0 + Σ Δv·courbe(progression du segment).
template <typename Get>
QString channelExpr(const QVector<ZoomKey> &keys, double fps, Get get)
{
    QString e = number(get(keys.first()));
    for (int i = 0; i + 1 < keys.size(); ++i) {
        const ZoomKey &a = keys.at(i), &b = keys.at(i + 1);
        const double dv = get(b) - get(a);
        if (std::abs(dv) < 1e-6)
            continue;
        const double dt = std::max(1e-3, b.time - a.time);
        // progression = clip((t − ta) / dt, 0, 1) avec t = (in − 1) / fps : le filtre perspective
        // numérote les images à partir de 1.
        const QString p = QStringLiteral("clip((in-1)*%1-%2,0,1)").arg(number(1 / (fps * dt)), number(a.time / dt));
        e += QStringLiteral("%1%2*%3").arg(dv >= 0 ? QStringLiteral("+") : QString(), number(dv), easeExpr(a.ease, p));
    }
    return e;
}

} // namespace

QString filter(const QVector<ZoomKey> &input, double fps)
{
    QVector<ZoomKey> keys = input;
    normalize(keys);
    if (!isActive(keys))
        return {};
    fps = fps > 0 ? fps : 30;
    const QString S = channelExpr(keys, fps, [](const ZoomKey &k) { return k.scale; });
    const QString X = channelExpr(keys, fps, [](const ZoomKey &k) { return k.center.x(); });
    const QString Y = channelExpr(keys, fps, [](const ZoomKey &k) { return k.center.y(); });
    // ld(0) = zoom, ld(1) = coordonnée du point visé ; bord gauche (ou haut) borné dans l'image.
    const QString lo = QStringLiteral("st(0,%1);st(1,%2);%3*clip(ld(1)-0.5/ld(0),0,1-1/ld(0))");
    const QString hi = QStringLiteral("st(0,%1);st(1,%2);%3*(clip(ld(1)-0.5/ld(0),0,1-1/ld(0))+1/ld(0))");
    const QString x0 = lo.arg(S, X, QStringLiteral("W")), x1 = hi.arg(S, X, QStringLiteral("W"));
    const QString y0 = lo.arg(S, Y, QStringLiteral("H")), y1 = hi.arg(S, Y, QStringLiteral("H"));
    return QStringLiteral("perspective=x0='%1':y0='%3':x1='%2':y1='%3':x2='%1':y2='%4':x3='%2':y3='%4':eval=frame")
        .arg(x0, x1, y0, y1);
}

const QVector<Preset> &presets()
{
    static const QVector<Preset> list{
        {QStringLiteral("zoom_in"), QObject::tr("Zoom avant"), QObject::tr("Avance doucement vers le centre."), true},
        {QStringLiteral("zoom_out"), QObject::tr("Zoom arrière"), QObject::tr("Part de près et recule."), true},
        {QStringLiteral("punch_in"), QObject::tr("Zoom rapide"), QObject::tr("Zoom brusque au début, puis reste serré."),
         true},
        {QStringLiteral("punch_out"), QObject::tr("Dézoom rapide"), QObject::tr("Part serré et s'ouvre d'un coup."),
         true},
        {QStringLiteral("in_out"), QObject::tr("Aller-retour"), QObject::tr("Zoome jusqu'au milieu du clip puis revient."),
         true},
        {QStringLiteral("focus"), QObject::tr("Zoom sur un point"),
         QObject::tr("Glisse et zoome vers le point choisi sur l'aperçu."), true},
        {QStringLiteral("pulse"), QObject::tr("Battements"), QObject::tr("Petits zooms rythmés, deux par seconde."),
         true},
        {QStringLiteral("slow"), QObject::tr("Zoom lent"), QObject::tr("Zoom très lent et régulier (Ken Burns)."), true},
        {QStringLiteral("pan_right"), QObject::tr("Panoramique →"), QObject::tr("Image zoomée qui glisse vers la droite."),
         false},
        {QStringLiteral("pan_left"), QObject::tr("Panoramique ←"), QObject::tr("Image zoomée qui glisse vers la gauche."),
         false},
        {QStringLiteral("pan_down"), QObject::tr("Panoramique ↓"), QObject::tr("Image zoomée qui descend."), false},
        {QStringLiteral("pan_up"), QObject::tr("Panoramique ↑"), QObject::tr("Image zoomée qui monte."), false},
    };
    return list;
}

const Preset *preset(const QString &id)
{
    for (const Preset &p : presets())
        if (p.id == id)
            return &p;
    return nullptr;
}

QVector<ZoomKey> makePreset(const QString &id, double length, double intensity, const QPointF &point)
{
    const double L = std::max(0.2, length);
    const double a = std::clamp(intensity / 100.0, 0.0, 1.0);
    const QPointF c(0.5, 0.5);
    auto key = [](double t, double s, QPointF center, ZoomEase e = ZoomEase::Smooth) {
        ZoomKey k;
        k.time = t;
        k.scale = s;
        k.center = center;
        k.ease = e;
        return k;
    };
    QVector<ZoomKey> k;
    const double fast = std::min(0.35, L / 2);
    if (id == QLatin1String("zoom_in")) {
        k = {key(0, 1, point), key(L, 1 + 0.6 * a, point)};
    } else if (id == QLatin1String("zoom_out")) {
        k = {key(0, 1 + 0.6 * a, point), key(L, 1, point)};
    } else if (id == QLatin1String("punch_in")) {
        k = {key(0, 1, point, ZoomEase::EaseOut), key(fast, 1 + 0.8 * a, point), key(L, 1 + 0.8 * a, point)};
    } else if (id == QLatin1String("punch_out")) {
        k = {key(0, 1 + 0.8 * a, point, ZoomEase::EaseOut), key(fast, 1, point), key(L, 1, point)};
    } else if (id == QLatin1String("in_out")) {
        k = {key(0, 1, point), key(L / 2, 1 + 0.6 * a, point), key(L, 1, point)};
    } else if (id == QLatin1String("focus")) {
        const double t = std::min(0.8, L / 2);
        k = {key(0, 1, c), key(t, 1 + 1.5 * a, point), key(L, 1 + 1.5 * a, point)};
    } else if (id == QLatin1String("pulse")) {
        // Un battement = zoom brusque puis retour en douceur. Le nombre d'images clés est limité :
        // sur un long clip, les battements s'espacent.
        const int maxBeats = (kMaxKeys - 1) / 2;
        const double period = std::max(0.5, L / maxBeats);
        const double up = std::min(0.12, period / 3);
        for (double t = 0; t + up < L - 1e-6 && k.size() + 2 <= kMaxKeys - 1; t += period) {
            k << key(t, 1, point, ZoomEase::EaseOut) << key(t + up, 1 + 0.25 * a, point, ZoomEase::Smooth);
        }
        const double last = k.isEmpty() ? 0 : k.last().time;
        k << key(std::min(L, last + period - up), 1, point);
    } else if (id == QLatin1String("slow")) {
        k = {key(0, 1, point, ZoomEase::Linear), key(L, 1 + 0.3 * a, point)};
    } else if (id.startsWith(QLatin1String("pan_"))) {
        const double s = 1 + 0.15 + 0.45 * a;
        QPointF from = c, to = c;
        if (id == QLatin1String("pan_right"))
            from.setX(0), to.setX(1);
        else if (id == QLatin1String("pan_left"))
            from.setX(1), to.setX(0);
        else if (id == QLatin1String("pan_down"))
            from.setY(0), to.setY(1);
        else
            from.setY(1), to.setY(0);
        k = {key(0, s, from), key(L, s, to)};
    }
    normalize(k);
    return k;
}

} // namespace zoom

} // namespace mt::editor
