#include "tools/editor/TextRenderer.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace mt::editor::text {

namespace {

double easeOutBack(double t)
{
    const double c1 = 1.70158, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3) + c1 * std::pow(t - 1, 2);
}

double easeOutCubic(double t)
{
    return 1 - std::pow(1 - t, 3);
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

} // namespace

QFont font(const TextClip &clip, const QSize &frame)
{
    QFont f;
    if (!clip.font.isEmpty())
        f.setFamily(clip.font);
    f.setBold(clip.bold);
    f.setItalic(clip.italic);
    const double shortSide = std::min(frame.width(), frame.height());
    f.setPixelSize(std::max(1, int(std::lround(clip.size / 100.0 * shortSide))));
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QRectF bounds(const TextClip &clip, const QSize &frame)
{
    return layout(clip, frame).box;
}

bool isAnimatedAt(const TextClip &clip, double local)
{
    if (clip.animation == TextAnimation::None)
        return false;
    const double d = std::min(kAnimationDuration, clip.duration / 2);
    return local < d || local > clip.duration - d;
}

void paint(QPainter &p, const TextClip &clip, const QSize &frame, double local)
{
    if (clip.text.trimmed().isEmpty())
        return;
    const Layout l = layout(clip, frame);

    // Animation : opacité, échelle et décalage selon l'entrée / la sortie.
    double opacity = 1, scale = 1, dy = 0;
    if (clip.animation != TextAnimation::None) {
        const double d = std::min(kAnimationDuration, clip.duration / 2);
        const double in = d > 0 ? std::clamp(local / d, 0.0, 1.0) : 1;
        const double out = d > 0 ? std::clamp((clip.duration - local) / d, 0.0, 1.0) : 1;
        switch (clip.animation) {
        case TextAnimation::Fade:
            opacity = std::min(in, out);
            break;
        case TextAnimation::Pop:
            scale = in < 1 ? std::max(0.01, 0.4 + 0.6 * easeOutBack(in)) : 1;
            opacity = std::min(std::min(1.0, in * 2), out);
            break;
        case TextAnimation::Slide:
            dy = (1 - easeOutCubic(in)) * frame.height() * 0.06;
            opacity = std::min(in, out);
            break;
        case TextAnimation::None:
            break;
        }
    }
    if (opacity <= 0.001)
        return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setOpacity(p.opacity() * opacity);
    const QPointF center = l.box.center();
    p.translate(center.x(), center.y() + dy);
    p.scale(scale, scale);
    p.translate(-center.x(), -center.y());

    if (clip.background) {
        p.setPen(Qt::NoPen);
        p.setBrush(clip.backgroundColor);
        const double r = l.lineHeight * 0.22;
        p.drawRoundedRect(l.box, r, r);
    }

    QPainterPath path;
    double y = l.box.top() + l.padding + l.ascent;
    for (int i = 0; i < l.lines.size(); ++i) {
        const double x = center.x() - l.widths[i] / 2;
        path.addText(QPointF(x, y), l.font, l.lines[i]);
        y += l.lineHeight;
    }

    const double px = l.font.pixelSize();
    if (clip.shadow && !clip.background) {
        QColor sc(0, 0, 0, 110);
        const QPointF off(px * 0.045, px * 0.06);
        p.setPen(Qt::NoPen);
        p.setBrush(sc);
        p.drawPath(path.translated(off));
        if (clip.outline > 0) {
            p.setPen(QPen(sc, px * clip.outline / 100.0 * 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path.translated(off));
        }
    }
    if (clip.outline > 0) {
        p.setPen(QPen(clip.outlineColor, px * clip.outline / 100.0 * 2, Qt::SolidLine, Qt::RoundCap,
                      Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(clip.color);
    p.drawPath(path);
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

} // namespace mt::editor::text
