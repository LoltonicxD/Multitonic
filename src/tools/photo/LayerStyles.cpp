#include "tools/photo/LayerStyles.h"

#include "tools/photo/ImageOps.h"
#include "tools/photo/Parallel.h"

#include <QCoreApplication>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::photo {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

QStringList blendChoices()
{
    return {tr("Normal"), tr("Produit"), tr("Superposition (écran)"), tr("Incrustation"), tr("Lumière tamisée"),
            tr("Densité couleur −"), tr("Différence")};
}

QPainter::CompositionMode compositionFor(int choice)
{
    switch (choice) {
    case 1: return QPainter::CompositionMode_Multiply;
    case 2: return QPainter::CompositionMode_Screen;
    case 3: return QPainter::CompositionMode_Overlay;
    case 4: return QPainter::CompositionMode_SoftLight;
    case 5: return QPainter::CompositionMode_ColorDodge;
    case 6: return QPainter::CompositionMode_Difference;
    default: return QPainter::CompositionMode_SourceOver;
    }
}

QString hex(const QColor &c)
{
    return c.name(QColor::HexArgb);
}

// Décale une image Grayscale8 (zones découvertes remplies avec « fill »).
QImage shifted(const QImage &gray, const QPointF &d, uchar fill = 0)
{
    QImage out(gray.size(), QImage::Format_Grayscale8);
    out.fill(fill);
    const int dx = int(std::round(d.x())), dy = int(std::round(d.y()));
    for (int y = 0; y < gray.height(); ++y) {
        const int sy = y - dy;
        if (sy < 0 || sy >= gray.height())
            continue;
        const uchar *s = gray.constScanLine(sy);
        uchar *o = out.scanLine(y);
        for (int x = 0; x < gray.width(); ++x) {
            const int sx = x - dx;
            if (sx >= 0 && sx < gray.width())
                o[x] = s[sx];
        }
    }
    return out;
}

QImage multiply(const QImage &a, const QImage &b)
{
    QImage out(a.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < a.height(); ++y) {
        const uchar *p = a.constScanLine(y), *q = b.constScanLine(y);
        uchar *o = out.scanLine(y);
        for (int x = 0; x < a.width(); ++x)
            o[x] = uchar((p[x] * q[x] + 127) / 255);
    }
    return out;
}

QImage inverted(const QImage &g)
{
    QImage out = g.copy();
    out.invertPixels();
    return out;
}

QImage subtractClamp(const QImage &a, const QImage &b)
{
    QImage out(a.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < a.height(); ++y) {
        const uchar *p = a.constScanLine(y), *q = b.constScanLine(y);
        uchar *o = out.scanLine(y);
        for (int x = 0; x < a.width(); ++x)
            o[x] = uchar(std::max(0, p[x] - q[x]));
    }
    return out;
}

QImage scaleGray(const QImage &g, double k)
{
    QImage out(g.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < g.height(); ++y) {
        const uchar *p = g.constScanLine(y);
        uchar *o = out.scanLine(y);
        for (int x = 0; x < g.width(); ++x)
            o[x] = uchar(std::clamp(int(p[x] * k + 0.5), 0, 255));
    }
    return out;
}

QPointF offsetFor(double angleDeg, double distance)
{
    // L'angle est celui de la source de lumière : l'ombre part à l'opposé.
    const double a = qDegreesToRadians(angleDeg);
    return QPointF(-std::cos(a) * distance, std::sin(a) * distance);
}

void drawLayer(QImage &target, const QImage &src, int blendChoice)
{
    QPainter p(&target);
    p.setCompositionMode(compositionFor(blendChoice));
    p.drawImage(0, 0, src);
}

QImage bevelLayer(const QImage &alpha, const QVariantMap &p, bool highlight)
{
    const int style = int(num(p, "style"));
    const double size = std::max(1.0, num(p, "size", 5));
    const double depth = num(p, "depth", 100) / 100.0;
    const bool down = int(num(p, "direction")) == 1;
    const double soften = num(p, "soften");
    const double ang = qDegreesToRadians(num(p, "angle", 120));
    const double alt = qDegreesToRadians(num(p, "altitude", 30));
    // Carte de hauteur : alpha adouci (vers l'intérieur pour un biseau interne).
    QImage height;
    if (style == 1) // biseau externe
        height = ops::gaussianBlur(ops::dilate(alpha, size), size);
    else
        height = ops::gaussianBlur(alpha, size);
    if (soften > 0)
        height = ops::gaussianBlur(height, soften);
    const double lx = std::cos(ang) * std::cos(alt), ly = -std::sin(ang) * std::cos(alt), lz = std::sin(alt);
    const QColor color = colorParam(p, highlight ? "highlightColor" : "shadowColor", highlight ? Qt::white : Qt::black);
    const double opacity = num(p, highlight ? "highlightOpacity" : "shadowOpacity", 75) / 100.0;
    QImage out(alpha.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    const int w = alpha.width(), h = alpha.height();
    const double k = depth * 6.0 * (down ? -1 : 1);
    const double flat = lz;
    parallelRows(h, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            const uchar *hm = height.constScanLine(y);
            const uchar *hu = height.constScanLine(std::max(0, y - 1));
            const uchar *hd = height.constScanLine(std::min(h - 1, y + 1));
            const uchar *al = alpha.constScanLine(y);
            auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const double gx = (hm[std::min(w - 1, x + 1)] - hm[std::max(0, x - 1)]) / 255.0 * k;
                const double gy = (hd[x] - hu[x]) / 255.0 * k;
                const double nz = 1.0 / std::sqrt(gx * gx + gy * gy + 1);
                const double nx = -gx * nz, ny = -gy * nz;
                const double shade = nx * lx + ny * ly + nz * lz - flat;
                double v = highlight ? std::max(0.0, shade) : std::max(0.0, -shade);
                v = std::min(1.0, v * 2.2);
                // Zone d'application selon le style.
                double area;
                switch (style) {
                case 1: area = 1.0 - al[x] / 255.0; break;                // externe
                case 2: area = 1.0; break;                                // estampage
                case 3: area = 1.0; break;                                // oreiller
                default: area = al[x] / 255.0; break;                     // interne
                }
                const int aa = int(std::clamp(v * area * opacity * color.alphaF(), 0.0, 1.0) * 255 + 0.5);
                if (aa > 0)
                    o[x] = qPremultiply(qRgba(color.red(), color.green(), color.blue(), aa));
            }
        }
    });
    return out;
}

} // namespace

ParamList effectParams(Effect e)
{
    using P = ParamDef;
    const QStringList blends = blendChoices();
    switch (e) {
    case Effect::DropShadow:
        return {P::choice("blend", tr("Mode"), blends, 1), P::color("color", tr("Couleur"), Qt::black),
                P::integer("opacity", tr("Opacité"), 0, 100, 75, " %"), P::integer("angle", tr("Angle"), -180, 180, 120, "°"),
                P::integer("distance", tr("Distance"), 0, 500, 10, " px"), P::integer("spread", tr("Grossi"), 0, 100, 0, " %"),
                P::integer("size", tr("Taille"), 0, 250, 10, " px")};
    case Effect::InnerShadow:
        return {P::choice("blend", tr("Mode"), blends, 1), P::color("color", tr("Couleur"), Qt::black),
                P::integer("opacity", tr("Opacité"), 0, 100, 75, " %"), P::integer("angle", tr("Angle"), -180, 180, 120, "°"),
                P::integer("distance", tr("Distance"), 0, 500, 5, " px"), P::integer("choke", tr("Maillage"), 0, 100, 0, " %"),
                P::integer("size", tr("Taille"), 0, 250, 5, " px")};
    case Effect::OuterGlow:
        return {P::choice("blend", tr("Mode"), blends, 2), P::color("color", tr("Couleur"), QColor(0xFF, 0xFF, 0xBE)),
                P::integer("opacity", tr("Opacité"), 0, 100, 75, " %"), P::integer("spread", tr("Grossi"), 0, 100, 0, " %"),
                P::integer("size", tr("Taille"), 0, 250, 10, " px")};
    case Effect::InnerGlow:
        return {P::choice("blend", tr("Mode"), blends, 2), P::color("color", tr("Couleur"), QColor(0xFF, 0xFF, 0xBE)),
                P::integer("opacity", tr("Opacité"), 0, 100, 75, " %"),
                P::choice("source", tr("Source"), {tr("Contour"), tr("Centre")}),
                P::integer("choke", tr("Maillage"), 0, 100, 0, " %"), P::integer("size", tr("Taille"), 0, 250, 10, " px")};
    case Effect::Bevel:
        return {P::choice("style", tr("Style"), {tr("Biseau interne"), tr("Biseau externe"), tr("Estampage"), tr("Estampage oreiller")}),
                P::integer("depth", tr("Profondeur"), 1, 1000, 100, " %"),
                P::choice("direction", tr("Direction"), {tr("Haut"), tr("Bas")}),
                P::integer("size", tr("Taille"), 0, 250, 5, " px"), P::integer("soften", tr("Flou"), 0, 16, 0, " px"),
                P::integer("angle", tr("Angle"), -180, 180, 120, "°"), P::integer("altitude", tr("Altitude"), 0, 90, 30, "°"),
                P::color("highlightColor", tr("Couleur des tons clairs"), Qt::white),
                P::integer("highlightOpacity", tr("Opacité des tons clairs"), 0, 100, 75, " %"),
                P::color("shadowColor", tr("Couleur des ombres"), Qt::black),
                P::integer("shadowOpacity", tr("Opacité des ombres"), 0, 100, 75, " %")};
    case Effect::Satin:
        return {P::choice("blend", tr("Mode"), blends, 1), P::color("color", tr("Couleur"), Qt::black),
                P::integer("opacity", tr("Opacité"), 0, 100, 50, " %"), P::integer("angle", tr("Angle"), -180, 180, 19, "°"),
                P::integer("distance", tr("Distance"), 1, 250, 11, " px"), P::integer("size", tr("Taille"), 0, 250, 14, " px"),
                P::boolean("invert", tr("Inverser"), true)};
    case Effect::ColorOverlay:
        return {P::choice("blend", tr("Mode"), blends, 0), P::color("color", tr("Couleur"), QColor(0xF8, 0x71, 0x71)),
                P::integer("opacity", tr("Opacité"), 0, 100, 100, " %")};
    case Effect::GradientOverlay:
        return {P::choice("blend", tr("Mode"), blends, 0), P::integer("opacity", tr("Opacité"), 0, 100, 100, " %"),
                P::color("from", tr("Couleur de départ"), QColor(0x8B, 0x5C, 0xF6)),
                P::color("to", tr("Couleur d'arrivée"), QColor(0x22, 0xD3, 0xEE)),
                P::choice("kind", tr("Style"), {gradientKindName(GradientKind::Linear), gradientKindName(GradientKind::Radial),
                                                gradientKindName(GradientKind::Angle), gradientKindName(GradientKind::Reflected),
                                                gradientKindName(GradientKind::Diamond)}),
                P::integer("angle", tr("Angle"), -180, 180, 90, "°"), P::integer("scale", tr("Échelle"), 10, 150, 100, " %"),
                P::boolean("reverse", tr("Inverser"), false)};
    case Effect::Stroke:
        return {P::integer("size", tr("Taille"), 1, 250, 3, " px"),
                P::choice("position", tr("Position"), {tr("Extérieur"), tr("Intérieur"), tr("Centre")}),
                P::choice("blend", tr("Mode"), blends, 0), P::integer("opacity", tr("Opacité"), 0, 100, 100, " %"),
                P::color("color", tr("Couleur"), Qt::black)};
    case Effect::Count:
        break;
    }
    return {};
}

QVariantMap effectDefaults(Effect e)
{
    QVariantMap m = defaultsOf(effectParams(e));
    for (auto it = m.begin(); it != m.end(); ++it)
        if (it->typeId() == QMetaType::QColor)
            *it = hex(it->value<QColor>());
    return m;
}

void enableEffect(LayerStyle &style, Effect e, bool on)
{
    const int i = int(e);
    style.on[i] = on;
    if (on && style.params[i].isEmpty())
        style.params[i] = effectDefaults(e);
}

QImage renderStyled(const QImage &content, const LayerStyle &style, double fillOpacity)
{
    if (!style.any()) {
        if (fillOpacity >= 1.0)
            return content;
        QImage out = content.copy();
        ops::multiplyAlpha(out, {}, fillOpacity);
        return out;
    }
    const QImage alpha = ops::alphaChannel(content);
    QImage out(content.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    auto on = [&](Effect e) { return style.on[int(e)]; };
    auto P = [&](Effect e) -> const QVariantMap & { return style.params[int(e)]; };

    // --- Sous le contenu
    if (on(Effect::DropShadow)) {
        const auto &p = P(Effect::DropShadow);
        const double size = num(p, "size", 10), spread = num(p, "spread") / 100.0;
        QImage a = shifted(alpha, offsetFor(num(p, "angle", 120), num(p, "distance", 10)));
        if (spread > 0)
            a = ops::dilate(a, size * spread);
        a = ops::gaussianBlur(a, size * (1 - spread));
        drawLayer(out, ops::tinted(a, colorParam(p, "color", Qt::black), num(p, "opacity", 75) / 100.0), 0);
    }
    if (on(Effect::OuterGlow)) {
        const auto &p = P(Effect::OuterGlow);
        const double size = num(p, "size", 10), spread = num(p, "spread") / 100.0;
        QImage a = ops::dilate(alpha, std::max(1.0, size * spread));
        a = ops::gaussianBlur(a, size * (1 - spread) + 1);
        drawLayer(out, ops::tinted(a, colorParam(p, "color", Qt::yellow), num(p, "opacity", 75) / 100.0), int(num(p, "blend", 2)));
    }

    // --- Contenu
    {
        QImage c = content;
        if (fillOpacity < 1.0) {
            c = content.copy();
            ops::multiplyAlpha(c, {}, fillOpacity);
        }
        drawLayer(out, c, 0);
    }

    // --- Effets intérieurs (limités à la forme)
    if (on(Effect::Satin)) {
        const auto &p = P(Effect::Satin);
        const QPointF d = offsetFor(num(p, "angle", 19), num(p, "distance", 11));
        const double size = num(p, "size", 14);
        const QImage a1 = ops::gaussianBlur(shifted(alpha, d), size);
        const QImage a2 = ops::gaussianBlur(shifted(alpha, -d), size);
        QImage diff(alpha.size(), QImage::Format_Grayscale8);
        for (int y = 0; y < alpha.height(); ++y) {
            const uchar *p1 = a1.constScanLine(y), *p2 = a2.constScanLine(y);
            uchar *o = diff.scanLine(y);
            for (int x = 0; x < alpha.width(); ++x)
                o[x] = uchar(std::abs(p1[x] - p2[x]));
        }
        if (flag(p, "invert", true))
            diff.invertPixels();
        drawLayer(out, ops::tinted(multiply(diff, alpha), colorParam(p, "color", Qt::black), num(p, "opacity", 50) / 100.0),
                  int(num(p, "blend", 1)));
    }
    if (on(Effect::InnerShadow)) {
        const auto &p = P(Effect::InnerShadow);
        const double size = num(p, "size", 5), choke = num(p, "choke") / 100.0;
        QImage a = shifted(inverted(alpha), offsetFor(num(p, "angle", 120), num(p, "distance", 5)), 255);
        if (choke > 0)
            a = ops::dilate(a, size * choke);
        a = ops::gaussianBlur(a, size * (1 - choke));
        drawLayer(out, ops::tinted(multiply(a, alpha), colorParam(p, "color", Qt::black), num(p, "opacity", 75) / 100.0),
                  int(num(p, "blend", 1)));
    }
    if (on(Effect::InnerGlow)) {
        const auto &p = P(Effect::InnerGlow);
        const double size = num(p, "size", 10), choke = num(p, "choke") / 100.0;
        QImage a;
        if (int(num(p, "source")) == 1) { // centre
            a = ops::gaussianBlur(ops::erode(alpha, size * (1 - choke) * 0.5 + 1), size * (1 - choke));
        } else {
            a = inverted(alpha);
            if (choke > 0)
                a = ops::dilate(a, size * choke);
            a = ops::gaussianBlur(a, size * (1 - choke) + 1);
        }
        drawLayer(out, ops::tinted(multiply(a, alpha), colorParam(p, "color", Qt::yellow), num(p, "opacity", 75) / 100.0),
                  int(num(p, "blend", 2)));
    }
    if (on(Effect::ColorOverlay)) {
        const auto &p = P(Effect::ColorOverlay);
        drawLayer(out, ops::tinted(alpha, colorParam(p, "color", Qt::red), num(p, "opacity", 100) / 100.0), int(num(p, "blend")));
    }
    if (on(Effect::GradientOverlay)) {
        const auto &p = P(Effect::GradientOverlay);
        const QRect b = ops::opaqueBounds(alpha);
        if (!b.isEmpty()) {
            Gradient g;
            g.kind = GradientKind(std::clamp(int(num(p, "kind")), 0, 4));
            g.stops = {{0.0, colorParam(p, "from", Qt::black)}, {1.0, colorParam(p, "to", Qt::white)}};
            g.reverse = flag(p, "reverse");
            QImage grad(alpha.size(), QImage::Format_ARGB32_Premultiplied);
            const double a = qDegreesToRadians(num(p, "angle", 90));
            const QPointF dir(std::cos(a), -std::sin(a));
            const QPointF c = QRectF(b).center();
            double half = (std::abs(dir.x()) * b.width() + std::abs(dir.y()) * b.height()) / 2 * num(p, "scale", 100) / 100.0;
            half = std::max(1.0, half);
            if (g.kind == GradientKind::Linear)
                renderGradient(grad, g, c - dir * half, c + dir * half);
            else
                renderGradient(grad, g, c, c + dir * half);
            ops::multiplyAlpha(grad, alpha, num(p, "opacity", 100) / 100.0);
            drawLayer(out, grad, int(num(p, "blend")));
        }
    }
    if (on(Effect::Bevel)) {
        const auto &p = P(Effect::Bevel);
        QPainter painter(&out);
        painter.setCompositionMode(QPainter::CompositionMode_Screen);
        painter.drawImage(0, 0, bevelLayer(alpha, p, true));
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        painter.drawImage(0, 0, bevelLayer(alpha, p, false));
    }
    if (on(Effect::Stroke)) {
        const auto &p = P(Effect::Stroke);
        const double size = std::max(1.0, num(p, "size", 3));
        QImage ring;
        switch (int(num(p, "position"))) {
        case 1: ring = subtractClamp(alpha, ops::erode(alpha, size)); break;
        case 2: ring = subtractClamp(ops::dilate(alpha, size / 2), ops::erode(alpha, size / 2)); break;
        default: ring = subtractClamp(ops::dilate(alpha, size), scaleGray(alpha, 1.0)); break;
        }
        drawLayer(out, ops::tinted(ring, colorParam(p, "color", Qt::black), num(p, "opacity", 100) / 100.0), int(num(p, "blend")));
    }
    return out;
}

QVector<StylePreset> stylePresets()
{
    QVector<StylePreset> v;
    auto make = [](const QString &name, std::initializer_list<std::pair<Effect, QVariantMap>> fx) {
        StylePreset s;
        s.name = name;
        for (const auto &[e, overrides] : fx) {
            enableEffect(s.style, e);
            for (auto it = overrides.begin(); it != overrides.end(); ++it)
                s.style.params[int(e)].insert(it.key(), it.value());
        }
        return s;
    };
    v << make(tr("Ombre douce"), {{Effect::DropShadow, {{"opacity", 45}, {"distance", 8}, {"size", 18}}}});
    v << make(tr("Ombre dure"), {{Effect::DropShadow, {{"opacity", 90}, {"distance", 6}, {"size", 0}, {"blend", 0}}}});
    v << make(tr("Contour noir"), {{Effect::Stroke, {{"size", 4}}}});
    v << make(tr("Contour blanc"), {{Effect::Stroke, {{"size", 6}, {"color", "#ffffffff"}}}});
    v << make(tr("Néon"), {{Effect::OuterGlow, {{"color", "#ff22d3ee"}, {"size", 24}, {"opacity", 90}}},
                           {Effect::InnerGlow, {{"color", "#ffffffff"}, {"size", 6}, {"opacity", 60}}}});
    v << make(tr("Relief"), {{Effect::Bevel, {{"size", 8}, {"depth", 150}}}, {Effect::DropShadow, {{"opacity", 40}, {"size", 8}}}});
    v << make(tr("Bouton dégradé"), {{Effect::GradientOverlay, {}}, {Effect::Bevel, {{"size", 4}}},
                                    {Effect::DropShadow, {{"opacity", 35}, {"distance", 4}, {"size", 10}}}});
    v << make(tr("Lettrage autocollant"), {{Effect::Stroke, {{"size", 10}, {"color", "#ffffffff"}}},
                                          {Effect::DropShadow, {{"opacity", 50}, {"distance", 5}, {"size", 8}}}});
    v << make(tr("Gravure"), {{Effect::InnerShadow, {{"opacity", 80}, {"distance", 3}, {"size", 4}}},
                             {Effect::DropShadow, {{"color", "#80ffffff"}, {"blend", 0}, {"distance", 1}, {"size", 0}, {"angle", -90}}}});
    return v;
}

} // namespace mt::photo
