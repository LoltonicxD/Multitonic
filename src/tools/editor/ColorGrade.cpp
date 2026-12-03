#include "tools/editor/ColorGrade.h"

#include "tools/editor/ColorLut.h"

#include <QJsonArray>
#include <QObject>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

constexpr float kLumaR = 0.2126f, kLumaG = 0.7152f, kLumaB = 0.0722f;

inline float luma(const Rgb &c)
{
    return kLumaR * c.r + kLumaG * c.g + kLumaB * c.b;
}
inline float clamp01(float v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}
inline Rgb mix(const Rgb &a, const Rgb &b, float t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

// Vecteur de couleur « à somme nulle » d'une roue : décale la teinte sans changer la luminosité moyenne.
Rgb wheelVector(const ColorWheel &w, float scale)
{
    if (w.isNeutral())
        return {0, 0, 0};
    const double h = std::fmod(std::fmod(w.hue, 360.0) + 360.0, 360.0) / 60.0;
    const double x = 1 - std::abs(std::fmod(h, 2.0) - 1);
    double r = 0, g = 0, b = 0;
    switch (int(h)) {
    case 0: r = 1; g = x; break;
    case 1: r = x; g = 1; break;
    case 2: g = 1; b = x; break;
    case 3: g = x; b = 1; break;
    case 4: r = x; b = 1; break;
    default: r = 1; b = x; break;
    }
    const double mean = (r + g + b) / 3;
    r -= mean; g -= mean; b -= mean;
    const double peak = std::max({std::abs(r), std::abs(g), std::abs(b)});
    const double k = peak > 0 ? w.amount * scale / peak : 0;
    return {float(r * k), float(g * k), float(b * k)};
}

QJsonArray pointsToJson(const QVector<QPointF> &pts)
{
    QJsonArray a;
    for (const QPointF &p : pts)
        a.append(QJsonArray{p.x(), p.y()});
    return a;
}

QVector<QPointF> pointsFromJson(const QJsonValue &v)
{
    QVector<QPointF> pts;
    for (const QJsonValue &p : v.toArray()) {
        const QJsonArray xy = p.toArray();
        if (xy.size() == 2)
            pts.append(QPointF(qBound(0.0, xy[0].toDouble(), 1.0), qBound(0.0, xy[1].toDouble(), 1.0)));
    }
    return pts;
}

QJsonObject wheelToJson(const ColorWheel &w)
{
    return {{"hue", w.hue}, {"amount", w.amount}};
}

ColorWheel wheelFromJson(const QJsonValue &v)
{
    const QJsonObject o = v.toObject();
    return {o.value("hue").toDouble(), qBound(0.0, o.value("amount").toDouble(), 1.0)};
}

} // namespace

// ---------------------------------------------------------------------------
// ColorGrade
// ---------------------------------------------------------------------------

bool ColorGrade::hasAdjustments() const
{
    return exposure != 0 || brightness != 0 || contrast != 0 || highlights != 0 || shadows != 0
        || whites != 0 || blacks != 0 || temperature != 0 || tint != 0 || saturation != 0
        || vibrance != 0 || hue != 0 || fade != 0 || !lift.isNeutral() || !gamma.isNeutral()
        || !gain.isNeutral() || !ToneCurve::isIdentityCurve(curveMaster)
        || !ToneCurve::isIdentityCurve(curveRed) || !ToneCurve::isIdentityCurve(curveGreen)
        || !ToneCurve::isIdentityCurve(curveBlue);
}

bool ColorGrade::isIdentity() const
{
    const bool filterActive = !filter.isEmpty() && filterIntensity > 0 && findFilter(filter);
    const bool lutActive = !lutPath.isEmpty() && lutIntensity > 0;
    return !filterActive && !lutActive && !hasAdjustments();
}

bool ColorGrade::operator==(const ColorGrade &o) const
{
    return exposure == o.exposure && brightness == o.brightness && contrast == o.contrast
        && highlights == o.highlights && shadows == o.shadows && whites == o.whites
        && blacks == o.blacks && temperature == o.temperature && tint == o.tint
        && saturation == o.saturation && vibrance == o.vibrance && hue == o.hue && fade == o.fade
        && lift == o.lift && gamma == o.gamma && gain == o.gain && curveMaster == o.curveMaster
        && curveRed == o.curveRed && curveGreen == o.curveGreen && curveBlue == o.curveBlue
        && filter == o.filter && filterIntensity == o.filterIntensity && lutPath == o.lutPath
        && lutIntensity == o.lutIntensity;
}

QJsonObject ColorGrade::toJson() const
{
    QJsonObject o;
    auto put = [&o](const char *key, double v) {
        if (v != 0)
            o.insert(QLatin1String(key), v);
    };
    put("exposure", exposure);
    put("brightness", brightness);
    put("contrast", contrast);
    put("highlights", highlights);
    put("shadows", shadows);
    put("whites", whites);
    put("blacks", blacks);
    put("temperature", temperature);
    put("tint", tint);
    put("saturation", saturation);
    put("vibrance", vibrance);
    put("hue", hue);
    put("fade", fade);
    if (!lift.isNeutral())
        o.insert("lift", wheelToJson(lift));
    if (!gamma.isNeutral())
        o.insert("gamma", wheelToJson(gamma));
    if (!gain.isNeutral())
        o.insert("gain", wheelToJson(gain));
    if (!curveMaster.isEmpty())
        o.insert("curveMaster", pointsToJson(curveMaster));
    if (!curveRed.isEmpty())
        o.insert("curveRed", pointsToJson(curveRed));
    if (!curveGreen.isEmpty())
        o.insert("curveGreen", pointsToJson(curveGreen));
    if (!curveBlue.isEmpty())
        o.insert("curveBlue", pointsToJson(curveBlue));
    if (!filter.isEmpty()) {
        o.insert("filter", filter);
        o.insert("filterIntensity", filterIntensity);
    }
    if (!lutPath.isEmpty()) {
        o.insert("lut", lutPath);
        o.insert("lutIntensity", lutIntensity);
    }
    return o;
}

ColorGrade ColorGrade::fromJson(const QJsonObject &o)
{
    ColorGrade g;
    auto get = [&o](const char *key, double lo = -100, double hi = 100) {
        return qBound(lo, o.value(QLatin1String(key)).toDouble(), hi);
    };
    g.exposure = get("exposure");
    g.brightness = get("brightness");
    g.contrast = get("contrast");
    g.highlights = get("highlights");
    g.shadows = get("shadows");
    g.whites = get("whites");
    g.blacks = get("blacks");
    g.temperature = get("temperature");
    g.tint = get("tint");
    g.saturation = get("saturation");
    g.vibrance = get("vibrance");
    g.hue = get("hue", -180, 180);
    g.fade = get("fade", 0, 100);
    g.lift = wheelFromJson(o.value("lift"));
    g.gamma = wheelFromJson(o.value("gamma"));
    g.gain = wheelFromJson(o.value("gain"));
    g.curveMaster = pointsFromJson(o.value("curveMaster"));
    g.curveRed = pointsFromJson(o.value("curveRed"));
    g.curveGreen = pointsFromJson(o.value("curveGreen"));
    g.curveBlue = pointsFromJson(o.value("curveBlue"));
    g.filter = o.value("filter").toString();
    g.filterIntensity = o.contains("filterIntensity") ? get("filterIntensity", 0, 100) : 100;
    g.lutPath = o.value("lut").toString();
    g.lutIntensity = o.contains("lutIntensity") ? get("lutIntensity", 0, 100) : 100;
    return g;
}

// ---------------------------------------------------------------------------
// Filtres prédéfinis
// ---------------------------------------------------------------------------

const QVector<FilterPreset> &filterPresets()
{
    static const QVector<FilterPreset> list = [] {
        QVector<FilterPreset> l;
        ColorGrade g;

        g = {};
        g.saturation = 25; g.vibrance = 30; g.contrast = 15;
        l.append({"vivid", QObject::tr("Vif"), g});

        g = {};
        g.temperature = 35; g.tint = 4; g.saturation = 10; g.highlights = -10; g.gain = {40, 0.25};
        l.append({"golden", QObject::tr("Doré"), g});

        g = {};
        g.temperature = -35; g.saturation = -5; g.contrast = 10; g.lift = {210, 0.2};
        l.append({"cold", QObject::tr("Froid"), g});

        g = {};
        g.contrast = 18; g.saturation = 12; g.lift = {190, 0.55}; g.gain = {30, 0.45};
        l.append({"tealorange", QObject::tr("Teal & Orange"), g});

        g = {};
        g.contrast = 22; g.saturation = -15; g.fade = 12; g.lift = {195, 0.3}; g.highlights = -15;
        g.curveMaster = {{0, 0}, {0.25, 0.2}, {0.75, 0.8}, {1, 1}};
        l.append({"cinema", QObject::tr("Cinéma"), g});

        g = {};
        g.fade = 35; g.temperature = 22; g.saturation = -28; g.tint = 8; g.gain = {45, 0.3};
        l.append({"vintage", QObject::tr("Vintage"), g});

        g = {};
        g.saturation = -100; g.contrast = 22;
        l.append({"bw", QObject::tr("Noir & blanc"), g});

        g = {};
        g.saturation = -100; g.fade = 30; g.contrast = -10;
        l.append({"bwsoft", QObject::tr("N&B doux"), g});

        g = {};
        g.saturation = -100; g.gamma = {35, 0.45}; g.gain = {40, 0.3}; g.fade = 10;
        l.append({"sepia", QObject::tr("Sépia"), g});

        g = {};
        g.fade = 40; g.contrast = -15; g.saturation = -12;
        l.append({"faded", QObject::tr("Délavé"), g});

        g = {};
        g.exposure = -25; g.temperature = -40; g.saturation = -20; g.contrast = 15; g.lift = {220, 0.3};
        l.append({"night", QObject::tr("Nuit"), g});

        g = {};
        g.brightness = 20; g.contrast = -25; g.saturation = -10; g.fade = 18; g.gain = {330, 0.2};
        l.append({"pastel", QObject::tr("Pastel"), g});

        g = {};
        g.contrast = 40; g.saturation = -22; g.highlights = -30; g.shadows = -20; g.vibrance = 10;
        l.append({"dramatic", QObject::tr("Dramatique"), g});

        g = {};
        g.temperature = 25; g.saturation = 20; g.brightness = 10; g.gain = {50, 0.2}; g.vibrance = 15;
        l.append({"summer", QObject::tr("Été"), g});
        return l;
    }();
    return list;
}

const FilterPreset *findFilter(const QString &id)
{
    for (const FilterPreset &f : filterPresets())
        if (f.id == id)
            return &f;
    return nullptr;
}

// ---------------------------------------------------------------------------
// ToneCurve
// ---------------------------------------------------------------------------

bool ToneCurve::isIdentityCurve(const QVector<QPointF> &pts)
{
    if (pts.isEmpty())
        return true;
    for (const QPointF &p : pts)
        if (std::abs(p.x() - p.y()) > 1e-6)
            return false;
    // Points tous sur la diagonale : identité seulement si elle couvre 0 → 1.
    double minX = 1, maxX = 0;
    for (const QPointF &p : pts) {
        minX = std::min(minX, p.x());
        maxX = std::max(maxX, p.x());
    }
    return minX <= 1e-6 && maxX >= 1 - 1e-6;
}

double ToneCurve::evaluate(const QVector<QPointF> &input, double x)
{
    QVector<QPointF> p = input;
    std::sort(p.begin(), p.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
    // Supprime les doublons en x.
    QVector<QPointF> pts;
    for (const QPointF &q : p)
        if (pts.isEmpty() || q.x() - pts.last().x() > 1e-6)
            pts.append(q);
    if (pts.isEmpty())
        return x;
    if (pts.size() == 1 || x <= pts.first().x())
        return pts.first().y();
    if (x >= pts.last().x())
        return pts.last().y();

    // Interpolation cubique monotone (Fritsch–Carlson) : pas de dépassement entre les points.
    const int n = pts.size();
    QVector<double> d(n - 1), m(n);
    for (int i = 0; i < n - 1; ++i)
        d[i] = (pts[i + 1].y() - pts[i].y()) / (pts[i + 1].x() - pts[i].x());
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i < n - 1; ++i)
        m[i] = (d[i - 1] * d[i] <= 0) ? 0 : (d[i - 1] + d[i]) / 2;
    for (int i = 0; i < n - 1; ++i) {
        if (d[i] == 0) {
            m[i] = m[i + 1] = 0;
            continue;
        }
        const double a = m[i] / d[i], b = m[i + 1] / d[i];
        const double s = a * a + b * b;
        if (s > 9) {
            const double t = 3 / std::sqrt(s);
            m[i] = t * a * d[i];
            m[i + 1] = t * b * d[i];
        }
    }
    int k = 0;
    while (k < n - 2 && x > pts[k + 1].x())
        ++k;
    const double h = pts[k + 1].x() - pts[k].x();
    const double t = (x - pts[k].x()) / h;
    const double t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * pts[k].y() + (t3 - 2 * t2 + t) * h * m[k]
         + (-2 * t3 + 3 * t2) * pts[k + 1].y() + (t3 - t2) * h * m[k + 1];
}

ToneCurve::ToneCurve(QVector<QPointF> points)
{
    m_identity = isIdentityCurve(points);
    if (m_identity)
        return;
    for (int i = 0; i <= 1024; ++i)
        m_table[size_t(i)] = clamp01(float(evaluate(points, i / 1024.0)));
}

float ToneCurve::map(float x) const
{
    if (m_identity)
        return x;
    const float f = clamp01(x) * 1024.f;
    const int i = std::min(int(f), 1023);
    const float t = f - float(i);
    return m_table[size_t(i)] + (m_table[size_t(i) + 1] - m_table[size_t(i)]) * t;
}

// ---------------------------------------------------------------------------
// ColorProcessor
// ---------------------------------------------------------------------------

ColorProcessor::ColorProcessor(const ColorGrade &grade, std::shared_ptr<const CubeLut> userLut)
    : m_g(grade)
{
    m_basicIdentity = !grade.hasAdjustments();
    if (!grade.lutPath.isEmpty() && grade.lutIntensity > 0 && userLut && userLut->isValid()) {
        m_lut = std::move(userLut);
        m_lutMix = float(grade.lutIntensity / 100.0);
    }
    if (const FilterPreset *f = findFilter(grade.filter); f && grade.filterIntensity > 0) {
        m_filter = std::make_unique<ColorProcessor>(f->grade);
        m_filterMix = float(grade.filterIntensity / 100.0);
    }
    m_identity = m_basicIdentity && !m_lut && !m_filter;

    // Exposition : ±2 IL. Balance des blancs : gains RVB en lumière linéaire,
    // normalisés pour conserver la luminance d'un gris.
    m_expo = float(std::pow(2.0, grade.exposure / 50.0));
    const double t = grade.temperature / 100.0, m = grade.tint / 100.0;
    double wr = (1 + 0.32 * t) * (1 + 0.10 * m);
    double wg = (1 + 0.03 * t) * (1 - 0.22 * m);
    double wb = (1 - 0.32 * t) * (1 + 0.10 * m);
    const double norm = kLumaR * wr + kLumaG * wg + kLumaB * wb;
    m_wb[0] = float(wr / norm);
    m_wb[1] = float(wg / norm);
    m_wb[2] = float(wb / norm);

    m_lift = wheelVector(grade.lift, 0.12f);
    m_gamma = wheelVector(grade.gamma, 0.12f);
    m_gain = wheelVector(grade.gain, 0.15f);
    m_master = ToneCurve(grade.curveMaster);
    m_red = ToneCurve(grade.curveRed);
    m_green = ToneCurve(grade.curveGreen);
    m_blue = ToneCurve(grade.curveBlue);
}

ColorProcessor::~ColorProcessor() = default;

Rgb ColorProcessor::apply(Rgb c) const
{
    if (m_identity)
        return c;
    if (m_lut)
        c = mix(c, m_lut->sample(c), m_lutMix);
    if (m_filter)
        c = mix(c, m_filter->apply(c), m_filterMix);
    if (!m_basicIdentity)
        c = applyBasic(c);
    return {clamp01(c.r), clamp01(c.g), clamp01(c.b)};
}

Rgb ColorProcessor::applyBasic(Rgb c) const
{
    const ColorGrade &g = m_g;

    // 1. Exposition et balance des blancs, en lumière linéaire.
    if (g.exposure != 0 || g.temperature != 0 || g.tint != 0) {
        auto lin = [](float v) { return std::pow(std::max(v, 0.f), 2.2f); };
        auto gam = [](float v) { return std::pow(std::max(v, 0.f), 1.f / 2.2f); };
        c = {gam(lin(c.r) * m_expo * m_wb[0]), gam(lin(c.g) * m_expo * m_wb[1]),
             gam(lin(c.b) * m_expo * m_wb[2])};
    }

    // 2. Points noir / blanc.
    if (g.whites != 0 || g.blacks != 0) {
        const float bp = float(-g.blacks / 100.0 * 0.12);
        const float wp = float(1 - g.whites / 100.0 * 0.12);
        const float k = 1.f / (wp - bp);
        c = {(c.r - bp) * k, (c.g - bp) * k, (c.b - bp) * k};
    }

    // 3. Contraste autour du gris moyen.
    if (g.contrast != 0) {
        const float k = float(g.contrast > 0 ? 1 + g.contrast / 100.0 : 1 + g.contrast / 100.0 * 0.7);
        c = {(c.r - 0.5f) * k + 0.5f, (c.g - 0.5f) * k + 0.5f, (c.b - 0.5f) * k + 0.5f};
    }

    // 4. Luminosité : courbe gamma, noirs et blancs préservés.
    if (g.brightness != 0) {
        const float p = float(std::pow(2.0, -g.brightness / 100.0 * 0.85));
        c = {std::pow(clamp01(c.r), p), std::pow(clamp01(c.g), p), std::pow(clamp01(c.b), p)};
    }

    // 5. Hautes lumières / ombres, pondérées par la luminance.
    if (g.highlights != 0 || g.shadows != 0) {
        const float l = clamp01(luma(c));
        const float ws = (1 - l) * (1 - l), wh = l * l;
        const float delta = float(g.shadows / 100.0 * 0.28) * ws + float(g.highlights / 100.0 * 0.28) * wh;
        c = {c.r + delta, c.g + delta, c.b + delta};
    }

    // 6. Saturation et vibrance (la vibrance épargne les couleurs déjà saturées).
    if (g.saturation != 0 || g.vibrance != 0) {
        const float l = luma(c);
        const float sat = std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
        float s = float(1 + g.saturation / 100.0);
        s *= float(1 + g.vibrance / 100.0 * (1 - std::min(1.f, sat * 1.6f)));
        s = std::max(0.f, s);
        c = {l + (c.r - l) * s, l + (c.g - l) * s, l + (c.b - l) * s};
    }

    // 7. Rotation de teinte autour de l'axe des gris.
    if (g.hue != 0) {
        const float a = float(qDegreesToRadians(g.hue));
        const float cs = std::cos(a), sn = std::sin(a);
        const float k = (1 - cs) / 3, s3 = sn / std::sqrt(3.f);
        const Rgb o = c;
        c.r = o.r * (cs + k) + o.g * (k - s3) + o.b * (k + s3);
        c.g = o.r * (k + s3) + o.g * (cs + k) + o.b * (k - s3);
        c.b = o.r * (k - s3) + o.g * (k + s3) + o.b * (cs + k);
    }

    // 8. Roues chromatiques : ombres, tons moyens, hautes lumières.
    if (!g.lift.isNeutral() || !g.gamma.isNeutral() || !g.gain.isNeutral()) {
        auto wheel = [this](float v, float l, float m, float h) {
            const float x = clamp01(v);
            return v + l * (1 - x) * (1 - x) + m * 4 * x * (1 - x) + h * x * x;
        };
        c = {wheel(c.r, m_lift.r, m_gamma.r, m_gain.r), wheel(c.g, m_lift.g, m_gamma.g, m_gain.g),
             wheel(c.b, m_lift.b, m_gamma.b, m_gain.b)};
    }

    // 9. Effet « délavé » : noirs relevés, blancs adoucis.
    if (g.fade != 0) {
        const float f = float(g.fade / 100.0);
        auto fade = [f](float v) { return v * (1 - 0.22f * f) + 0.13f * f; };
        c = {fade(c.r), fade(c.g), fade(c.b)};
    }

    // 10. Courbes.
    c = {m_master.map(c.r), m_master.map(c.g), m_master.map(c.b)};
    c = {m_red.map(c.r), m_green.map(c.g), m_blue.map(c.b)};
    return c;
}

} // namespace mt::editor
