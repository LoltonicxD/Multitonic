#include "tools/photo/Adjustments.h"

#include "tools/photo/Parallel.h"

#include <QCoreApplication>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::photo {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

inline float clamp01(float v)
{
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

inline float lutAt(const std::array<float, 256> &t, float v)
{
    const float x = clamp01(v) * 255.f;
    const int i = int(x);
    if (i >= 255)
        return t[255];
    const float f = x - float(i);
    return t[i] + (t[i + 1] - t[i]) * f;
}

QColor qcolor(const QVariantMap &p, const QString &key, const QColor &def)
{
    return colorParam(p, key, def);
}

} // namespace

// ---------------------------------------------------------------------------
// Couleur
// ---------------------------------------------------------------------------

float luminance(float r, float g, float b)
{
    return 0.299f * r + 0.587f * g + 0.114f * b;
}

void rgbToHsl(float r, float g, float b, float &h, float &s, float &l)
{
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    l = (mx + mn) / 2;
    const float d = mx - mn;
    if (d < 1e-6f) {
        h = 0;
        s = 0;
        return;
    }
    s = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == r)
        h = (g - b) / d + (g < b ? 6 : 0);
    else if (mx == g)
        h = (b - r) / d + 2;
    else
        h = (r - g) / d + 4;
    h /= 6;
}

namespace {
float hue2rgb(float p, float q, float t)
{
    if (t < 0)
        t += 1;
    if (t > 1)
        t -= 1;
    if (t < 1.f / 6)
        return p + (q - p) * 6 * t;
    if (t < 0.5f)
        return q;
    if (t < 2.f / 3)
        return p + (q - p) * (2.f / 3 - t) * 6;
    return p;
}
} // namespace

void hslToRgb(float h, float s, float l, float &r, float &g, float &b)
{
    if (s <= 0) {
        r = g = b = l;
        return;
    }
    const float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
    const float p = 2 * l - q;
    r = hue2rgb(p, q, h + 1.f / 3);
    g = hue2rgb(p, q, h);
    b = hue2rgb(p, q, h - 1.f / 3);
}

// ---------------------------------------------------------------------------
// Catalogue
// ---------------------------------------------------------------------------

QVector<AdjustmentInfo> adjustmentKinds()
{
    return {
        {QStringLiteral("brightnessContrast"), tr("Luminosité/Contraste"), {}},
        {QStringLiteral("levels"), tr("Niveaux"), QStringLiteral("Ctrl+L")},
        {QStringLiteral("curves"), tr("Courbes"), QStringLiteral("Ctrl+M")},
        {QStringLiteral("exposure"), tr("Exposition"), {}},
        {QStringLiteral("vibrance"), tr("Vibrance"), {}},
        {QStringLiteral("hueSaturation"), tr("Teinte/Saturation"), QStringLiteral("Ctrl+U")},
        {QStringLiteral("colorBalance"), tr("Balance des couleurs"), QStringLiteral("Ctrl+B")},
        {QStringLiteral("blackWhite"), tr("Noir et blanc"), QStringLiteral("Ctrl+Alt+Shift+B")},
        {QStringLiteral("photoFilter"), tr("Filtre photo"), {}},
        {QStringLiteral("channelMixer"), tr("Mélangeur de couches"), {}},
        {QStringLiteral("selectiveColor"), tr("Correction sélective"), {}},
        {QStringLiteral("invert"), tr("Négatif"), QStringLiteral("Ctrl+I")},
        {QStringLiteral("posterize"), tr("Isohélie"), {}},
        {QStringLiteral("threshold"), tr("Seuil"), {}},
        {QStringLiteral("gradientMap"), tr("Courbe de transfert de dégradé"), {}},
    };
}

QString adjustmentName(const QString &key)
{
    for (const auto &a : adjustmentKinds())
        if (a.key == key)
            return a.name;
    return key;
}

QVariantList defaultLevels()
{
    return {0, 255, 1.0, 0, 255};
}

QVariantList defaultCurve()
{
    return {QVariantList{0, 0}, QVariantList{255, 255}};
}

ParamList adjustmentParams(const QString &key)
{
    using P = ParamDef;
    if (key == QLatin1String("brightnessContrast"))
        return {P::integer("brightness", tr("Luminosité"), -150, 150, 0),
                P::integer("contrast", tr("Contraste"), -100, 100, 0)};
    if (key == QLatin1String("levels"))
        return {P::special("levels", ParamType::Levels)};
    if (key == QLatin1String("curves"))
        return {P::special("curves", ParamType::Curves)};
    if (key == QLatin1String("exposure"))
        return {P::real("exposure", tr("Exposition"), -5, 5, 0, 2, tr(" IL")),
                P::real("offset", tr("Décalage"), -0.5, 0.5, 0, 3),
                P::real("gamma", tr("Correction gamma"), 0.1, 9.99, 1.0, 2)};
    if (key == QLatin1String("vibrance"))
        return {P::integer("vibrance", tr("Vibrance"), -100, 100, 0),
                P::integer("saturation", tr("Saturation"), -100, 100, 0)};
    if (key == QLatin1String("hueSaturation"))
        return {P::choice("range", tr("Gamme"), {tr("Global"), tr("Rouges"), tr("Jaunes"), tr("Verts"), tr("Cyans"), tr("Bleus"), tr("Magentas")}),
                P::integer("hue", tr("Teinte"), -180, 180, 0, QStringLiteral("°")),
                P::integer("saturation", tr("Saturation"), -100, 100, 0),
                P::integer("lightness", tr("Luminosité"), -100, 100, 0),
                P::boolean("colorize", tr("Redéfinir (coloriser)"), false)};
    if (key == QLatin1String("colorBalance"))
        return {P::section(tr("Tons foncés")),
                P::integer("sCR", tr("Cyan ↔ Rouge"), -100, 100, 0),
                P::integer("sMG", tr("Magenta ↔ Vert"), -100, 100, 0),
                P::integer("sYB", tr("Jaune ↔ Bleu"), -100, 100, 0),
                P::section(tr("Tons moyens")),
                P::integer("mCR", tr("Cyan ↔ Rouge"), -100, 100, 0),
                P::integer("mMG", tr("Magenta ↔ Vert"), -100, 100, 0),
                P::integer("mYB", tr("Jaune ↔ Bleu"), -100, 100, 0),
                P::section(tr("Tons clairs")),
                P::integer("hCR", tr("Cyan ↔ Rouge"), -100, 100, 0),
                P::integer("hMG", tr("Magenta ↔ Vert"), -100, 100, 0),
                P::integer("hYB", tr("Jaune ↔ Bleu"), -100, 100, 0),
                P::boolean("preserve", tr("Conserver la luminosité"), true)};
    if (key == QLatin1String("blackWhite"))
        return {P::integer("reds", tr("Rouges"), -200, 300, 40, QStringLiteral(" %")),
                P::integer("yellows", tr("Jaunes"), -200, 300, 60, QStringLiteral(" %")),
                P::integer("greens", tr("Verts"), -200, 300, 40, QStringLiteral(" %")),
                P::integer("cyans", tr("Cyans"), -200, 300, 60, QStringLiteral(" %")),
                P::integer("blues", tr("Bleus"), -200, 300, 20, QStringLiteral(" %")),
                P::integer("magentas", tr("Magentas"), -200, 300, 80, QStringLiteral(" %")),
                P::boolean("tint", tr("Virage"), false),
                P::color("tintColor", tr("Couleur du virage"), QColor(0xE1, 0xD3, 0xB3))};
    if (key == QLatin1String("photoFilter"))
        return {P::choice("preset", tr("Filtre"), {tr("Réchauffement (85)"), tr("Refroidissement (80)"), tr("Sépia"), tr("Personnalisé")}),
                P::color("color", tr("Couleur personnalisée"), QColor(0xEC, 0x8A, 0x00)),
                P::integer("density", tr("Densité"), 0, 100, 25, QStringLiteral(" %")),
                P::boolean("preserve", tr("Conserver la luminosité"), true)};
    if (key == QLatin1String("channelMixer"))
        return {P::boolean("mono", tr("Monochrome"), false),
                P::section(tr("Couche de sortie : rouge")),
                P::integer("rr", tr("Rouge"), -200, 200, 100, QStringLiteral(" %")),
                P::integer("rg", tr("Vert"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("rb", tr("Bleu"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("rc", tr("Constante"), -200, 200, 0, QStringLiteral(" %")),
                P::section(tr("Couche de sortie : vert")),
                P::integer("gr", tr("Rouge"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("gg", tr("Vert"), -200, 200, 100, QStringLiteral(" %")),
                P::integer("gb", tr("Bleu"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("gc", tr("Constante"), -200, 200, 0, QStringLiteral(" %")),
                P::section(tr("Couche de sortie : bleu")),
                P::integer("br", tr("Rouge"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("bg", tr("Vert"), -200, 200, 0, QStringLiteral(" %")),
                P::integer("bb", tr("Bleu"), -200, 200, 100, QStringLiteral(" %")),
                P::integer("bc", tr("Constante"), -200, 200, 0, QStringLiteral(" %"))};
    if (key == QLatin1String("selectiveColor")) {
        ParamList l;
        l << P::boolean("absolute", tr("Méthode absolue"), false);
        const QStringList ranges{tr("Rouges"), tr("Jaunes"), tr("Verts"), tr("Cyans"), tr("Bleus"), tr("Magentas"),
                                 tr("Blancs"), tr("Neutres"), tr("Noirs")};
        for (int i = 0; i < ranges.size(); ++i) {
            l << P::section(ranges[i]);
            const QString k = QString::number(i);
            l << P::integer(k + "c", tr("Cyan"), -100, 100, 0, QStringLiteral(" %"))
              << P::integer(k + "m", tr("Magenta"), -100, 100, 0, QStringLiteral(" %"))
              << P::integer(k + "y", tr("Jaune"), -100, 100, 0, QStringLiteral(" %"))
              << P::integer(k + "k", tr("Noir"), -100, 100, 0, QStringLiteral(" %"));
        }
        return l;
    }
    if (key == QLatin1String("invert"))
        return {};
    if (key == QLatin1String("posterize"))
        return {P::integer("levels", tr("Niveaux"), 2, 255, 4)};
    if (key == QLatin1String("threshold"))
        return {P::integer("level", tr("Seuil"), 1, 255, 128)};
    if (key == QLatin1String("gradientMap"))
        return {P::color("from", tr("Ombres"), QColor(Qt::black)),
                P::color("mid", tr("Tons moyens"), QColor(0x80, 0x80, 0x80)),
                P::boolean("useMid", tr("Utiliser une couleur médiane"), false),
                P::color("to", tr("Hautes lumières"), QColor(Qt::white)),
                P::boolean("reverse", tr("Inverser"), false)};
    return {};
}

Adjustment makeAdjustment(const QString &key)
{
    Adjustment a;
    a.kind = key;
    a.params = defaultsOf(adjustmentParams(key));
    if (key == QLatin1String("levels")) {
        QVariantMap m;
        for (const char *ch : {"rgb", "r", "g", "b"})
            m.insert(QString::fromLatin1(ch), defaultLevels());
        a.params.insert(QStringLiteral("levels"), m);
    } else if (key == QLatin1String("curves")) {
        QVariantMap m;
        for (const char *ch : {"rgb", "r", "g", "b"})
            m.insert(QString::fromLatin1(ch), defaultCurve());
        a.params.insert(QStringLiteral("curves"), m);
    }
    // Les couleurs voyagent sous forme de texte (#AARRGGBB) pour rester sérialisables.
    for (auto it = a.params.begin(); it != a.params.end(); ++it)
        if (it->typeId() == QMetaType::QColor)
            *it = it->value<QColor>().name(QColor::HexArgb);
    return a;
}

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------

std::array<float, 256> curveTable(const QVariantList &points)
{
    QVector<QPointF> pts;
    for (const QVariant &v : points) {
        const QVariantList xy = v.toList();
        if (xy.size() >= 2)
            pts << QPointF(std::clamp(xy[0].toDouble(), 0.0, 255.0), std::clamp(xy[1].toDouble(), 0.0, 255.0));
    }
    std::sort(pts.begin(), pts.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
    // Points de même abscisse : on garde le dernier.
    QVector<QPointF> p;
    for (const QPointF &q : pts) {
        if (!p.isEmpty() && std::abs(p.last().x() - q.x()) < 0.5)
            p.last() = q;
        else
            p << q;
    }
    std::array<float, 256> t;
    if (p.size() < 2) {
        for (int i = 0; i < 256; ++i)
            t[i] = i / 255.f;
        return t;
    }
    // Spline cubique monotone (Fritsch–Carlson).
    const int n = int(p.size());
    QVector<double> d(n - 1), m(n);
    for (int i = 0; i < n - 1; ++i)
        d[i] = (p[i + 1].y() - p[i].y()) / (p[i + 1].x() - p[i].x());
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i < n - 1; ++i)
        m[i] = (d[i - 1] * d[i] <= 0) ? 0 : (d[i - 1] + d[i]) / 2;
    for (int i = 0; i < n - 1; ++i) {
        if (std::abs(d[i]) < 1e-12) {
            m[i] = m[i + 1] = 0;
            continue;
        }
        const double a = m[i] / d[i], b = m[i + 1] / d[i];
        const double s = a * a + b * b;
        if (s > 9) {
            const double tau = 3 / std::sqrt(s);
            m[i] = tau * a * d[i];
            m[i + 1] = tau * b * d[i];
        }
    }
    for (int x = 0; x < 256; ++x) {
        double y;
        if (x <= p.first().x())
            y = p.first().y();
        else if (x >= p.last().x())
            y = p.last().y();
        else {
            int k = 0;
            while (k < n - 2 && x > p[k + 1].x())
                ++k;
            const double h = p[k + 1].x() - p[k].x();
            const double s = (x - p[k].x()) / h;
            const double h00 = 2 * s * s * s - 3 * s * s + 1, h10 = s * s * s - 2 * s * s + s;
            const double h01 = -2 * s * s * s + 3 * s * s, h11 = s * s * s - s * s;
            y = h00 * p[k].y() + h10 * h * m[k] + h01 * p[k + 1].y() + h11 * h * m[k + 1];
        }
        t[x] = float(std::clamp(y, 0.0, 255.0) / 255.0);
    }
    return t;
}

std::array<float, 256> levelsTable(const QVariantList &l)
{
    const double inB = l.value(0, 0).toDouble(), inW = l.value(1, 255).toDouble();
    const double gamma = std::max(0.01, l.value(2, 1.0).toDouble());
    const double outB = l.value(3, 0).toDouble(), outW = l.value(4, 255).toDouble();
    std::array<float, 256> t;
    for (int i = 0; i < 256; ++i) {
        double v = (i - inB) / std::max(1.0, inW - inB);
        v = std::clamp(v, 0.0, 1.0);
        v = std::pow(v, 1.0 / gamma);
        v = (outB + v * (outW - outB)) / 255.0;
        t[i] = float(std::clamp(v, 0.0, 1.0));
    }
    return t;
}

// ---------------------------------------------------------------------------
// Réglage préparé
// ---------------------------------------------------------------------------

PreparedAdjustment::PreparedAdjustment(const Adjustment &adj)
{
    const QVariantMap &p = adj.params;
    const QString &k = adj.kind;
    for (auto &t : m_lut)
        for (int i = 0; i < 256; ++i)
            t[i] = i / 255.f;

    if (k == QLatin1String("brightnessContrast")) {
        m_kind = K::BrightnessContrast;
        const double b = num(p, "brightness") / 150.0;   // -1..1
        const double c = num(p, "contrast") / 100.0;     // -1..1
        const double slope = std::tan((std::clamp(c, -0.99, 0.99) + 1) * M_PI / 4);
        for (int i = 0; i < 256; ++i) {
            double v = i / 255.0;
            // Luminosité : courbe douce qui préserve noirs et blancs (comme les éditeurs modernes).
            v = b >= 0 ? 1 - std::pow(1 - v, 1 + b * 1.5) : std::pow(v, 1 - b * 1.5);
            v = (v - 0.5) * slope + 0.5;
            m_lut[0][i] = float(std::clamp(v, 0.0, 1.0));
        }
        m_useLut = true;
        m_identity = qFuzzyIsNull(b) && qFuzzyIsNull(c);
    } else if (k == QLatin1String("levels")) {
        m_kind = K::Levels;
        const QVariantMap lv = p.value("levels").toMap();
        const char *chans[] = {"rgb", "r", "g", "b"};
        for (int c = 0; c < 4; ++c)
            m_lut[c] = levelsTable(lv.value(QString::fromLatin1(chans[c]), defaultLevels()).toList());
        m_useLut = true;
    } else if (k == QLatin1String("curves")) {
        m_kind = K::Curves;
        const QVariantMap cv = p.value("curves").toMap();
        const char *chans[] = {"rgb", "r", "g", "b"};
        for (int c = 0; c < 4; ++c)
            m_lut[c] = curveTable(cv.value(QString::fromLatin1(chans[c]), defaultCurve()).toList());
        m_useLut = true;
    } else if (k == QLatin1String("exposure")) {
        m_kind = K::Exposure;
        const double e = std::pow(2.0, num(p, "exposure")), off = num(p, "offset"), g = std::max(0.01, num(p, "gamma", 1));
        for (int i = 0; i < 256; ++i) {
            double v = i / 255.0;
            v = v * e + off;
            v = std::pow(std::max(0.0, v), 1.0 / g);
            m_lut[0][i] = float(std::clamp(v, 0.0, 1.0));
        }
        m_useLut = true;
    } else if (k == QLatin1String("vibrance")) {
        m_kind = K::Vibrance;
        m_p[0] = float(num(p, "vibrance") / 100.0);
        m_p[1] = float(num(p, "saturation") / 100.0);
    } else if (k == QLatin1String("hueSaturation")) {
        m_kind = K::HueSaturation;
        m_p[0] = float(num(p, "hue") / 360.0);
        m_p[1] = float(num(p, "saturation") / 100.0);
        m_p[2] = float(num(p, "lightness") / 100.0);
        m_p[3] = flag(p, "colorize") ? 1.f : 0.f;
        m_p[4] = float(num(p, "range"));
    } else if (k == QLatin1String("colorBalance")) {
        m_kind = K::ColorBalance;
        const char *keys[] = {"sCR", "sMG", "sYB", "mCR", "mMG", "mYB", "hCR", "hMG", "hYB"};
        for (int i = 0; i < 9; ++i)
            m_p[i] = float(num(p, QString::fromLatin1(keys[i])) / 100.0);
        m_p[9] = flag(p, "preserve", true) ? 1.f : 0.f;
    } else if (k == QLatin1String("blackWhite")) {
        m_kind = K::BlackWhite;
        const char *keys[] = {"reds", "yellows", "greens", "cyans", "blues", "magentas"};
        const double defs[] = {40, 60, 40, 60, 20, 80};
        for (int i = 0; i < 6; ++i)
            m_p[i] = float(num(p, QString::fromLatin1(keys[i]), defs[i]) / 100.0);
        m_p[6] = flag(p, "tint") ? 1.f : 0.f;
        const QColor tc = qcolor(p, "tintColor", QColor(0xE1, 0xD3, 0xB3));
        m_p[7] = tc.redF();
        m_p[8] = tc.greenF();
        m_p[9] = tc.blueF();
    } else if (k == QLatin1String("photoFilter")) {
        m_kind = K::PhotoFilter;
        QColor c;
        switch (int(num(p, "preset"))) {
        case 0: c = QColor(0xEC, 0x8A, 0x00); break;
        case 1: c = QColor(0x00, 0x6D, 0xFF); break;
        case 2: c = QColor(0xAC, 0x7A, 0x33); break;
        default: c = qcolor(p, "color", QColor(0xEC, 0x8A, 0x00)); break;
        }
        m_p[0] = c.redF();
        m_p[1] = c.greenF();
        m_p[2] = c.blueF();
        m_p[3] = float(num(p, "density", 25) / 100.0);
        m_p[4] = flag(p, "preserve", true) ? 1.f : 0.f;
    } else if (k == QLatin1String("channelMixer")) {
        m_kind = K::ChannelMixer;
        const char *keys[] = {"rr", "rg", "rb", "rc", "gr", "gg", "gb", "gc", "br", "bg", "bb", "bc"};
        const double defs[] = {100, 0, 0, 0, 0, 100, 0, 0, 0, 0, 100, 0};
        for (int i = 0; i < 12; ++i)
            m_p[i] = float(num(p, QString::fromLatin1(keys[i]), defs[i]) / 100.0);
        m_p[12] = flag(p, "mono") ? 1.f : 0.f;
    } else if (k == QLatin1String("selectiveColor")) {
        m_kind = K::SelectiveColor;
        for (int r = 0; r < 9; ++r) {
            const QString base = QString::number(r);
            m_p[r * 4 + 0] = float(num(p, base + "c") / 100.0);
            m_p[r * 4 + 1] = float(num(p, base + "m") / 100.0);
            m_p[r * 4 + 2] = float(num(p, base + "y") / 100.0);
            m_p[r * 4 + 3] = float(num(p, base + "k") / 100.0);
        }
        m_p[36] = flag(p, "absolute") ? 1.f : 0.f;
    } else if (k == QLatin1String("invert")) {
        m_kind = K::Invert;
    } else if (k == QLatin1String("posterize")) {
        m_kind = K::Posterize;
        const int n = std::clamp(int(num(p, "levels", 4)), 2, 255);
        for (int i = 0; i < 256; ++i)
            m_lut[0][i] = std::round(std::min(n - 1.0, std::floor(i / 256.0 * n)) ) / float(n - 1);
        m_useLut = true;
    } else if (k == QLatin1String("threshold")) {
        m_kind = K::Threshold;
        m_p[0] = float(num(p, "level", 128) / 255.0);
    } else if (k == QLatin1String("gradientMap")) {
        m_kind = K::GradientMap;
        Gradient g;
        g.stops = {{0.0, qcolor(p, "from", Qt::black)}, {1.0, qcolor(p, "to", Qt::white)}};
        if (flag(p, "useMid"))
            g.stops.insert(1, {0.5, qcolor(p, "mid", Qt::gray)});
        g.reverse = flag(p, "reverse");
        m_gradient.resize(256 * 3);
        for (int i = 0; i < 256; ++i) {
            const QColor c = g.colorAt(i / 255.0);
            m_gradient[i * 3] = c.redF();
            m_gradient[i * 3 + 1] = c.greenF();
            m_gradient[i * 3 + 2] = c.blueF();
        }
    } else {
        m_identity = true;
    }
}

void PreparedAdjustment::lut(float &r, float &g, float &b) const
{
    r = lutAt(m_lut[1], lutAt(m_lut[0], r));
    g = lutAt(m_lut[2], lutAt(m_lut[0], g));
    b = lutAt(m_lut[3], lutAt(m_lut[0], b));
}

void PreparedAdjustment::apply(float &r, float &g, float &b) const
{
    switch (m_kind) {
    case K::None:
        return;
    case K::BrightnessContrast:
    case K::Levels:
    case K::Curves:
    case K::Exposure:
    case K::Posterize:
        lut(r, g, b);
        return;
    case K::Invert:
        r = 1 - r;
        g = 1 - g;
        b = 1 - b;
        return;
    case K::Threshold: {
        const float v = luminance(r, g, b) >= m_p[0] ? 1.f : 0.f;
        r = g = b = v;
        return;
    }
    case K::Vibrance: {
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
        const float sat = mx - mn;
        const float l = luminance(r, g, b);
        // Vibrance : agit surtout sur les couleurs peu saturées, épargne un peu les tons chair.
        float amount = m_p[1];
        if (m_p[0] != 0) {
            float k = m_p[0] * (1 - sat);
            if (m_p[0] > 0 && r > g && g > b)
                k *= 0.6f;
            amount += k;
        }
        const float f = 1 + amount;
        r = clamp01(l + (r - l) * f);
        g = clamp01(l + (g - l) * f);
        b = clamp01(l + (b - l) * f);
        return;
    }
    case K::HueSaturation: {
        float h, s, l;
        rgbToHsl(r, g, b, h, s, l);
        if (m_p[3] > 0.5f) {
            // Coloriser : teinte et saturation imposées.
            h = m_p[0] < 0 ? m_p[0] + 1 : m_p[0];
            s = clamp01(0.25f + m_p[1] * 0.75f);
        } else {
            float w = 1;
            const int range = int(m_p[4]);
            if (range > 0) {
                // Poids selon la distance de teinte au centre de la gamme (rouge 0°, jaune 60°…).
                const float center = (range - 1) / 6.f;
                float d = std::abs(h - center);
                d = std::min(d, 1 - d);
                w = clamp01(1 - (d - 1.f / 24) / (1.f / 12));
                if (s < 0.02f)
                    w = 0;
            }
            h += m_p[0] * w;
            if (h < 0)
                h += 1;
            if (h >= 1)
                h -= 1;
            const float sv = m_p[1] * w;
            s = sv >= 0 ? s + (1 - s) * sv * s * 1.6f + s * sv * 0.4f : s * (1 + sv);
            s = clamp01(s);
        }
        float rr, gg, bb;
        hslToRgb(h, s, l, rr, gg, bb);
        const float lv = m_p[2] * (m_p[3] > 0.5f ? 1.f : (m_p[4] > 0 ? 0.f : 1.f));
        if (lv > 0) {
            rr += (1 - rr) * lv;
            gg += (1 - gg) * lv;
            bb += (1 - bb) * lv;
        } else if (lv < 0) {
            rr *= 1 + lv;
            gg *= 1 + lv;
            bb *= 1 + lv;
        }
        r = clamp01(rr);
        g = clamp01(gg);
        b = clamp01(bb);
        return;
    }
    case K::ColorBalance: {
        const float l = luminance(r, g, b);
        // Poids des trois zones tonales.
        const float ws = clamp01(1 - l * 2.5f) * 0.7f + 0.0f;
        const float wh = clamp01((l - 0.6f) * 2.5f) * 0.7f;
        const float wm = clamp01(1 - std::abs(l - 0.5f) * 2.2f) * 0.6f;
        const float dr = (m_p[0] * ws + m_p[3] * wm + m_p[6] * wh) * 0.5f;
        const float dg = (m_p[1] * ws + m_p[4] * wm + m_p[7] * wh) * 0.5f;
        const float db = (m_p[2] * ws + m_p[5] * wm + m_p[8] * wh) * 0.5f;
        float rr = clamp01(r + dr), gg = clamp01(g + dg), bb = clamp01(b + db);
        if (m_p[9] > 0.5f) {
            const float nl = luminance(rr, gg, bb);
            const float d = l - nl;
            rr = clamp01(rr + d);
            gg = clamp01(gg + d);
            bb = clamp01(bb + d);
        }
        r = rr;
        g = gg;
        b = bb;
        return;
    }
    case K::BlackWhite: {
        // Pondération par gamme de teinte (comme le réglage Noir et blanc des grands éditeurs).
        const float mn = std::min({r, g, b});
        float rr = r - mn, gg = g - mn, bb = b - mn;
        float v = mn;
        // Composantes primaires/secondaires.
        if (rr > 0 && gg > 0) { // rouge + vert → jaune
            const float y = std::min(rr, gg);
            v += y * m_p[1];
            rr -= y;
            gg -= y;
        }
        if (gg > 0 && bb > 0) { // cyan
            const float c = std::min(gg, bb);
            v += c * m_p[3];
            gg -= c;
            bb -= c;
        }
        if (rr > 0 && bb > 0) { // magenta
            const float m = std::min(rr, bb);
            v += m * m_p[5];
            rr -= m;
            bb -= m;
        }
        v += rr * m_p[0] + gg * m_p[2] + bb * m_p[4];
        v = clamp01(v);
        if (m_p[6] > 0.5f) {
            // Virage : multiplie par la teinte en conservant la luminance.
            const float tl = luminance(m_p[7], m_p[8], m_p[9]);
            const float k = tl > 0.001f ? v / tl : 0;
            r = clamp01(m_p[7] * k);
            g = clamp01(m_p[8] * k);
            b = clamp01(m_p[9] * k);
            if (v > tl) {
                const float t = (v - tl) / std::max(0.001f, 1 - tl);
                r = r + (1 - r) * t;
                g = g + (1 - g) * t;
                b = b + (1 - b) * t;
            }
        } else {
            r = g = b = v;
        }
        return;
    }
    case K::PhotoFilter: {
        const float l = luminance(r, g, b);
        const float d = m_p[3];
        const float lf = luminance(m_p[0], m_p[1], m_p[2]);
        float rr = r + (m_p[0] - lf) * d * 0.9f;
        float gg = g + (m_p[1] - lf) * d * 0.9f;
        float bb = b + (m_p[2] - lf) * d * 0.9f;
        if (m_p[4] > 0.5f) {
            const float dl = l - luminance(rr, gg, bb);
            rr += dl;
            gg += dl;
            bb += dl;
        }
        r = clamp01(rr);
        g = clamp01(gg);
        b = clamp01(bb);
        return;
    }
    case K::ChannelMixer: {
        const float rr = m_p[0] * r + m_p[1] * g + m_p[2] * b + m_p[3];
        if (m_p[12] > 0.5f) {
            r = g = b = clamp01(rr);
            return;
        }
        const float gg = m_p[4] * r + m_p[5] * g + m_p[6] * b + m_p[7];
        const float bb = m_p[8] * r + m_p[9] * g + m_p[10] * b + m_p[11];
        r = clamp01(rr);
        g = clamp01(gg);
        b = clamp01(bb);
        return;
    }
    case K::SelectiveColor: {
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
        const float mid = r + g + b - mx - mn;
        float w[9] = {};
        if (r == mx) w[0] = mx - mid;            // rouges
        if (b == mn) w[1] = mid - mn;            // jaunes (r et g hauts)
        if (g == mx) w[2] = mx - mid;            // verts
        if (r == mn) w[3] = mid - mn;            // cyans
        if (b == mx) w[4] = mx - mid;            // bleus
        if (g == mn) w[5] = mid - mn;            // magentas
        // Une seule gamme secondaire pertinente selon la composante la plus haute.
        if (r == mn) { w[1] = 0; w[5] = 0; }
        if (g == mn) { w[1] = 0; w[3] = 0; }
        if (b == mn) { w[3] = 0; w[5] = 0; }
        w[6] = clamp01((mn - 0.5f) * 2);         // blancs
        w[8] = clamp01((0.5f - mx) * 2);         // noirs
        w[7] = clamp01(1 - std::abs(mx - 0.5f) - std::abs(mn - 0.5f)); // neutres
        float c = 1 - r, m = 1 - g, y = 1 - b;
        float dc = 0, dm = 0, dy = 0;
        const bool absolute = m_p[36] > 0.5f;
        auto sc = [absolute](float v) { return absolute ? 1.f : v; };
        for (int i = 0; i < 9; ++i) {
            if (w[i] <= 0)
                continue;
            const float *a = m_p + i * 4;
            dc += w[i] * (a[0] + a[3]) * sc(c);
            dm += w[i] * (a[1] + a[3]) * sc(m);
            dy += w[i] * (a[2] + a[3]) * sc(y);
        }
        c = clamp01(c + dc);
        m = clamp01(m + dm);
        y = clamp01(y + dy);
        r = 1 - c;
        g = 1 - m;
        b = 1 - y;
        return;
    }
    case K::GradientMap: {
        const int i = std::clamp(int(luminance(r, g, b) * 255.f + 0.5f), 0, 255);
        r = m_gradient[i * 3];
        g = m_gradient[i * 3 + 1];
        b = m_gradient[i * 3 + 2];
        return;
    }
    }
}

void applyAdjustment(QImage &image, const Adjustment &adj, const QImage &mask, const QPoint &maskOffset)
{
    if (image.isNull())
        return;
    if (image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const PreparedAdjustment prep(adj);
    const int w = image.width();
    parallelRows(image.height(), [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            const int my = y + maskOffset.y();
            const uchar *mrow = (!mask.isNull() && my >= 0 && my < mask.height()) ? mask.constScanLine(my) : nullptr;
            for (int x = 0; x < w; ++x) {
                float m = 1;
                if (!mask.isNull()) {
                    const int mx = x + maskOffset.x();
                    m = (mrow && mx >= 0 && mx < mask.width()) ? mrow[mx] / 255.f : 0.f;
                    if (m <= 0)
                        continue;
                }
                const QRgb px = row[x];
                const int a = qAlpha(px);
                if (a == 0)
                    continue;
                const QRgb u = qUnpremultiply(px);
                float r = qRed(u) / 255.f, g = qGreen(u) / 255.f, b = qBlue(u) / 255.f;
                const float r0 = r, g0 = g, b0 = b;
                prep.apply(r, g, b);
                if (m < 1) {
                    r = r0 + (r - r0) * m;
                    g = g0 + (g - g0) * m;
                    b = b0 + (b - b0) * m;
                }
                row[x] = qPremultiply(qRgba(int(clamp01(r) * 255.f + 0.5f), int(clamp01(g) * 255.f + 0.5f),
                                            int(clamp01(b) * 255.f + 0.5f), a));
            }
        }
    });
}

} // namespace mt::photo
