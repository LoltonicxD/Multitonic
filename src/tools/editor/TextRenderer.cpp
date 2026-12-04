#include "tools/editor/TextRenderer.h"

#include "tools/editor/Fonts.h"
#include "tools/editor/ImageFx.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace mt::editor::text {

namespace {

constexpr double kPi = 3.14159265358979323846;

double easeOutBack(double t)
{
    const double c1 = 1.70158, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3) + c1 * std::pow(t - 1, 2);
}

double easeOutCubic(double t)
{
    return 1 - std::pow(1 - t, 3);
}

double easeOutBounce(double t)
{
    const double n1 = 7.5625, d1 = 2.75;
    if (t < 1 / d1)
        return n1 * t * t;
    if (t < 2 / d1) {
        t -= 1.5 / d1;
        return n1 * t * t + 0.75;
    }
    if (t < 2.5 / d1) {
        t -= 2.25 / d1;
        return n1 * t * t + 0.9375;
    }
    t -= 2.625 / d1;
    return n1 * t * t + 0.984375;
}

struct Layout
{
    QFont font;
    QStringList lines;
    QVector<double> widths;
    double lineHeight = 0;
    double ascent = 0;
    double padding = 0;
    QRectF box; // fond compris
};

Layout layout(const TextClip &clip, const QSize &frame)
{
    Layout l;
    l.font = font(clip, frame);
    const QFontMetricsF fm(l.font);
    l.lines = clip.text.split('\n');
    if (l.lines.isEmpty())
        l.lines << QString();
    double w = 0;
    for (const QString &line : l.lines) {
        l.widths.append(fm.horizontalAdvance(line));
        w = std::max(w, l.widths.last());
    }
    l.lineHeight = fm.lineSpacing();
    l.ascent = fm.ascent();
    l.padding = fm.height() * (clip.background ? 0.35 : 0.1);
    const double h = l.lineHeight * l.lines.size();
    const QPointF c(clip.position.x() * frame.width(), clip.position.y() * frame.height());
    l.box = QRectF(c.x() - w / 2 - l.padding, c.y() - h / 2 - l.padding, w + 2 * l.padding, h + 2 * l.padding);
    return l;
}

// État de l'animation à un instant donné.
struct Anim
{
    double opacity = 1, scale = 1, dx = 0, dy = 0, rotation = 0, blur = 0;
    double wipe = 1;    // part visible, de gauche à droite
    double typed = 1;   // part des caractères tapés (machine à écrire)
    double letters = 1; // avancement de l'apparition lettre par lettre
};

// p = 1 : texte entièrement affiché ; p = 0 : début de l'entrée (ou fin de la sortie).
void applyAnimation(Anim &a, TextAnimation kind, double p, const QSize &frame, double px)
{
    const double e = easeOutCubic(p);
    const double W = frame.width(), H = frame.height();
    switch (kind) {
    case TextAnimation::None:
        break;
    case TextAnimation::Fade:
        a.opacity *= p;
        break;
    case TextAnimation::Pop:
        a.scale *= p < 1 ? std::max(0.01, 0.4 + 0.6 * easeOutBack(p)) : 1;
        a.opacity *= std::min(1.0, p * 2);
        break;
    case TextAnimation::SlideUp:
        a.dy += (1 - e) * H * 0.06;
        a.opacity *= p;
        break;
    case TextAnimation::SlideDown:
        a.dy -= (1 - e) * H * 0.06;
        a.opacity *= p;
        break;
    case TextAnimation::SlideLeft:
        a.dx += (1 - e) * W * 0.08;
        a.opacity *= p;
        break;
    case TextAnimation::SlideRight:
        a.dx -= (1 - e) * W * 0.08;
        a.opacity *= p;
        break;
    case TextAnimation::Zoom:
        a.scale *= 1 + (1 - e) * 1.2;
        a.opacity *= p;
        break;
    case TextAnimation::Typewriter:
        a.typed = std::min(a.typed, p);
        break;
    case TextAnimation::Letters:
        a.letters = std::min(a.letters, p);
        break;
    case TextAnimation::Blur:
        a.blur = std::max(a.blur, (1 - e) * px * 0.35);
        a.opacity *= std::min(1.0, p * 1.5);
        break;
    case TextAnimation::Bounce:
        a.dy -= (1 - easeOutBounce(p)) * H * 0.2;
        a.opacity *= std::min(1.0, p * 4);
        break;
    case TextAnimation::Spin:
        a.rotation -= (1 - e) * 200;
        a.scale *= 0.2 + 0.8 * e;
        a.opacity *= p;
        break;
    case TextAnimation::Wipe:
        a.wipe = std::min(a.wipe, e);
        break;
    }
}

Anim animationState(const TextClip &clip, const QSize &frame, double local, double px)
{
    Anim a;
    const double d = animationDuration(clip);
    if (d > 0) {
        if (clip.animationIn != TextAnimation::None)
            applyAnimation(a, clip.animationIn, std::clamp(local / d, 0.0, 1.0), frame, px);
        if (clip.animationOut != TextAnimation::None)
            applyAnimation(a, clip.animationOut, std::clamp((clip.duration - local) / d, 0.0, 1.0), frame, px);
    }
    const double t = local;
    switch (clip.loop) {
    case TextLoop::None:
    case TextLoop::Wave:
        break;
    case TextLoop::Pulse:
        a.scale *= 1 + 0.06 * std::sin(2 * kPi * t * 1.2);
        break;
    case TextLoop::Swing:
        a.rotation += 6 * std::sin(2 * kPi * t * 0.8);
        break;
    case TextLoop::Blink:
        a.opacity *= 0.6 + 0.4 * std::cos(2 * kPi * t * 1.5);
        break;
    case TextLoop::Float:
        a.dy += std::sin(2 * kPi * t * 0.5) * frame.height() * 0.012;
        break;
    case TextLoop::Shake:
        a.dx += std::sin(t * 53) * px * 0.04;
        a.dy += std::cos(t * 47) * px * 0.04;
        break;
    }
    return a;
}

struct Glyph
{
    QPainterPath path;
    double opacity = 1;
};

QVector<Glyph> buildGlyphs(const TextClip &clip, const Layout &l, const Anim &a, double local)
{
    QVector<Glyph> glyphs;
    const double px = l.font.pixelSize();
    const QPointF center = l.box.center();
    const bool perChar = a.typed < 1 || a.letters < 1 || clip.loop == TextLoop::Wave;
    double y = l.box.top() + l.padding + l.ascent;
    if (!perChar) {
        Glyph g;
        for (int i = 0; i < l.lines.size(); ++i) {
            g.path.addText(QPointF(center.x() - l.widths[i] / 2, y), l.font, l.lines[i]);
            y += l.lineHeight;
        }
        glyphs.append(g);
        return glyphs;
    }
    const QFontMetricsF fm(l.font);
    int total = 0;
    for (const QString &line : l.lines)
        total += int(line.size());
    total = std::max(total, 1);
    const int typedCount = a.typed < 1 ? int(std::floor(a.typed * total + 1e-9)) : total;
    int idx = 0;
    for (int i = 0; i < l.lines.size(); ++i) {
        const QString &line = l.lines[i];
        const double x0 = center.x() - l.widths[i] / 2;
        for (int k = 0; k < line.size(); ++k, ++idx) {
            if (idx >= typedCount)
                break;
            if (line[k].isSpace())
                continue;
            Glyph g;
            g.path.addText(QPointF(x0 + fm.horizontalAdvance(line.left(k)), y), l.font, QString(line[k]));
            double dy = 0;
            if (a.letters < 1) {
                const double lp = std::clamp((a.letters - double(idx) / total * 0.6) / 0.4, 0.0, 1.0);
                g.opacity = lp;
                dy += (1 - easeOutCubic(lp)) * px * 0.5;
            }
            if (clip.loop == TextLoop::Wave)
                dy += std::sin(2 * kPi * local * 1.2 - idx * 0.5) * px * 0.12;
            if (dy != 0)
                g.path.translate(0, dy);
            if (g.opacity > 0.001)
                glyphs.append(g);
        }
        y += l.lineHeight;
    }
    return glyphs;
}

// Dessine les glyphes pleins (et leur contour) d'une seule couleur : ombre et lueur.
QImage silhouette(const QVector<Glyph> &glyphs, const QRect &area, const QPointF &offset, const QColor &color,
                  double stroke)
{
    QImage img(area.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-QPointF(area.topLeft()) + offset);
    for (const Glyph &g : glyphs) {
        p.setOpacity(g.opacity);
        if (stroke > 0) {
            p.setPen(QPen(color, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(g.path);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(g.path);
    }
    p.end();
    return img;
}

} // namespace

QFont font(const TextClip &clip, const QSize &frame)
{
    fonts::ensureLoaded();
    QFont f;
    if (!clip.font.isEmpty())
        f.setFamily(clip.font);
    f.setBold(clip.bold);
    f.setItalic(clip.italic);
    const double shortSide = std::min(frame.width(), frame.height());
    const int px = std::max(1, int(std::lround(clip.size / 100.0 * shortSide)));
    f.setPixelSize(px);
    if (std::abs(clip.letterSpacing) > 0.01)
        f.setLetterSpacing(QFont::AbsoluteSpacing, px * clip.letterSpacing / 100.0);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

double animationDuration(const TextClip &clip)
{
    return std::max(0.0, std::min(clip.animationDuration, clip.duration / 2));
}

QRectF bounds(const TextClip &clip, const QSize &frame)
{
    return layout(clip, frame).box;
}

bool isAnimatedAt(const TextClip &clip, double local)
{
    if (clip.loop != TextLoop::None)
        return true;
    const double d = animationDuration(clip);
    return (clip.animationIn != TextAnimation::None && local < d)
        || (clip.animationOut != TextAnimation::None && local > clip.duration - d);
}

void paint(QPainter &p, const TextClip &clip, const QSize &frame, double local)
{
    if (clip.text.trimmed().isEmpty())
        return;
    const Layout l = layout(clip, frame);
    const double px = l.font.pixelSize();
    const Anim a = animationState(clip, frame, local, px);
    if (a.opacity <= 0.001 || a.wipe <= 0.001)
        return;
    const QVector<Glyph> glyphs = buildGlyphs(clip, l, a, local);
    if (glyphs.isEmpty() && !clip.background)
        return;

    const double outlineWidth = clip.outline > 0 ? px * clip.outline / 100.0 * 2 : 0;
    const bool drawShadow = clip.shadow && !clip.background;
    const double shadowSigma = clip.shadowBlur / 100.0 * px * 0.25;
    const QPointF shadowOffset = QPointF(0.6, 0.8) * (clip.shadowDistance / 100.0 * px);
    const double glowSigma = clip.glowSize / 100.0 * px * 0.35 + 1;

    double margin = px * 0.6 + outlineWidth + a.blur * 3;
    if (drawShadow)
        margin += clip.shadowDistance / 100.0 * px + shadowSigma * 3;
    if (clip.glow)
        margin += glowSigma * 3 + px * 0.1;
    const QRect area = l.box.adjusted(-margin, -margin, margin, margin).toAlignedRect();
    if (area.isEmpty())
        return;

    QImage layer(area.size(), QImage::Format_ARGB32_Premultiplied);
    layer.fill(Qt::transparent);
    QPainter lp(&layer);
    lp.setRenderHint(QPainter::Antialiasing);
    lp.setRenderHint(QPainter::TextAntialiasing);
    lp.translate(-QPointF(area.topLeft()));

    if (clip.background) {
        lp.setPen(Qt::NoPen);
        lp.setBrush(clip.backgroundColor);
        const double r = l.lineHeight * 0.22;
        lp.drawRoundedRect(l.box, r, r);
    }
    if (clip.glow && !glyphs.isEmpty()) {
        QImage g = silhouette(glyphs, area, {}, clip.glowColor, outlineWidth + px * 0.08);
        fx::blur(g, glowSigma);
        lp.drawImage(area.topLeft(), g);
        lp.drawImage(area.topLeft(), g); // deux passes : halo plus dense
    }
    if (drawShadow && !glyphs.isEmpty()) {
        QImage s = silhouette(glyphs, area, shadowOffset, clip.shadowColor, outlineWidth);
        fx::blur(s, shadowSigma);
        lp.drawImage(area.topLeft(), s);
    }
    if (outlineWidth > 0) {
        lp.setPen(QPen(clip.outlineColor, outlineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        lp.setBrush(Qt::NoBrush);
        for (const Glyph &g : glyphs) {
            lp.setOpacity(g.opacity);
            lp.drawPath(g.path);
        }
    }
    QBrush fill(clip.color);
    if (clip.gradient) {
        const QRectF r = l.box.adjusted(l.padding, l.padding, -l.padding, -l.padding);
        const double rad = clip.gradientAngle * kPi / 180;
        const QPointF dir(std::cos(rad), std::sin(rad));
        const double half = 0.5 * (std::abs(r.width() * dir.x()) + std::abs(r.height() * dir.y()));
        QLinearGradient grad(r.center() - dir * half, r.center() + dir * half);
        grad.setColorAt(0, clip.color);
        grad.setColorAt(1, clip.color2);
        fill = QBrush(grad);
    }
    lp.setPen(Qt::NoPen);
    lp.setBrush(fill);
    for (const Glyph &g : glyphs) {
        lp.setOpacity(g.opacity);
        lp.drawPath(g.path);
    }
    lp.end();
    if (a.blur > 0.3)
        fx::blur(layer, a.blur);

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setOpacity(p.opacity() * a.opacity);
    const QPointF center = l.box.center();
    p.translate(center.x() + a.dx, center.y() + a.dy);
    if (a.rotation != 0)
        p.rotate(a.rotation);
    p.scale(a.scale, a.scale);
    p.translate(-center.x(), -center.y());
    if (a.wipe < 1)
        p.setClipRect(QRectF(area.left(), area.top(), (l.box.left() - area.left()) + l.box.width() * a.wipe,
                             area.height()));
    p.drawImage(area.topLeft(), layer);
    p.restore();
}

QImage render(const TextClip &clip, const QSize &frame, double local)
{
    QImage img(frame, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    paint(p, clip, frame, local);
    p.end();
    return img;
}

// ---------------------------------------------------------------------------
// Styles prêts à l'emploi
// ---------------------------------------------------------------------------

namespace {

struct StyleBuilder
{
    TextClip t;
    StyleBuilder(const QString &family, const QColor &color, bool bold = true)
    {
        t.font = family;
        t.color = color;
        t.bold = bold;
        t.shadow = false;
    }
    StyleBuilder &gradient(const QColor &c2, double angle = 90)
    {
        t.gradient = true;
        t.color2 = c2;
        t.gradientAngle = angle;
        return *this;
    }
    StyleBuilder &outline(double w, const QColor &c)
    {
        t.outline = w;
        t.outlineColor = c;
        return *this;
    }
    StyleBuilder &shadow(const QColor &c, double distance, double blur)
    {
        t.shadow = true;
        t.shadowColor = c;
        t.shadowDistance = distance;
        t.shadowBlur = blur;
        return *this;
    }
    StyleBuilder &glow(const QColor &c, double size)
    {
        t.glow = true;
        t.glowColor = c;
        t.glowSize = size;
        return *this;
    }
    StyleBuilder &background(const QColor &c)
    {
        t.background = true;
        t.backgroundColor = c;
        return *this;
    }
    StyleBuilder &spacing(double s)
    {
        t.letterSpacing = s;
        return *this;
    }
    operator TextClip() const { return t; }
};

} // namespace

const QVector<TextStyle> &styles()
{
    static const QVector<TextStyle> list{
        {QObject::tr("Classique"), StyleBuilder("Poppins", Qt::white).shadow(QColor(0, 0, 0, 120), 7.5, 25)},
        {QObject::tr("Sous-titre"), StyleBuilder("Poppins", Qt::white).background(QColor(0, 0, 0, 170))},
        {QObject::tr("Youtubeur"), StyleBuilder("Luckiest Guy", QColor(255, 230, 0), false)
                                       .outline(14, QColor(20, 20, 20))
                                       .shadow(QColor(0, 0, 0, 170), 10, 30)},
        {QObject::tr("Néon rose"), StyleBuilder("Righteous", QColor(255, 240, 252), false).glow(QColor(255, 43, 214), 55)},
        {QObject::tr("Néon bleu"), StyleBuilder("Audiowide", QColor(224, 255, 255), false).glow(QColor(0, 200, 255), 55)},
        {QObject::tr("Cinéma"), StyleBuilder("Cinzel", Qt::white).spacing(25).shadow(QColor(0, 0, 0, 160), 3, 40)},
        {QObject::tr("Élégant doré"), StyleBuilder("Great Vibes", QColor(255, 241, 168), false)
                                          .gradient(QColor(200, 137, 30))
                                          .shadow(QColor(0, 0, 0, 140), 5, 30)},
        {QObject::tr("Gaming"), StyleBuilder("Black Ops One", QColor(255, 210, 0), false)
                                    .gradient(QColor(255, 60, 0))
                                    .outline(8, QColor(15, 15, 15))},
        {QObject::tr("Synthwave"), StyleBuilder("Monoton", QColor(255, 79, 216), false)
                                       .gradient(QColor(79, 227, 255))
                                       .glow(QColor(176, 38, 255), 45)},
        {QObject::tr("BD"), StyleBuilder("Bangers", Qt::white, false)
                                .outline(16, QColor(17, 17, 17))
                                .shadow(QColor(224, 38, 46), 12, 0)},
        {QObject::tr("Manuscrit"), StyleBuilder("Caveat", Qt::white).shadow(QColor(0, 0, 0, 140), 6, 35)},
        {QObject::tr("Impact"), StyleBuilder("Anton", Qt::white, false).spacing(4).outline(6, Qt::black)},
        {QObject::tr("Pixel"), StyleBuilder("Press Start 2P", QColor(124, 255, 79), false)
                                   .shadow(QColor(0, 80, 0), 10, 0)},
        {QObject::tr("Horreur"), StyleBuilder("Creepster", QColor(213, 22, 26), false)
                                     .glow(QColor(96, 0, 0), 50)
                                     .shadow(QColor(0, 0, 0, 200), 6, 20)},
        {QObject::tr("Bulle"), StyleBuilder("Fredoka", QColor(34, 34, 34)).background(QColor(255, 217, 59))},
        {QObject::tr("Pastel"), StyleBuilder("Pacifico", QColor(255, 143, 184), false)
                                    .outline(10, Qt::white)
                                    .shadow(QColor(0, 0, 0, 90), 6, 30)},
        {QObject::tr("Minimal"), StyleBuilder("Montserrat", Qt::white, false).spacing(30)},
        {QObject::tr("Titre choc"), StyleBuilder("Bebas Neue", Qt::white, false)
                                        .gradient(QColor(154, 208, 255))
                                        .shadow(QColor(0, 0, 0, 150), 6, 25)},
        {QObject::tr("Feutre"), StyleBuilder("Permanent Marker", Qt::white, false).shadow(QColor(0, 0, 0, 130), 6, 15)},
        {QObject::tr("Rétro jeu"), StyleBuilder("Bungee", QColor(255, 90, 54), false)
                                       .outline(6, Qt::white)
                                       .shadow(QColor(43, 16, 85), 12, 0)},
    };
    return list;
}

void applyStyle(TextClip &c, const TextClip &s)
{
    c.font = s.font;
    c.bold = s.bold;
    c.italic = s.italic;
    c.color = s.color;
    c.gradient = s.gradient;
    c.color2 = s.color2;
    c.gradientAngle = s.gradientAngle;
    c.letterSpacing = s.letterSpacing;
    c.outline = s.outline;
    c.outlineColor = s.outlineColor;
    c.shadow = s.shadow;
    c.shadowColor = s.shadowColor;
    c.shadowBlur = s.shadowBlur;
    c.shadowDistance = s.shadowDistance;
    c.glow = s.glow;
    c.glowColor = s.glowColor;
    c.glowSize = s.glowSize;
    c.background = s.background;
    c.backgroundColor = s.backgroundColor;
}

} // namespace mt::editor::text
