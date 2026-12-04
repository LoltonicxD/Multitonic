#include "tools/schema/Painter.h"

#include "tools/schema/Illustrations.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <cmath>

namespace mt::schema {

Style Style::darkStyle()
{
    Style s;
    s.dark = true;
    s.canvas = QColor(0x0F, 0x11, 0x18);
    s.gridMinor = QColor(255, 255, 255, 10);
    s.gridMajor = QColor(255, 255, 255, 24);
    s.deviceFill = QColor(0x1A, 0x1E, 0x2A);
    s.deviceFillAlt = QColor(0x1F, 0x24, 0x32);
    s.deviceBorder = QColor(0x34, 0x3A, 0x4C);
    s.text = QColor(0xE8, 0xEA, 0xF2);
    s.textMuted = QColor(0x8B, 0x91, 0xA6);
    s.selection = QColor(0x22, 0xD3, 0xEE);
    s.fixtureBody = QColor(0x2A, 0x2F, 0x3E);
    s.fixtureLine = QColor(0xD6, 0xDA, 0xE6);
    s.structure = QColor(0x9C, 0xA3, 0xB8);
    s.stageFill = QColor(255, 255, 255, 8);
    s.paper = QColor(0x15, 0x18, 0x22);
    return s;
}

Style Style::lightStyle()
{
    Style s;
    s.dark = false;
    s.canvas = QColor(0xFF, 0xFF, 0xFF);
    s.gridMinor = QColor(0, 0, 0, 12);
    s.gridMajor = QColor(0, 0, 0, 26);
    s.deviceFill = QColor(0xFF, 0xFF, 0xFF);
    s.deviceFillAlt = QColor(0xF4, 0xF6, 0xFA);
    s.deviceBorder = QColor(0xB8, 0xC0, 0xD0);
    s.text = QColor(0x15, 0x18, 0x22);
    s.textMuted = QColor(0x5F, 0x67, 0x7A);
    s.selection = QColor(0x0E, 0x9F, 0xC4);
    s.fixtureBody = QColor(0xFF, 0xFF, 0xFF);
    s.fixtureLine = QColor(0x1F, 0x24, 0x32);
    s.structure = QColor(0x4B, 0x55, 0x63);
    s.stageFill = QColor(0, 0, 0, 6);
    s.paper = QColor(0xFF, 0xFF, 0xFF);
    return s;
}

namespace {

QFont font(double px, bool bold = false, bool tight = false)
{
    QFont f;
    f.setPixelSize(qMax(1, int(std::round(px))));
    f.setBold(bold);
    if (tight)
        f.setLetterSpacing(QFont::PercentageSpacing, 104);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

QColor withAlpha(QColor c, int a)
{
    c.setAlpha(a);
    return c;
}

QString elided(const QString &text, const QFont &f, double width)
{
    return QFontMetricsF(f).elidedText(text, Qt::ElideRight, width);
}

void drawPin(QPainter &p, const QPointF &c, const Port &port, bool used, bool hover, bool candidate,
             const Style &s)
{
    const QColor col = signalInfo(port.signal).color;
    const double r = hover ? 6.0 : candidate ? 5.5 : 4.5;
    if (candidate || hover) {
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(col, 70));
        p.drawEllipse(c, r + 5, r + 5);
    }
    p.setPen(QPen(col, 1.8));
    p.setBrush(used ? QBrush(col) : QBrush(s.deviceFill));
    if (port.dir == Dir::Bidir) {
        QPolygonF diamond;
        diamond << c + QPointF(0, -r - 0.5) << c + QPointF(r + 0.5, 0) << c + QPointF(0, r + 0.5)
                << c + QPointF(-r - 0.5, 0);
        p.drawPolygon(diamond);
    } else {
        p.drawEllipse(c, r, r);
    }
}

// Appareil en vue photos : carte avec la photo (ou l'illustration), le nom et le modèle.
void drawPictureDevice(QPainter &p, const Element &e, const Template &t, const Style &s, const DeviceState &state)
{
    const QSizeF size = geom::deviceSize(e);
    const QRectF r(QPointF(0, 0), size);
    const QColor accent = e.color.isValid() ? e.color : t.color;
    const double radius = 10;

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setPen(Qt::NoPen);
    for (int i = 3; i >= 1; --i) {
        p.setBrush(QColor(0, 0, 0, s.dark ? 26 : 10));
        p.drawRoundedRect(r.translated(0, 2 + i).adjusted(-i, -i + 2, i, i), radius + i, radius + i);
    }
    QPainterPath body;
    body.addRoundedRect(r, radius, radius);
    p.setBrush(s.deviceFill);
    p.drawPath(body);

    // Zone image : fond doux légèrement teinté par la couleur d'accent.
    const QRectF imageArea(0, 0, size.width(), geom::kPictureImageH);
    p.save();
    p.setClipPath(body);
    QLinearGradient bg(0, 0, 0, imageArea.height());
    const QColor top = s.dark ? QColor(0x2A, 0x30, 0x40) : QColor(0xEE, 0xF1, 0xF6);
    const QColor bottom = s.dark ? QColor(0x1F, 0x24, 0x32) : QColor(0xE2, 0xE7, 0xEF);
    bg.setColorAt(0, top);
    bg.setColorAt(1, bottom);
    p.setBrush(bg);
    p.drawRect(imageArea);
    p.setBrush(withAlpha(accent, s.dark ? 30 : 22));
    p.drawRect(imageArea);
    const QImage photo = photoImage(e.photo);
    if (!photo.isNull()) {
        // Photo personnalisée : remplit la zone en conservant ses proportions.
        const QSizeF img = photo.size();
        const double k = std::max(imageArea.width() / img.width(), imageArea.height() / img.height());
        const QSizeF fit = img * k;
        p.drawImage(QRectF(imageArea.center() - QPointF(fit.width() / 2, fit.height() / 2), fit), photo);
    } else {
        drawIllustration(p, t, imageArea.adjusted(10, 8, -10, -6));
    }
    // Bande d'accent sous l'image.
    p.setBrush(accent);
    p.drawRect(QRectF(0, imageArea.bottom(), size.width(), 3));
    p.restore();

    // Nom et modèle.
    const QFont fLabel = font(13, true, true);
    const QFont fModel = font(10);
    const double tx = 10, tw = size.width() - 20;
    p.setPen(s.text);
    p.setFont(fLabel);
    p.drawText(QRectF(tx, imageArea.bottom() + 6, tw, 18), Qt::AlignHCenter | Qt::AlignVCenter,
               elided(e.label.isEmpty() ? t.shortName : e.label, fLabel, tw));
    p.setPen(s.textMuted);
    p.setFont(fModel);
    p.drawText(QRectF(tx, imageArea.bottom() + 24, tw, 14), Qt::AlignHCenter | Qt::AlignVCenter,
               elided(t.maker.isEmpty() ? t.name : t.maker + QStringLiteral(" · ") + t.name, fModel, tw));

    p.setBrush(Qt::NoBrush);
    if (state.selected) {
        p.setPen(QPen(withAlpha(s.selection, 80), 6));
        p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
        p.setPen(QPen(s.selection, 2));
    } else if (state.connecting) {
        p.setPen(QPen(withAlpha(s.selection, 160), 1.5, Qt::DashLine));
    } else {
        p.setPen(QPen(s.deviceBorder, 1));
    }
    p.drawRoundedRect(r, radius, radius);
    p.restore();
}

} // namespace

// ---------------------------------------------------------------------------
// Appareils
// ---------------------------------------------------------------------------

void drawDevice(QPainter &p, const Element &e, const Style &s, const DeviceState &state)
{
    const Template *t = e.tmpl();
    if (!t)
        return;
    if (!e.detailed) {
        drawPictureDevice(p, e, *t, s, state);
        return;
    }
    const QSizeF size = geom::deviceSize(e);
    const QRectF r(QPointF(0, 0), size);
    const QColor accent = e.color.isValid() ? e.color : t->color;
    const double radius = 9;

    p.save();
    p.setRenderHint(QPainter::Antialiasing);

    // Ombre portée douce.
    p.setPen(Qt::NoPen);
    for (int i = 3; i >= 1; --i) {
        p.setBrush(QColor(0, 0, 0, s.dark ? 26 : 10));
        p.drawRoundedRect(r.translated(0, 2 + i).adjusted(-i, -i + 2, i, i), radius + i, radius + i);
    }

    QPainterPath body;
    body.addRoundedRect(r, radius, radius);
    p.setBrush(s.deviceFill);
    p.drawPath(body);

    // Rangées alternées sous l'en-tête.
    const auto ports = e.ports();
    int rows = 0;
    for (const auto &port : ports)
        rows = qMax(rows, port.row + 1);
    p.save();
    p.setClipPath(body);
    for (int i = 1; i < rows; i += 2) {
        p.setBrush(s.deviceFillAlt);
        p.drawRect(QRectF(0, geom::kHeader + i * geom::kRow, size.width(), geom::kRow));
    }
    // En-tête dégradé.
    QLinearGradient g(0, 0, size.width(), geom::kHeader);
    g.setColorAt(0, accent);
    g.setColorAt(1, accent.darker(135));
    p.setBrush(g);
    p.drawRect(QRectF(0, 0, size.width(), geom::kHeader));
    // Reflet.
    QLinearGradient gl(0, 0, 0, geom::kHeader);
    gl.setColorAt(0, QColor(255, 255, 255, 46));
    gl.setColorAt(1, QColor(255, 255, 255, 0));
    p.setBrush(gl);
    p.drawRect(QRectF(0, 0, size.width(), geom::kHeader / 2));
    p.restore();

    // Textes de l'en-tête.
    const QFont fLabel = font(13.5, true, true);
    const QFont fModel = font(10.5);
    p.setPen(QColor(255, 255, 255));
    p.setFont(fLabel);
    p.drawText(QRectF(12, 6, size.width() - 24, 18), Qt::AlignLeft | Qt::AlignVCenter,
               elided(e.label.isEmpty() ? t->shortName : e.label, fLabel, size.width() - 24));
    p.setPen(QColor(255, 255, 255, 205));
    p.setFont(fModel);
    p.drawText(QRectF(12, 24, size.width() - 24, 15), Qt::AlignLeft | Qt::AlignVCenter,
               elided(t->maker + QStringLiteral(" · ") + t->name, fModel, size.width() - 24));

    // Ports.
    const QFont fPort = font(10.5);
    p.setFont(fPort);
    const double half = size.width() / 2 - 14;
    for (const auto &port : ports) {
        const QPointF c = geom::portLocalPos(e, port);
        const bool left = port.side == Side::Left;
        const bool hover = state.hoverPort == port.id;
        const bool candidate = state.candidatePorts.contains(port.id);
        const bool dim = state.connecting && !candidate && !hover;
        p.setPen(dim ? withAlpha(s.textMuted, 110) : (hover ? s.text : s.textMuted));
        const QRectF tr = left ? QRectF(12, c.y() - 8, half, 16) : QRectF(size.width() - 12 - half, c.y() - 8, half, 16);
        p.drawText(tr, (left ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, elided(port.label, fPort, half));
        p.setOpacity(dim ? 0.35 : 1.0);
        drawPin(p, c, port, state.usedPorts.contains(port.id), hover, candidate, s);
        p.setOpacity(1.0);
    }

    // Contour.
    p.setBrush(Qt::NoBrush);
    if (state.selected) {
        p.setPen(QPen(withAlpha(s.selection, 80), 6));
        p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), radius + 1, radius + 1);
        p.setPen(QPen(s.selection, 2));
    } else {
        p.setPen(QPen(s.deviceBorder, 1));
    }
    p.drawRoundedRect(r, radius, radius);
    p.restore();
}

// ---------------------------------------------------------------------------
// Symboles (vue de dessus, faisceau vers le haut)
// ---------------------------------------------------------------------------

void drawSymbol(QPainter &p, Symbol symbol, const QRectF &r, const QColor &body, const QColor &line,
                const QColor &lens)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double lw = qMax(1.2, r.width() / 26.0);
    QPen pen(line, lw);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(body);
    const double w = r.width(), h = r.height();
    const QPointF c = r.center();

    auto lensBrush = [&] { return QBrush(lens.isValid() ? lens : QColor(255, 255, 255, 40)); };

    switch (symbol) {
    case Symbol::PC:
    case Symbol::Fresnel: {
        const QRectF bodyR(r.left() + w * 0.08, r.top() + h * 0.28, w * 0.84, h * 0.72);
        p.drawRoundedRect(bodyR, w * 0.12, w * 0.12);
        const QRectF lensR(r.left(), r.top() + h * 0.12, w, h * 0.22);
        p.setBrush(lensBrush());
        p.drawRoundedRect(lensR, h * 0.06, h * 0.06);
        if (symbol == Symbol::Fresnel) {
            for (int i = 1; i <= 3; ++i) {
                const double x = lensR.left() + lensR.width() * i / 4.0;
                p.drawLine(QPointF(x, lensR.top() + 2), QPointF(x, lensR.bottom() - 2));
            }
        } else {
            QPainterPath arc;
            arc.moveTo(lensR.left() + w * 0.12, lensR.top());
            arc.quadTo(QPointF(c.x(), r.top() - h * 0.04), QPointF(lensR.right() - w * 0.12, lensR.top()));
            p.setBrush(Qt::NoBrush);
            p.drawPath(arc);
        }
        // Lyre (étrier).
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(r.left() - w * 0.06, bodyR.top() + bodyR.height() * 0.35),
                   QPointF(r.right() + w * 0.06, bodyR.top() + bodyR.height() * 0.35));
        break;
    }
    case Symbol::Profile: {
        // Corps arrière, barillet, lentille et couteaux.
        const QRectF back(r.left(), r.top() + h * 0.52, w, h * 0.48);
        p.drawRoundedRect(back, w * 0.2, w * 0.2);
        QPolygonF barrel;
        barrel << QPointF(r.left() + w * 0.16, back.top()) << QPointF(r.left() + w * 0.24, r.top() + h * 0.1)
               << QPointF(r.right() - w * 0.24, r.top() + h * 0.1) << QPointF(r.right() - w * 0.16, back.top());
        p.drawPolygon(barrel);
        p.setBrush(lensBrush());
        p.drawRoundedRect(QRectF(r.left() + w * 0.18, r.top(), w * 0.64, h * 0.12), 2, 2);
        p.setBrush(Qt::NoBrush);
        for (double k : {0.56, 0.66}) {
            p.drawLine(QPointF(r.left() - w * 0.16, r.top() + h * k), QPointF(r.left(), r.top() + h * k));
            p.drawLine(QPointF(r.right(), r.top() + h * k), QPointF(r.right() + w * 0.16, r.top() + h * k));
        }
        break;
    }
    case Symbol::Par: {
        QPainterPath can;
        can.moveTo(r.left() + w * 0.14, r.bottom());
        can.lineTo(r.left(), r.top() + h * 0.18);
        can.lineTo(r.right(), r.top() + h * 0.18);
        can.lineTo(r.right() - w * 0.14, r.bottom());
        can.closeSubpath();
        p.drawPath(can);
        p.setBrush(lensBrush());
        p.drawEllipse(QRectF(r.left(), r.top(), w, h * 0.32));
        break;
    }
    case Symbol::ParLed: {
        p.drawRoundedRect(r, w * 0.22, w * 0.22);
        const QRectF lr = r.adjusted(w * 0.14, h * 0.14, -w * 0.14, -h * 0.14);
        p.setBrush(lensBrush());
        p.drawEllipse(lr);
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(line, 150));
        for (int i = 0; i < 6; ++i) {
            const double a = i * M_PI / 3;
            p.drawEllipse(c + QPointF(std::cos(a), std::sin(a)) * lr.width() * 0.26, w * 0.05, w * 0.05);
        }
        p.drawEllipse(c, w * 0.05, w * 0.05);
        // Repère de direction.
        p.setPen(pen);
        p.drawLine(QPointF(c.x(), r.top() - h * 0.12), QPointF(c.x(), r.top() + h * 0.08));
        break;
    }
    case Symbol::MovingSpot:
    case Symbol::MovingWash:
    case Symbol::MovingBeam: {
        // Base ronde, lyre et tête.
        p.drawEllipse(r);
        p.setBrush(Qt::NoBrush);
        const QRectF yoke = r.adjusted(w * 0.16, h * 0.16, -w * 0.16, -h * 0.16);
        p.drawArc(yoke, 200 * 16, 140 * 16);
        p.setBrush(body.lighter(115));
        const QRectF head(c.x() - w * 0.24, c.y() - h * 0.34, w * 0.48, h * 0.5);
        p.drawRoundedRect(head, w * 0.1, w * 0.1);
        p.setBrush(lensBrush());
        const double lr = symbol == Symbol::MovingBeam ? w * 0.09 : symbol == Symbol::MovingWash ? w * 0.18 : w * 0.14;
        p.drawEllipse(QPointF(c.x(), head.top() + h * 0.17), lr, lr);
        p.setPen(line);
        QFont f = font(h * 0.22, true);
        p.setFont(f);
        const QString letter = symbol == Symbol::MovingSpot ? QStringLiteral("S")
                               : symbol == Symbol::MovingWash ? QStringLiteral("W") : QStringLiteral("B");
        p.drawText(QRectF(c.x() - w * 0.25, c.y() + h * 0.12, w * 0.5, h * 0.3), Qt::AlignCenter, letter);
        break;
    }
    case Symbol::LedBar:
    case Symbol::Sunstrip: {
        p.drawRoundedRect(r, h * 0.3, h * 0.3);
        const int n = symbol == Symbol::Sunstrip ? 10 : 8;
        p.setBrush(lensBrush());
        const double step = (w - h * 0.4) / n;
        for (int i = 0; i < n; ++i) {
            const QPointF pc(r.left() + h * 0.2 + step * (i + 0.5), c.y());
            p.drawEllipse(pc, qMin(step, h) * 0.3, qMin(step, h) * 0.3);
        }
        break;
    }
    case Symbol::Strobe: {
        p.drawRoundedRect(r, 3, 3);
        p.setBrush(lensBrush());
        p.drawRoundedRect(r.adjusted(w * 0.1, h * 0.18, -w * 0.1, -h * 0.18), 2, 2);
        QPolygonF bolt;
        bolt << QPointF(c.x() + w * 0.06, r.top() + h * 0.12) << QPointF(c.x() - w * 0.1, c.y() + h * 0.04)
             << QPointF(c.x() + w * 0.02, c.y() + h * 0.04) << QPointF(c.x() - w * 0.06, r.bottom() - h * 0.12)
             << QPointF(c.x() + w * 0.12, c.y() - h * 0.06) << QPointF(c.x(), c.y() - h * 0.06);
        p.setBrush(line);
        p.drawPolygon(bolt);
        break;
    }
    case Symbol::Blinder2:
    case Symbol::Blinder4: {
        p.drawRoundedRect(r, 3, 3);
        p.setBrush(lensBrush());
        const int cols = 2, rowsN = symbol == Symbol::Blinder4 ? 2 : 1;
        const double cw = w / cols, ch = h / rowsN;
        for (int i = 0; i < cols; ++i)
            for (int j = 0; j < rowsN; ++j) {
                const QRectF cell(r.left() + i * cw, r.top() + j * ch, cw, ch);
                const double d = qMin(cw, ch) * 0.34;
                p.drawEllipse(cell.center(), d, d);
            }
        break;
    }
    case Symbol::Cyclo: {
        p.drawRoundedRect(QRectF(r.left(), r.top() + h * 0.3, w, h * 0.7), 3, 3);
        QPainterPath refl;
        refl.moveTo(r.left(), r.top() + h * 0.3);
        refl.quadTo(QPointF(r.left() + w * 0.1, r.top()), QPointF(r.right(), r.top() + h * 0.05));
        refl.lineTo(r.right(), r.top() + h * 0.3);
        refl.closeSubpath();
        p.setBrush(lensBrush());
        p.drawPath(refl);
        break;
    }
    case Symbol::FollowSpot: {
        const QRectF tube(r.left() + w * 0.12, r.top() + h * 0.08, w * 0.76, h * 0.7);
        p.drawRoundedRect(tube, w * 0.15, w * 0.15);
        p.setBrush(lensBrush());
        p.drawRoundedRect(QRectF(r.left() + w * 0.06, r.top(), w * 0.88, h * 0.1), 2, 2);
        p.setBrush(body);
        p.drawEllipse(QRectF(c.x() - w * 0.3, r.bottom() - w * 0.6, w * 0.6, w * 0.6)); // opérateur
        break;
    }
    case Symbol::LedPanel: {
        p.drawRoundedRect(r, 3, 3);
        p.setBrush(lensBrush());
        const QRectF in = r.adjusted(w * 0.06, h * 0.14, -w * 0.06, -h * 0.14);
        p.drawRect(in);
        p.setPen(QPen(withAlpha(line, 90), lw * 0.6));
        for (int i = 1; i < 6; ++i)
            p.drawLine(QPointF(in.left() + in.width() * i / 6, in.top()), QPointF(in.left() + in.width() * i / 6, in.bottom()));
        break;
    }
    case Symbol::Fog:
    case Symbol::Hazer: {
        p.drawRoundedRect(QRectF(r.left(), r.top() + h * 0.25, w * 0.7, h * 0.75), 3, 3);
        p.setBrush(Qt::NoBrush);
        if (symbol == Symbol::Fog) {
            for (int i = 0; i < 3; ++i)
                p.drawEllipse(QPointF(r.left() + w * (0.74 + i * 0.09), r.top() + h * (0.42 - i * 0.12)), w * 0.08,
                              w * 0.08);
        } else {
            for (int i = 0; i < 3; ++i) {
                QPainterPath wave;
                const double y = r.top() + h * (0.35 + i * 0.22);
                wave.moveTo(r.left() + w * 0.74, y);
                wave.cubicTo(r.left() + w * 0.82, y - h * 0.12, r.left() + w * 0.9, y + h * 0.12, r.right(), y);
                p.drawPath(wave);
            }
        }
        p.setPen(line);
        p.setFont(font(h * 0.34, true));
        p.drawText(QRectF(r.left(), r.top() + h * 0.25, w * 0.7, h * 0.75), Qt::AlignCenter,
                   symbol == Symbol::Fog ? QStringLiteral("F") : QStringLiteral("H"));
        break;
    }
    default:
        p.drawRoundedRect(r, 3, 3);
        break;
    }
    p.restore();
}

// ---------------------------------------------------------------------------
// Projecteurs
// ---------------------------------------------------------------------------

void drawFixture(QPainter &p, const Element &e, const Style &s, bool selected)
{
    const Template *t = e.tmpl();
    if (!t)
        return;
    const QSizeF sz = geom::symbolSize(e);
    const QRectF r(-sz.width() / 2, -sz.height() / 2, sz.width(), sz.height());
    p.save();
    p.setRenderHint(QPainter::Antialiasing);

    // Faisceau indicatif.
    p.save();
    p.rotate(e.rotation);
    if (selected) {
        p.setPen(QPen(withAlpha(s.selection, 90), 6));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(-5, -5, 5, 5), 6, 6);
    }
    const QColor lens = e.color.isValid() ? e.color : QColor();
    drawSymbol(p, t->symbol, r, s.fixtureBody, selected ? s.selection : s.fixtureLine, lens);
    p.restore();

    // Étiquettes (toujours droites), placées derrière le projecteur.
    const double rad = qDegreesToRadians(e.rotation);
    const QPointF back(-std::sin(rad), std::cos(rad)); // opposé au faisceau (vers le bas à 0°)
    const double dist = sz.height() / 2 + 14;
    const QPointF cc = back * dist;
    if (e.channel > 0) {
        const QString num = QString::number(e.channel);
        const QFont f = font(11, true);
        const double d = qMax(20.0, QFontMetricsF(f).horizontalAdvance(num) + 10);
        p.setPen(QPen(t->color.darker(s.dark ? 100 : 130), 1.6));
        p.setBrush(s.dark ? s.canvas : QColor(255, 255, 255));
        p.drawRoundedRect(QRectF(cc.x() - d / 2, cc.y() - 10, d, 20), 10, 10);
        p.setPen(s.text);
        p.setFont(f);
        p.drawText(QRectF(cc.x() - d / 2, cc.y() - 10, d, 20), Qt::AlignCenter, num);
    }
    QStringList info;
    if (s.showGels && !e.gel.isEmpty())
        info << e.gel;
    if (s.showAddresses && e.address > 0)
        info << QStringLiteral("%1.%2").arg(e.universe).arg(e.address, 3, 10, QLatin1Char('0'));
    if (!info.isEmpty()) {
        // Sous le numéro, ou à côté quand le projecteur est couché.
        const QPointF ic = cc + QPointF(back.x() * 58, back.y() * 22);
        p.setFont(font(9.5));
        p.setPen(s.textMuted);
        p.drawText(QRectF(ic.x() - 45, ic.y() - 8, 90, 16), Qt::AlignCenter, info.join(QStringLiteral(" · ")));
    }
    p.restore();
}

// ---------------------------------------------------------------------------
// Structures
// ---------------------------------------------------------------------------

void drawStructure(QPainter &p, const Element &e, const Style &s, bool selected)
{
    const Template *t = e.tmpl();
    if (!t)
        return;
    const QSizeF sz = geom::symbolSize(e);
    const QRectF r(-sz.width() / 2, -sz.height() / 2, sz.width(), sz.height());
    const QColor line = selected ? s.selection : s.structure;
    const double m = kPixelsPerMeter;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.rotate(e.rotation);

    switch (t->symbol) {
    case Symbol::Pipe: {
        p.setPen(QPen(line, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(r.left(), 0), QPointF(r.right(), 0));
        p.setPen(QPen(line, 2));
        p.drawLine(QPointF(r.left(), -6), QPointF(r.left(), 6));
        p.drawLine(QPointF(r.right(), -6), QPointF(r.right(), 6));
        break;
    }
    case Symbol::Truss: {
        p.setPen(QPen(line, 2));
        p.setBrush(withAlpha(line, 22));
        p.drawRect(r);
        p.setPen(QPen(line, 1.2));
        const int n = qMax(2, int(r.width() / 18));
        QPolygonF zig;
        for (int i = 0; i <= n; ++i)
            zig << QPointF(r.left() + r.width() * i / n, (i % 2) ? r.bottom() : r.top());
        p.drawPolyline(zig);
        break;
    }
    case Symbol::Tower: {
        p.setPen(QPen(line, 2));
        p.setBrush(withAlpha(line, 30));
        p.drawRect(r);
        p.drawLine(r.topLeft(), r.bottomRight());
        p.drawLine(r.topRight(), r.bottomLeft());
        break;
    }
    case Symbol::Screen: {
        p.setPen(QPen(line, 1.5));
        p.setBrush(withAlpha(line, 40));
        p.drawRect(r);
        p.setPen(QPen(withAlpha(line, 140), 1));
        for (double x = r.left() + 8; x < r.right(); x += 8)
            p.drawLine(QPointF(x, r.top()), QPointF(x - 6, r.bottom()));
        break;
    }
    case Symbol::Stage: {
        p.setPen(QPen(line, 2.2));
        p.setBrush(s.stageFill);
        p.drawRect(r);
        // Axe central (« ligne de milieu »).
        p.setPen(QPen(withAlpha(line, 120), 1, Qt::DashDotLine));
        p.drawLine(QPointF(0, r.top()), QPointF(0, r.bottom()));
        // Graduations en mètres le long du nez de scène.
        p.setPen(QPen(withAlpha(line, 170), 1));
        p.setFont(font(9));
        for (int i = 0; i * m <= r.width() / 2 + 0.1; ++i) {
            for (int sign : {-1, 1}) {
                if (i == 0 && sign < 0)
                    continue;
                const double x = sign * i * m;
                p.drawLine(QPointF(x, r.bottom()), QPointF(x, r.bottom() + (i % 5 == 0 ? 9 : 5)));
                if (i > 0 && i % 2 == 0)
                    p.drawText(QRectF(x - 15, r.bottom() + 9, 30, 12), Qt::AlignCenter, QString::number(i));
            }
        }
        p.setPen(withAlpha(line, 200));
        p.setFont(font(12, true, true));
        p.drawText(QRectF(r.left(), r.top() - 22, r.width(), 18), Qt::AlignCenter, QObject::tr("LOINTAIN"));
        p.drawText(QRectF(r.left(), r.bottom() - 24, r.width(), 18), Qt::AlignCenter, QObject::tr("FACE"));
        p.save();
        p.translate(r.left() + 14, 0);
        p.rotate(-90);
        p.drawText(QRectF(-60, -9, 120, 18), Qt::AlignCenter, QObject::tr("JARDIN"));
        p.restore();
        p.save();
        p.translate(r.right() - 14, 0);
        p.rotate(90);
        p.drawText(QRectF(-60, -9, 120, 18), Qt::AlignCenter, QObject::tr("COUR"));
        p.restore();
        p.setPen(withAlpha(line, 150));
        p.setFont(font(10));
        p.drawText(QRectF(r.left(), r.top() + 6, r.width(), 14), Qt::AlignCenter,
                   QStringLiteral("%1 × %2 m").arg(e.lengthM).arg(e.depthM));
        break;
    }
    case Symbol::Audience: {
        p.setPen(QPen(withAlpha(line, 140), 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 14, 14);
        p.setPen(QPen(withAlpha(line, 70), 1));
        for (double y = r.top() + 18; y < r.bottom() - 6; y += 16) {
            QPainterPath arc;
            arc.moveTo(r.left() + 20, y);
            arc.quadTo(QPointF(0, y + 10), QPointF(r.right() - 20, y));
            p.drawPath(arc);
        }
        p.setPen(withAlpha(line, 200));
        p.setFont(font(13, true, true));
        p.drawText(r, Qt::AlignCenter, QObject::tr("PUBLIC"));
        break;
    }
    default:
        break;
    }
    p.restore();

    // Nom des perches et ponts, à gauche (jardin).
    if (t->symbol == Symbol::Pipe || t->symbol == Symbol::Truss || t->symbol == Symbol::Screen) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.rotate(e.rotation);
        const QFont f = font(11.5, true);
        p.setFont(f);
        const QString text = e.label;
        const double tw = QFontMetricsF(f).horizontalAdvance(text) + 16;
        const QRectF tag(r.left() - tw - 10, -10, tw, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(line, s.dark ? 50 : 30));
        p.drawRoundedRect(tag, 10, 10);
        p.setPen(s.text);
        p.drawText(tag, Qt::AlignCenter, text);
        // Longueur à droite.
        p.setFont(font(9.5));
        p.setPen(s.textMuted);
        p.drawText(QRectF(r.right() + 8, -8, 60, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("%1 m").arg(e.lengthM));
        p.restore();
    } else if (t->symbol == Symbol::Tower) {
        p.save();
        p.setFont(font(10, true));
        p.setPen(s.textMuted);
        p.drawText(QRectF(-60, r.bottom() + 4, 120, 14), Qt::AlignCenter, e.label);
        p.restore();
    }
}

// ---------------------------------------------------------------------------
// Câbles
// ---------------------------------------------------------------------------

void drawCable(QPainter &p, const QPainterPath &path, const QColor &color, Qt::PenStyle style, bool selected,
               bool hovered, const QString &label, const Style &s, bool arrow, double width)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    if (selected || hovered) {
        p.setPen(QPen(withAlpha(selected ? s.selection : color, selected ? 110 : 70), width + 6, Qt::SolidLine,
                      Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    // Liseré sous le câble pour qu'il se détache des croisements.
    p.setPen(QPen(s.canvas, width + 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(path);
    QPen pen(color, width, style, Qt::RoundCap, Qt::RoundJoin);
    if (style == Qt::DashLine)
        pen.setDashPattern({4, 2.5});
    else if (style == Qt::DotLine)
        pen.setDashPattern({0.5, 2.2});
    p.setPen(pen);
    p.drawPath(path);

    if (arrow && path.length() > 30) {
        const double len = path.length();
        const double pct = path.percentAtLength(len - 9);
        const QPointF tip = path.pointAtPercent(path.percentAtLength(len - 5));
        const double angle = -path.angleAtPercent(pct);
        p.save();
        p.translate(tip);
        p.rotate(angle);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPolygonF tri;
        tri << QPointF(3, 0) << QPointF(-5, -4.2) << QPointF(-5, 4.2);
        p.drawPolygon(tri);
        p.restore();
    }

    if (s.showCableLabels && !label.isEmpty()) {
        const QPointF mid = path.pointAtPercent(0.5);
        const QFont f = font(10, true);
        p.setFont(f);
        const double tw = QFontMetricsF(f).horizontalAdvance(label) + 14;
        const QRectF pill(mid.x() - tw / 2, mid.y() - 9, tw, 18);
        p.setPen(QPen(color, 1.2));
        p.setBrush(s.dark ? s.deviceFill : QColor(255, 255, 255));
        p.drawRoundedRect(pill, 9, 9);
        p.setPen(s.text);
        p.drawText(pill, Qt::AlignCenter, label);
    }
    p.restore();
}

// ---------------------------------------------------------------------------
// Annotations
// ---------------------------------------------------------------------------

namespace {

constexpr double kLegendRow = 24;

QStringList titleBlockRows()
{
    return {QObject::tr("Lieu"), QObject::tr("Date"), QObject::tr("Auteur"), QObject::tr("Révision")};
}

} // namespace

QSizeF noteSize(const Note &n, const Document &doc)
{
    switch (n.kind) {
    case NoteKind::Legend: {
        const int rows = qMax(1, int(doc.legend().size()));
        const double footer = doc.mode == Mode::Lighting ? 26 : 0;
        return {qMax(200.0, n.rect.width()), 42 + rows * kLegendRow + footer + 10};
    }
    case NoteKind::TitleBlock:
        return {qMax(260.0, n.rect.width()), 60 + titleBlockRows().size() * 20.0 + 26};
    case NoteKind::Text: {
        const QFont f = font(n.fontSize, true);
        const QFontMetricsF fm(f);
        double w = 20;
        const QStringList lines = n.text.split(QLatin1Char('\n'));
        for (const auto &l : lines)
            w = qMax(w, fm.horizontalAdvance(l) + 4);
        return {w, fm.lineSpacing() * lines.size() + 4};
    }
    default:
        return n.rect.size().expandedTo(QSizeF(60, 40));
    }
}

void drawNote(QPainter &p, const Note &n, const Document &doc, const Style &s, bool selected)
{
    const QSizeF size = noteSize(n, doc);
    const QRectF r(QPointF(0, 0), size);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = n.color.isValid() ? n.color : s.selection;

    switch (n.kind) {
    case NoteKind::Text: {
        p.setFont(font(n.fontSize, true));
        p.setPen(n.color.isValid() ? n.color : s.text);
        p.drawText(r.adjusted(2, 2, 0, 0), Qt::AlignLeft | Qt::AlignTop, n.text);
        if (selected) {
            p.setPen(QPen(s.selection, 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
        }
        break;
    }
    case NoteKind::Zone: {
        p.setPen(QPen(withAlpha(accent, selected ? 255 : 170), selected ? 2 : 1.4, Qt::DashLine));
        p.setBrush(withAlpha(accent, s.dark ? 14 : 10));
        p.drawRoundedRect(r, 16, 16);
        const QFont f = font(13, true, true);
        p.setFont(f);
        const double tw = QFontMetricsF(f).horizontalAdvance(n.text) + 24;
        const QRectF tab(18, -13, tw, 26);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(tab, 13, 13);
        p.setPen(QColor(255, 255, 255));
        p.drawText(tab, Qt::AlignCenter, n.text);
        break;
    }
    case NoteKind::Legend: {
        p.setPen(QPen(selected ? s.selection : s.deviceBorder, selected ? 2 : 1));
        p.setBrush(s.paper);
        p.drawRoundedRect(r, 10, 10);
        p.setPen(s.text);
        p.setFont(font(13, true, true));
        p.drawText(QRectF(16, 10, r.width() - 32, 22), Qt::AlignLeft | Qt::AlignVCenter,
                   (n.text.isEmpty() ? QObject::tr("Légende") : n.text).toUpper());
        p.setPen(QPen(s.deviceBorder, 1));
        p.drawLine(QPointF(16, 36), QPointF(r.width() - 16, 36));
        const auto rows = doc.legend();
        double y = 42;
        const QFont fRow = font(11);
        const QFont fCount = font(11, true);
        if (rows.isEmpty()) {
            p.setPen(s.textMuted);
            p.setFont(fRow);
            p.drawText(QRectF(16, y, r.width() - 32, kLegendRow), Qt::AlignLeft | Qt::AlignVCenter,
                       doc.mode == Mode::Lighting ? QObject::tr("Aucun projecteur") : QObject::tr("Aucun câble"));
        }
        for (const auto &row : rows) {
            const QRectF sample(16, y + 3, 34, kLegendRow - 6);
            if (doc.mode == Mode::Lighting) {
                const Template *t = Library::find(row.templateId);
                const QSizeF ss = geom::symbolSize(Element{QString(), row.templateId});
                const double k = qMin(sample.width() / ss.width(), sample.height() / ss.height());
                const QSizeF fit = ss * k;
                drawSymbol(p, t->symbol, QRectF(sample.center() - QPointF(fit.width() / 2, fit.height() / 2), fit),
                           s.fixtureBody, s.fixtureLine, QColor());
            } else if (row.color.isValid()) {
                p.setPen(QPen(row.color, 4, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(sample.left(), sample.center().y()), QPointF(sample.right(), sample.center().y()));
            } else {
                const auto &info = signalInfo(row.signal);
                QPen pen(info.color, 2.4, info.style, Qt::RoundCap);
                if (info.style == Qt::DashLine)
                    pen.setDashPattern({4, 2.5});
                else if (info.style == Qt::DotLine)
                    pen.setDashPattern({0.5, 2.2});
                p.setPen(pen);
                p.drawLine(QPointF(sample.left(), sample.center().y()), QPointF(sample.right(), sample.center().y()));
            }
            p.setFont(fRow);
            p.setPen(s.text);
            const QString count = doc.mode == Mode::Lighting
                                      ? QStringLiteral("× %1  ·  %2 W").arg(row.count).arg(row.power)
                                      : QStringLiteral("× %1").arg(row.count);
            const double cw = QFontMetricsF(fCount).horizontalAdvance(count) + 4;
            p.drawText(QRectF(60, y, r.width() - 76 - cw, kLegendRow), Qt::AlignLeft | Qt::AlignVCenter,
                       elided(row.label, fRow, r.width() - 80 - cw));
            p.setFont(fCount);
            p.setPen(s.textMuted);
            p.drawText(QRectF(r.width() - 16 - cw, y, cw, kLegendRow), Qt::AlignRight | Qt::AlignVCenter, count);
            y += kLegendRow;
        }
        if (doc.mode == Mode::Lighting) {
            y = qMax(y, 42 + kLegendRow);
            p.setPen(QPen(s.deviceBorder, 1));
            p.drawLine(QPointF(16, y + 4), QPointF(r.width() - 16, y + 4));
            p.setPen(s.text);
            p.setFont(fCount);
            p.drawText(QRectF(16, y + 6, r.width() - 32, 22), Qt::AlignLeft | Qt::AlignVCenter,
                       QObject::tr("Total : %n projecteur(s)", nullptr, doc.fixtureCount()));
            p.drawText(QRectF(16, y + 6, r.width() - 32, 22), Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1 kW").arg(doc.totalPower() / 1000.0, 0, 'f', 1));
        }
        break;
    }
    case NoteKind::TitleBlock: {
        p.setPen(QPen(selected ? s.selection : s.text, selected ? 2 : 1.4));
        p.setBrush(s.paper);
        p.drawRect(r);
        // Bandeau de titre.
        QLinearGradient g(0, 0, r.width(), 0);
        g.setColorAt(0, QColor(0x8B, 0x5C, 0xF6));
        g.setColorAt(1, QColor(0x22, 0xD3, 0xEE));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawRect(QRectF(0, 0, 6, r.height()));
        p.setPen(s.text);
        const QFont fTitle = font(17, true);
        p.setFont(fTitle);
        p.drawText(QRectF(18, 8, r.width() - 30, 26), Qt::AlignLeft | Qt::AlignVCenter,
                   elided(doc.title.isEmpty() ? QObject::tr("Sans titre") : doc.title, fTitle, r.width() - 30));
        p.setPen(s.textMuted);
        p.setFont(font(10.5, true, true));
        p.drawText(QRectF(18, 32, r.width() - 30, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   (doc.mode == Mode::Lighting ? QObject::tr("Plan de feu") : QObject::tr("Synoptique de régie vidéo"))
                       .toUpper());
        p.setPen(QPen(s.deviceBorder, 1));
        p.drawLine(QPointF(18, 56), QPointF(r.width() - 12, 56));
        const QStringList keys = titleBlockRows();
        const QStringList values = {doc.venue, doc.date, doc.author, doc.revision};
        double y = 60;
        for (int i = 0; i < keys.size(); ++i) {
            p.setFont(font(10.5));
            p.setPen(s.textMuted);
            p.drawText(QRectF(18, y, 80, 20), Qt::AlignLeft | Qt::AlignVCenter, keys[i]);
            p.setPen(s.text);
            p.setFont(font(11, true));
            p.drawText(QRectF(100, y, r.width() - 112, 20), Qt::AlignLeft | Qt::AlignVCenter,
                       values[i].isEmpty() ? QStringLiteral("—") : values[i]);
            y += 20;
        }
        // Pied : échelle (plan de feu) et signature.
        p.setPen(QPen(s.deviceBorder, 1));
        p.drawLine(QPointF(18, y + 2), QPointF(r.width() - 12, y + 2));
        p.setFont(font(9.5));
        p.setPen(s.textMuted);
        if (doc.mode == Mode::Lighting) {
            const double m = kPixelsPerMeter;
            p.setPen(QPen(s.text, 1.4));
            p.drawLine(QPointF(18, y + 15), QPointF(18 + 2 * m, y + 15));
            for (int i = 0; i <= 2; ++i)
                p.drawLine(QPointF(18 + i * m, y + 11), QPointF(18 + i * m, y + 19));
            p.setPen(s.textMuted);
            p.drawText(QRectF(24 + 2 * m, y + 6, 80, 18), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("2 m"));
        }
        p.drawText(QRectF(18, y + 6, r.width() - 30, 18), Qt::AlignRight | Qt::AlignVCenter,
                   QObject::tr("Réalisé avec Multitonic"));
        break;
    }
    }
    p.restore();
}

// ---------------------------------------------------------------------------
// Vignettes
// ---------------------------------------------------------------------------

QPixmap templatePreview(const Template &t, int size, const Style &s)
{
    const qreal dpr = 2.0;
    QPixmap pm(QSize(size, size) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box(1, 1, size - 2, size - 2);
    if (t.kind == Kind::Device) {
        // Illustration de l'appareil.
        drawIllustration(p, t, box.adjusted(1, size * 0.08, -1, -size * 0.08));
    } else if (t.kind == Kind::Fixture) {
        Element e;
        e.templateId = t.id;
        const QSizeF ss = geom::symbolSize(e);
        const double k = qMin(box.width() * 0.78 / ss.width(), box.height() * 0.78 / ss.height());
        const QSizeF fit = ss * k;
        drawSymbol(p, t.symbol, QRectF(box.center() - QPointF(fit.width() / 2, fit.height() / 2), fit), s.fixtureBody,
                   s.fixtureLine, t.color);
    } else {
        p.setPen(QPen(s.structure, 2));
        p.setBrush(Qt::NoBrush);
        const QRectF in = box.adjusted(4, 4, -4, -4);
        switch (t.symbol) {
        case Symbol::Pipe:
            p.setPen(QPen(s.structure, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(in.left(), in.center().y()), QPointF(in.right(), in.center().y()));
            break;
        case Symbol::Truss: {
            const QRectF tr(in.left(), in.center().y() - 5, in.width(), 10);
            p.drawRect(tr);
            QPolygonF zig;
            for (int i = 0; i <= 6; ++i)
                zig << QPointF(tr.left() + tr.width() * i / 6, (i % 2) ? tr.bottom() : tr.top());
            p.setPen(QPen(s.structure, 1));
            p.drawPolyline(zig);
            break;
        }
        case Symbol::Tower: {
            const QRectF tr = in.adjusted(in.width() * 0.25, in.height() * 0.25, -in.width() * 0.25, -in.height() * 0.25);
            p.drawRect(tr);
            p.drawLine(tr.topLeft(), tr.bottomRight());
            p.drawLine(tr.topRight(), tr.bottomLeft());
            break;
        }
        case Symbol::Stage:
            p.drawRect(in.adjusted(0, in.height() * 0.15, 0, -in.height() * 0.15));
            p.setPen(QPen(s.structure, 1, Qt::DashLine));
            p.drawLine(QPointF(in.center().x(), in.top() + in.height() * 0.15),
                       QPointF(in.center().x(), in.bottom() - in.height() * 0.15));
            break;
        case Symbol::Screen:
            p.setBrush(withAlpha(s.structure, 60));
            p.drawRect(QRectF(in.left(), in.center().y() - 3, in.width(), 6));
            break;
        default:
            p.setPen(QPen(s.structure, 1.2, Qt::DashLine));
            p.drawRoundedRect(in.adjusted(0, in.height() * 0.2, 0, -in.height() * 0.2), 4, 4);
            break;
        }
    }
    return pm;
}

} // namespace mt::schema
