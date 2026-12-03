#include "tools/photo/Document.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QUuid>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::photo {

namespace {

struct BlendInfo
{
    BlendMode mode;
    const char *key;
    const char *name;
};

const BlendInfo kBlends[] = {
    {BlendMode::Normal, "normal", QT_TRANSLATE_NOOP("Photo", "Normal")},
    {BlendMode::Dissolve, "dissolve", QT_TRANSLATE_NOOP("Photo", "Fondu")},
    {BlendMode::Darken, "darken", QT_TRANSLATE_NOOP("Photo", "Obscurcir")},
    {BlendMode::Multiply, "multiply", QT_TRANSLATE_NOOP("Photo", "Produit")},
    {BlendMode::ColorBurn, "colorBurn", QT_TRANSLATE_NOOP("Photo", "Densité couleur +")},
    {BlendMode::LinearBurn, "linearBurn", QT_TRANSLATE_NOOP("Photo", "Densité linéaire +")},
    {BlendMode::DarkerColor, "darkerColor", QT_TRANSLATE_NOOP("Photo", "Couleur plus foncée")},
    {BlendMode::Lighten, "lighten", QT_TRANSLATE_NOOP("Photo", "Éclaircir")},
    {BlendMode::Screen, "screen", QT_TRANSLATE_NOOP("Photo", "Superposition (écran)")},
    {BlendMode::ColorDodge, "colorDodge", QT_TRANSLATE_NOOP("Photo", "Densité couleur −")},
    {BlendMode::LinearDodge, "linearDodge", QT_TRANSLATE_NOOP("Photo", "Densité linéaire − (ajout)")},
    {BlendMode::LighterColor, "lighterColor", QT_TRANSLATE_NOOP("Photo", "Couleur plus claire")},
    {BlendMode::Overlay, "overlay", QT_TRANSLATE_NOOP("Photo", "Incrustation")},
    {BlendMode::SoftLight, "softLight", QT_TRANSLATE_NOOP("Photo", "Lumière tamisée")},
    {BlendMode::HardLight, "hardLight", QT_TRANSLATE_NOOP("Photo", "Lumière crue")},
    {BlendMode::VividLight, "vividLight", QT_TRANSLATE_NOOP("Photo", "Lumière vive")},
    {BlendMode::LinearLight, "linearLight", QT_TRANSLATE_NOOP("Photo", "Lumière linéaire")},
    {BlendMode::PinLight, "pinLight", QT_TRANSLATE_NOOP("Photo", "Lumière ponctuelle")},
    {BlendMode::HardMix, "hardMix", QT_TRANSLATE_NOOP("Photo", "Mélange maximal")},
    {BlendMode::Difference, "difference", QT_TRANSLATE_NOOP("Photo", "Différence")},
    {BlendMode::Exclusion, "exclusion", QT_TRANSLATE_NOOP("Photo", "Exclusion")},
    {BlendMode::Subtract, "subtract", QT_TRANSLATE_NOOP("Photo", "Soustraction")},
    {BlendMode::Divide, "divide", QT_TRANSLATE_NOOP("Photo", "Division")},
    {BlendMode::Hue, "hue", QT_TRANSLATE_NOOP("Photo", "Teinte")},
    {BlendMode::Saturation, "saturation", QT_TRANSLATE_NOOP("Photo", "Saturation")},
    {BlendMode::Color, "color", QT_TRANSLATE_NOOP("Photo", "Couleur")},
    {BlendMode::Luminosity, "luminosity", QT_TRANSLATE_NOOP("Photo", "Luminosité")},
    {BlendMode::PassThrough, "passThrough", QT_TRANSLATE_NOOP("Photo", "Transfert")},
};

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

} // namespace

QString blendModeName(BlendMode mode)
{
    for (const auto &b : kBlends)
        if (b.mode == mode)
            return tr(b.name);
    return {};
}

QString blendModeKey(BlendMode mode)
{
    for (const auto &b : kBlends)
        if (b.mode == mode)
            return QString::fromLatin1(b.key);
    return QStringLiteral("normal");
}

BlendMode blendModeFromKey(const QString &key)
{
    for (const auto &b : kBlends)
        if (key == QLatin1String(b.key))
            return b.mode;
    return BlendMode::Normal;
}

QVector<BlendMode> blendModeMenu(bool group)
{
    using B = BlendMode;
    QVector<B> v;
    if (group)
        v << B::PassThrough;
    v << B::Normal << B::Dissolve << B::Count
      << B::Darken << B::Multiply << B::ColorBurn << B::LinearBurn << B::DarkerColor << B::Count
      << B::Lighten << B::Screen << B::ColorDodge << B::LinearDodge << B::LighterColor << B::Count
      << B::Overlay << B::SoftLight << B::HardLight << B::VividLight << B::LinearLight << B::PinLight << B::HardMix << B::Count
      << B::Difference << B::Exclusion << B::Subtract << B::Divide << B::Count
      << B::Hue << B::Saturation << B::Color << B::Luminosity;
    return v;
}

QString layerTypeKey(LayerType t)
{
    switch (t) {
    case LayerType::Pixel: return QStringLiteral("pixel");
    case LayerType::Text: return QStringLiteral("text");
    case LayerType::Shape: return QStringLiteral("shape");
    case LayerType::Fill: return QStringLiteral("fill");
    case LayerType::Adjustment: return QStringLiteral("adjustment");
    case LayerType::Group: return QStringLiteral("group");
    }
    return QStringLiteral("pixel");
}

LayerType layerTypeFromKey(const QString &key)
{
    for (LayerType t : {LayerType::Pixel, LayerType::Text, LayerType::Shape, LayerType::Fill, LayerType::Adjustment, LayerType::Group})
        if (layerTypeKey(t) == key)
            return t;
    return LayerType::Pixel;
}

QString gradientKindName(GradientKind k)
{
    switch (k) {
    case GradientKind::Linear: return tr("Linéaire");
    case GradientKind::Radial: return tr("Radial");
    case GradientKind::Angle: return tr("Angulaire");
    case GradientKind::Reflected: return tr("Réfléchi");
    case GradientKind::Diamond: return tr("Losange");
    }
    return {};
}

QString shapeKindName(ShapeKind k)
{
    switch (k) {
    case ShapeKind::Rectangle: return tr("Rectangle");
    case ShapeKind::RoundedRect: return tr("Rectangle arrondi");
    case ShapeKind::Ellipse: return tr("Ellipse");
    case ShapeKind::Line: return tr("Ligne");
    case ShapeKind::Polygon: return tr("Polygone");
    case ShapeKind::Star: return tr("Étoile");
    case ShapeKind::Arrow: return tr("Flèche");
    case ShapeKind::Heart: return tr("Cœur");
    }
    return {};
}

QString effectName(Effect e)
{
    switch (e) {
    case Effect::DropShadow: return tr("Ombre portée");
    case Effect::InnerShadow: return tr("Ombre interne");
    case Effect::OuterGlow: return tr("Lueur externe");
    case Effect::InnerGlow: return tr("Lueur interne");
    case Effect::Bevel: return tr("Biseautage et estampage");
    case Effect::Satin: return tr("Satin");
    case Effect::ColorOverlay: return tr("Incrustation couleur");
    case Effect::GradientOverlay: return tr("Incrustation en dégradé");
    case Effect::Stroke: return tr("Contour");
    case Effect::Count: break;
    }
    return {};
}

QString effectKey(Effect e)
{
    static const char *keys[] = {"dropShadow", "innerShadow", "outerGlow", "innerGlow", "bevel", "satin",
                                 "colorOverlay", "gradientOverlay", "stroke"};
    return QString::fromLatin1(keys[int(e)]);
}

bool LayerStyle::any() const
{
    for (bool b : on)
        if (b)
            return true;
    return false;
}

bool LayerStyle::operator==(const LayerStyle &o) const
{
    for (int i = 0; i < int(Effect::Count); ++i)
        if (on[i] != o.on[i] || params[i] != o.params[i])
            return false;
    return true;
}

// ---------------------------------------------------------------------------
// Dégradés
// ---------------------------------------------------------------------------

QColor Gradient::colorAt(double t) const
{
    t = std::clamp(t, 0.0, 1.0);
    if (reverse)
        t = 1.0 - t;
    if (stops.isEmpty())
        return Qt::transparent;
    if (t <= stops.first().first)
        return stops.first().second;
    for (int i = 1; i < stops.size(); ++i) {
        if (t <= stops[i].first) {
            const auto &a = stops[i - 1];
            const auto &b = stops[i];
            const double span = std::max(1e-9, b.first - a.first);
            const double f = (t - a.first) / span;
            auto mix = [f](double x, double y) { return x + (y - x) * f; };
            QColor c;
            c.setRgbF(float(mix(a.second.redF(), b.second.redF())), float(mix(a.second.greenF(), b.second.greenF())),
                      float(mix(a.second.blueF(), b.second.blueF())), float(mix(a.second.alphaF(), b.second.alphaF())));
            return c;
        }
    }
    return stops.last().second;
}

double gradientParam(GradientKind kind, const QPointF &from, const QPointF &to, const QPointF &p)
{
    const QPointF d = to - from;
    const double len2 = d.x() * d.x() + d.y() * d.y();
    const double len = std::sqrt(len2);
    if (len < 1e-6)
        return 0;
    const QPointF v = p - from;
    switch (kind) {
    case GradientKind::Linear:
        return std::clamp((v.x() * d.x() + v.y() * d.y()) / len2, 0.0, 1.0);
    case GradientKind::Reflected:
        return std::clamp(std::abs(v.x() * d.x() + v.y() * d.y()) / len2, 0.0, 1.0);
    case GradientKind::Radial:
        return std::clamp(std::sqrt(v.x() * v.x() + v.y() * v.y()) / len, 0.0, 1.0);
    case GradientKind::Diamond: {
        // Distance « losange » dans le repère du tracé.
        const double ux = d.x() / len, uy = d.y() / len;
        const double a = std::abs(v.x() * ux + v.y() * uy);
        const double b = std::abs(-v.x() * uy + v.y() * ux);
        return std::clamp((a + b) / len, 0.0, 1.0);
    }
    case GradientKind::Angle: {
        const double a0 = std::atan2(d.y(), d.x());
        double a = std::atan2(v.y(), v.x()) - a0;
        while (a < 0)
            a += 2 * M_PI;
        while (a >= 2 * M_PI)
            a -= 2 * M_PI;
        return a / (2 * M_PI);
    }
    }
    return 0;
}

void renderGradient(QImage &image, const Gradient &g, const QPointF &from, const QPointF &to, const QPoint &imageOffset)
{
    if (image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    constexpr int N = 1024;
    QVector<QRgb> lut(N);
    for (int i = 0; i < N; ++i)
        lut[i] = qPremultiply(g.colorAt(double(i) / (N - 1)).rgba());
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const double t = gradientParam(g.kind, from, to, QPointF(x + imageOffset.x() + 0.5, y + imageOffset.y() + 0.5));
            row[x] = lut[std::clamp(int(t * (N - 1) + 0.5), 0, N - 1)];
        }
    }
}

// ---------------------------------------------------------------------------
// Document
// ---------------------------------------------------------------------------

namespace {

Layer *findIn(QVector<Layer> &list, const QString &id)
{
    for (Layer &l : list) {
        if (l.id == id)
            return &l;
        if (Layer *c = findIn(l.children, id))
            return c;
    }
    return nullptr;
}

QVector<Layer> *containerIn(QVector<Layer> &list, const QString &id, int *index, Layer **parent, Layer *owner)
{
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].id == id) {
            if (index)
                *index = i;
            if (parent)
                *parent = owner;
            return &list;
        }
        if (auto *c = containerIn(list[i].children, id, index, parent, &list[i]))
            return c;
    }
    return nullptr;
}

void flattenInto(const QVector<Layer> &list, QVector<const Layer *> &out)
{
    for (const Layer &l : list) {
        out << &l;
        flattenInto(l.children, out);
    }
}

} // namespace

Layer *Document::find(const QString &id)
{
    if (id.isEmpty())
        return nullptr;
    return findIn(layers, id);
}

const Layer *Document::find(const QString &id) const
{
    return const_cast<Document *>(this)->find(id);
}

QVector<Layer> *Document::containerOf(const QString &id, int *index, Layer **parent)
{
    if (parent)
        *parent = nullptr;
    return containerIn(layers, id, index, parent, nullptr);
}

Layer *Document::parentOf(const QString &id)
{
    Layer *p = nullptr;
    containerOf(id, nullptr, &p);
    return p;
}

QVector<const Layer *> Document::flatten() const
{
    QVector<const Layer *> out;
    flattenInto(layers, out);
    return out;
}

int Document::layerCount() const
{
    return int(flatten().size());
}

QString Document::uniqueName(const QString &base) const
{
    const auto all = flatten();
    auto taken = [&](const QString &n) {
        return std::any_of(all.begin(), all.end(), [&](const Layer *l) { return l->name == n; });
    };
    for (int i = 1;; ++i) {
        const QString n = QStringLiteral("%1 %2").arg(base).arg(i);
        if (!taken(n))
            return n;
    }
}

QString newLayerId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
}

QImage blankLayerImage(const QSize &size, const QColor &fill)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(fill.isValid() ? qPremultiply(fill.rgba()) : 0u);
    return img;
}

Layer makePixelLayer(const QString &name, const QSize &size, const QColor &fill)
{
    Layer l;
    l.id = newLayerId();
    l.name = name;
    l.type = LayerType::Pixel;
    l.image = blankLayerImage(size, fill);
    return l;
}

Document makeDocument(const QSize &size, const QColor &background)
{
    Document d;
    d.size = size;
    Layer bg = makePixelLayer(QCoreApplication::translate("Photo", "Arrière-plan"), size, background);
    d.activeId = bg.id;
    d.layers << bg;
    return d;
}

Document documentFromImage(const QImage &image, const QString &layerName)
{
    Document d;
    d.size = image.size();
    if (image.dotsPerMeterX() > 0)
        d.dpi = std::round(image.dotsPerMeterX() * 0.0254);
    Layer l;
    l.id = newLayerId();
    l.name = layerName;
    l.image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    d.activeId = l.id;
    d.layers << l;
    return d;
}

// ---------------------------------------------------------------------------
// Rendu des calques vectoriels
// ---------------------------------------------------------------------------

QPainterPath shapePath(const ShapeData &s)
{
    QPainterPath path;
    const QRectF r = s.rect.normalized();
    switch (s.kind) {
    case ShapeKind::Rectangle:
        path.addRect(r);
        break;
    case ShapeKind::RoundedRect: {
        const double rad = std::min({s.radius, r.width() / 2, r.height() / 2});
        path.addRoundedRect(r, rad, rad);
        break;
    }
    case ShapeKind::Ellipse:
        path.addEllipse(r);
        break;
    case ShapeKind::Line:
        path.moveTo(s.rect.topLeft());
        path.lineTo(s.rect.bottomRight());
        break;
    case ShapeKind::Arrow: {
        const QPointF a = s.rect.topLeft(), b = s.rect.bottomRight();
        const QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1) {
            path.moveTo(a);
            path.lineTo(b);
            break;
        }
        const QPointF u = d / len, n(-u.y(), u.x());
        const double w = std::max(2.0, s.strokeWidth * 1.5 + 6);
        const double head = std::min(len * 0.45, w * 3.2);
        const QPointF base = b - u * head;
        path.moveTo(a + n * (w / 2));
        path.lineTo(base + n * (w / 2));
        path.lineTo(base + n * (w * 1.6));
        path.lineTo(b);
        path.lineTo(base - n * (w * 1.6));
        path.lineTo(base - n * (w / 2));
        path.lineTo(a - n * (w / 2));
        path.closeSubpath();
        break;
    }
    case ShapeKind::Polygon:
    case ShapeKind::Star: {
        const int n = std::max(3, s.sides);
        const QPointF c = r.center();
        const double rx = r.width() / 2, ry = r.height() / 2;
        const bool star = s.kind == ShapeKind::Star;
        const int count = star ? n * 2 : n;
        for (int i = 0; i < count; ++i) {
            const double a = -M_PI / 2 + i * 2 * M_PI / count;
            const double k = (star && (i % 2)) ? std::clamp(s.innerRatio, 0.05, 1.0) : 1.0;
            const QPointF p(c.x() + std::cos(a) * rx * k, c.y() + std::sin(a) * ry * k);
            if (i == 0)
                path.moveTo(p);
            else
                path.lineTo(p);
        }
        path.closeSubpath();
        break;
    }
    case ShapeKind::Heart: {
        const double x = r.x(), y = r.y(), w = r.width(), h = r.height();
        path.moveTo(x + w / 2, y + h * 0.28);
        path.cubicTo(x + w / 2, y, x, y, x, y + h * 0.32);
        path.cubicTo(x, y + h * 0.6, x + w / 2, y + h * 0.78, x + w / 2, y + h);
        path.cubicTo(x + w / 2, y + h * 0.78, x + w, y + h * 0.6, x + w, y + h * 0.32);
        path.cubicTo(x + w, y, x + w / 2, y, x + w / 2, y + h * 0.28);
        path.closeSubpath();
        break;
    }
    }
    if (!qFuzzyIsNull(s.rotation)) {
        QTransform t;
        const QPointF c = r.center();
        t.translate(c.x(), c.y());
        t.rotate(s.rotation);
        t.translate(-c.x(), -c.y());
        path = t.map(path);
    }
    return path;
}

namespace {

QFont textFont(const TextData &t)
{
    QFont f(t.family);
    f.setPixelSize(std::max(1, int(std::round(t.size))));
    f.setBold(t.bold);
    f.setItalic(t.italic);
    f.setUnderline(t.underline);
    f.setStrikeOut(t.strikeout);
    if (t.allCaps)
        f.setCapitalization(QFont::AllUppercase);
    f.setLetterSpacing(QFont::AbsoluteSpacing, t.letterSpacing);
    f.setStyleStrategy(t.antialias ? QFont::PreferAntialias : QFont::NoAntialias);
    return f;
}

struct TextLines
{
    QVector<QTextLayout *> layouts;
    QSizeF size;
    ~TextLines() { qDeleteAll(layouts); }
};

// Mise en page : un QTextLayout par paragraphe, retour à la ligne si boxWidth > 0.
void layoutText(const TextData &t, TextLines &out)
{
    const QFont font = textFont(t);
    const QFontMetricsF fm(font);
    const double lineStep = std::max(1.0, t.size * std::max(0.3, t.lineHeight));
    double y = 0;
    double maxW = 0;
    const QStringList paragraphs = t.text.split(QLatin1Char('\n'));
    for (const QString &para : paragraphs) {
        auto *layout = new QTextLayout(para, font);
        QTextOption opt;
        opt.setWrapMode(t.boxWidth > 0 ? QTextOption::WordWrap : QTextOption::NoWrap);
        layout->setTextOption(opt);
        layout->beginLayout();
        for (;;) {
            QTextLine line = layout->createLine();
            if (!line.isValid())
                break;
            if (t.boxWidth > 0)
                line.setLineWidth(t.boxWidth);
            else
                line.setLineWidth(1e6);
            line.setPosition(QPointF(0, y));
            y += lineStep;
            maxW = std::max(maxW, line.naturalTextWidth());
        }
        layout->endLayout();
        out.layouts << layout;
    }
    const double width = t.boxWidth > 0 ? t.boxWidth : maxW;
    // Alignement : décale chaque ligne dans la largeur du bloc.
    for (QTextLayout *layout : out.layouts) {
        for (int i = 0; i < layout->lineCount(); ++i) {
            QTextLine line = layout->lineAt(i);
            const double w = line.naturalTextWidth();
            const double dx = t.align == 1 ? (width - w) / 2 : (t.align == 2 ? width - w : 0);
            line.setPosition(QPointF(dx, line.position().y()));
        }
    }
    out.size = QSizeF(width, std::max(y - lineStep + fm.height(), fm.height()));
}

QTransform textTransform(const TextData &t, const QSizeF &size)
{
    QTransform tr;
    tr.translate(t.pos.x(), t.pos.y());
    if (!qFuzzyIsNull(t.rotation)) {
        tr.translate(size.width() / 2, size.height() / 2);
        tr.rotate(t.rotation);
        tr.translate(-size.width() / 2, -size.height() / 2);
    }
    return tr;
}

} // namespace

QRectF textBounds(const TextData &t)
{
    TextLines lines;
    layoutText(t, lines);
    const QRectF local(QPointF(0, 0), lines.size);
    return textTransform(t, lines.size).mapRect(local);
}

namespace {

void paintText(QPainter &p, const TextData &t)
{
    TextLines lines;
    layoutText(t, lines);
    p.save();
    p.setTransform(textTransform(t, lines.size), true);
    p.setPen(t.color);
    p.setRenderHint(QPainter::TextAntialiasing, t.antialias);
    p.setRenderHint(QPainter::Antialiasing, t.antialias);
    for (QTextLayout *layout : lines.layouts)
        layout->draw(&p, QPointF(0, 0));
    p.restore();
}

void paintShape(QPainter &p, const ShapeData &s)
{
    const QPainterPath path = shapePath(s);
    p.setRenderHint(QPainter::Antialiasing);
    const bool open = s.kind == ShapeKind::Line;
    if (s.fill && !open)
        p.fillPath(path, s.fillColor);
    if (s.stroke || open) {
        QPen pen(open && !s.stroke ? s.fillColor : s.strokeColor, std::max(0.5, s.strokeWidth));
        pen.setJoinStyle(Qt::MiterJoin);
        pen.setCapStyle(open ? Qt::RoundCap : Qt::SquareCap);
        if (s.dash == 1)
            pen.setStyle(Qt::DashLine);
        else if (s.dash == 2)
            pen.setStyle(Qt::DotLine);
        p.strokePath(path, pen);
    }
}

void paintFill(QImage &img, const FillData &f)
{
    switch (f.kind) {
    case FillKind::Solid:
        img.fill(qPremultiply(f.color.rgba()));
        break;
    case FillKind::Gradient: {
        const QPointF c(img.width() / 2.0, img.height() / 2.0);
        const double rad = qDegreesToRadians(f.angle);
        const QPointF dir(std::cos(rad), -std::sin(rad));
        double half;
        if (f.gradient.kind == GradientKind::Linear)
            half = (std::abs(dir.x()) * img.width() + std::abs(dir.y()) * img.height()) / 2;
        else
            half = std::hypot(img.width(), img.height()) / 2;
        half *= std::max(1.0, f.scale) / 100.0;
        if (f.gradient.kind == GradientKind::Linear)
            renderGradient(img, f.gradient, c - dir * half, c + dir * half);
        else
            renderGradient(img, f.gradient, c, c + dir * half);
        break;
    }
    case FillKind::Pattern: {
        const int s = std::max(2, f.patternSize);
        const QRgb a = qPremultiply(f.color.rgba()), b = qPremultiply(f.color2.rgba());
        for (int y = 0; y < img.height(); ++y) {
            auto *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x)
                row[x] = ((x / s + y / s) % 2) ? b : a;
        }
        break;
    }
    }
}

} // namespace

QImage renderLayerContent(const Layer &layer, const QSize &canvas)
{
    switch (layer.type) {
    case LayerType::Pixel: {
        if (layer.offset.isNull() && layer.image.size() == canvas
            && layer.image.format() == QImage::Format_ARGB32_Premultiplied)
            return layer.image;
        QImage out = blankLayerImage(canvas);
        if (!layer.image.isNull()) {
            QPainter p(&out);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(layer.offset, layer.image);
        }
        return out;
    }
    case LayerType::Text: {
        QImage out = blankLayerImage(canvas);
        QPainter p(&out);
        paintText(p, layer.text);
        return out;
    }
    case LayerType::Shape: {
        QImage out = blankLayerImage(canvas);
        QPainter p(&out);
        paintShape(p, layer.shape);
        return out;
    }
    case LayerType::Fill: {
        QImage out = blankLayerImage(canvas);
        paintFill(out, layer.fill);
        return out;
    }
    case LayerType::Adjustment:
    case LayerType::Group:
        break;
    }
    return {};
}

QRectF layerBounds(const Layer &layer, const QSize &canvas)
{
    switch (layer.type) {
    case LayerType::Pixel:
        return QRectF(layer.offset, layer.image.size());
    case LayerType::Text:
        return textBounds(layer.text);
    case LayerType::Shape: {
        const QPainterPath path = shapePath(layer.shape);
        const double m = layer.shape.stroke ? layer.shape.strokeWidth / 2 : 0;
        return path.boundingRect().adjusted(-m, -m, m, m);
    }
    case LayerType::Group: {
        QRectF r;
        for (const Layer &c : layer.children)
            r = r.united(layerBounds(c, canvas));
        return r;
    }
    case LayerType::Fill:
    case LayerType::Adjustment:
        return QRectF(QPointF(0, 0), canvas);
    }
    return {};
}

void translateLayer(Layer &layer, const QPoint &delta, bool withMask)
{
    if (delta.isNull())
        return;
    switch (layer.type) {
    case LayerType::Pixel:
        layer.offset += delta;
        break;
    case LayerType::Text:
        layer.text.pos += delta;
        break;
    case LayerType::Shape:
        layer.shape.rect.translate(delta);
        break;
    case LayerType::Group:
        for (Layer &c : layer.children)
            translateLayer(c, delta, withMask);
        break;
    case LayerType::Fill:
    case LayerType::Adjustment:
        break;
    }
    if (withMask && layer.hasMask()) {
        QImage moved(layer.mask.size(), QImage::Format_Grayscale8);
        moved.fill(255);
        QPainter p(&moved);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(delta, layer.mask);
        p.end();
        layer.mask = moved;
    }
}

void ensureCovers(Layer &layer, const QRect &area)
{
    if (layer.type != LayerType::Pixel)
        return;
    const QRect cur(layer.offset, layer.image.size());
    if (!layer.image.isNull() && cur.contains(area))
        return;
    const QRect target = layer.image.isNull() ? area : cur.united(area);
    QImage grown = blankLayerImage(target.size());
    if (!layer.image.isNull()) {
        QPainter p(&grown);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(cur.topLeft() - target.topLeft(), layer.image);
    }
    layer.image = grown;
    layer.offset = target.topLeft();
}

void rasterize(Layer &layer, const QSize &canvas)
{
    if (!layer.isVector())
        return;
    layer.image = renderLayerContent(layer, canvas);
    layer.offset = {};
    layer.type = LayerType::Pixel;
}

} // namespace mt::photo
