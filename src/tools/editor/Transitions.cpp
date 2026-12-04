#include "tools/editor/Transitions.h"

#include "tools/editor/ImageFx.h"

#include <QLinearGradient>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QVector>
#include <QtConcurrent/QtConcurrentMap>

#include <cmath>
#include <numeric>

namespace mt::editor {

// ---------------------------------------------------------------------------
// Catalogue
// ---------------------------------------------------------------------------

const QVector<TransitionKind> &transitionKinds()
{
    const QString fades = QObject::tr("Fondus"), wipes = QObject::tr("Balayages"),
                  slides = QObject::tr("Glissements"), shapes = QObject::tr("Formes"),
                  styled = QObject::tr("Stylisées");
    static const QVector<TransitionKind> list{
        {QString(), QObject::tr("Aucune (coupe)"), QString()},
        // Fondus
        {"fade", QObject::tr("Fondu enchaîné"), fades},
        {"fadefast", QObject::tr("Fondu rapide"), fades},
        {"fadeslow", QObject::tr("Fondu lent"), fades},
        {"fadeblack", QObject::tr("Fondu au noir"), fades},
        {"fadewhite", QObject::tr("Fondu au blanc"), fades},
        {"fadegrays", QObject::tr("Fondu en gris"), fades},
        {"dissolve", QObject::tr("Dissolution"), fades},
        {"distance", QObject::tr("Fondu par contraste"), fades},
        // Balayages
        {"wipeleft", QObject::tr("Balayage à gauche"), wipes},
        {"wiperight", QObject::tr("Balayage à droite"), wipes},
        {"wipeup", QObject::tr("Balayage vers le haut"), wipes},
        {"wipedown", QObject::tr("Balayage vers le bas"), wipes},
        {"smoothleft", QObject::tr("Balayage doux à gauche"), wipes},
        {"smoothright", QObject::tr("Balayage doux à droite"), wipes},
        {"smoothup", QObject::tr("Balayage doux vers le haut"), wipes},
        {"smoothdown", QObject::tr("Balayage doux vers le bas"), wipes},
        {"wipetl", QObject::tr("Coin haut gauche"), wipes},
        {"wipetr", QObject::tr("Coin haut droit"), wipes},
        {"wipebl", QObject::tr("Coin bas gauche"), wipes},
        {"wipebr", QObject::tr("Coin bas droit"), wipes},
        {"diagtl", QObject::tr("Diagonale haut gauche"), wipes},
        {"diagtr", QObject::tr("Diagonale haut droite"), wipes},
        {"diagbl", QObject::tr("Diagonale bas gauche"), wipes},
        {"diagbr", QObject::tr("Diagonale bas droite"), wipes},
        {"radial", QObject::tr("Horloge"), wipes},
        // Glissements
        {"slideleft", QObject::tr("Glissement à gauche"), slides},
        {"slideright", QObject::tr("Glissement à droite"), slides},
        {"slideup", QObject::tr("Glissement vers le haut"), slides},
        {"slidedown", QObject::tr("Glissement vers le bas"), slides},
        {"coverleft", QObject::tr("Recouvrement à gauche"), slides},
        {"coverright", QObject::tr("Recouvrement à droite"), slides},
        {"coverup", QObject::tr("Recouvrement vers le haut"), slides},
        {"coverdown", QObject::tr("Recouvrement vers le bas"), slides},
        {"revealleft", QObject::tr("Dévoilement à gauche"), slides},
        {"revealright", QObject::tr("Dévoilement à droite"), slides},
        {"revealup", QObject::tr("Dévoilement vers le haut"), slides},
        {"revealdown", QObject::tr("Dévoilement vers le bas"), slides},
        // Formes
        {"circleopen", QObject::tr("Ouverture en cercle"), shapes},
        {"circleclose", QObject::tr("Fermeture en cercle"), shapes},
        {"circlecrop", QObject::tr("Iris (cercle noir)"), shapes},
        {"rectcrop", QObject::tr("Iris rectangulaire"), shapes},
        {"vertopen", QObject::tr("Rideau vertical (ouverture)"), shapes},
        {"vertclose", QObject::tr("Rideau vertical (fermeture)"), shapes},
        {"horzopen", QObject::tr("Rideau horizontal (ouverture)"), shapes},
        {"horzclose", QObject::tr("Rideau horizontal (fermeture)"), shapes},
        // Stylisées
        {"zoomin", QObject::tr("Zoom avant"), styled},
        {"pixelize", QObject::tr("Pixelisation"), styled},
        {"hblur", QObject::tr("Flou de vitesse"), styled},
        {"squeezeh", QObject::tr("Écrasement vertical"), styled},
        {"squeezev", QObject::tr("Écrasement horizontal"), styled},
        {"hlslice", QObject::tr("Lamelles à gauche"), styled},
        {"hrslice", QObject::tr("Lamelles à droite"), styled},
        {"vuslice", QObject::tr("Lamelles vers le haut"), styled},
        {"vdslice", QObject::tr("Lamelles vers le bas"), styled},
        {"hlwind", QObject::tr("Coup de vent à gauche"), styled},
        {"hrwind", QObject::tr("Coup de vent à droite"), styled},
        {"vuwind", QObject::tr("Coup de vent vers le haut"), styled},
        {"vdwind", QObject::tr("Coup de vent vers le bas"), styled},
    };
    return list;
}

QStringList transitionCategories()
{
    QStringList out;
    for (const TransitionKind &k : transitionKinds())
        if (!k.category.isEmpty() && !out.contains(k.category))
            out << k.category;
    return out;
}

QString transitionLabel(const QString &id)
{
    for (const TransitionKind &k : transitionKinds())
        if (k.id == id)
            return k.label;
    return id;
}

bool isKnownTransition(const QString &id)
{
    for (const TransitionKind &k : transitionKinds())
        if (k.id == id)
            return true;
    return false;
}

namespace transitions {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Ctx
{
    const QImage &a;
    const QImage &b;
    QImage &out;
    int w, h;
    double P; // avancement façon FFmpeg : 1 = début (tout A), 0 = fin (tout B)

    const uchar *pa(int x, int y) const { return a.constScanLine(std::clamp(y, 0, h - 1)) + std::clamp(x, 0, w - 1) * 4; }
    const uchar *pb(int x, int y) const { return b.constScanLine(std::clamp(y, 0, h - 1)) + std::clamp(x, 0, w - 1) * 4; }
    uchar *outBits;
    qsizetype outBpl;
    uchar *po(int x, int y) const { return outBits + y * outBpl + x * 4; }
};

inline uchar u8(double v)
{
    return uchar(std::clamp(int(std::lround(v)), 0, 255));
}

inline void put(uchar *d, const uchar *s)
{
    d[0] = s[0];
    d[1] = s[1];
    d[2] = s[2];
    d[3] = 255;
}

inline void mixPut(uchar *d, const uchar *pa, const uchar *pb, double weightB)
{
    for (int c = 0; c < 3; ++c)
        d[c] = u8(pa[c] + (pb[c] - pa[c]) * weightB);
    d[3] = 255;
}

template <typename Fn>
void eachRow(int h, Fn fn)
{
    QVector<int> rows(h);
    std::iota(rows.begin(), rows.end(), 0);
    if (h < 64) {
        for (int y : rows)
            fn(y);
        return;
    }
    QtConcurrent::blockingMap(rows, fn);
}

// Transition décrite par le poids de B en chaque pixel.
template <typename Weight>
void maskTransition(const Ctx &c, Weight weightB)
{
    eachRow(c.h, [&](int y) {
        for (int x = 0; x < c.w; ++x)
            mixPut(c.po(x, y), c.pa(x, y), c.pb(x, y), weightB(double(x), double(y)));
    });
}

// Glissements : (sx, sy) = décalage du point lu ; « fromB » dit si on lit B ou A à cet endroit.
template <typename Fn>
void sampleTransition(const Ctx &c, Fn fn)
{
    eachRow(c.h, [&](int y) {
        for (int x = 0; x < c.w; ++x)
            fn(x, y, c.po(x, y));
    });
}

int wrap(int v, int n)
{
    const int m = v % n;
    return m < 0 ? m + n : m;
}

} // namespace

QImage render(const QImage &a0, const QImage &b0, double progress, const QString &type)
{
    QImage a = a0.convertToFormat(QImage::Format_RGBX8888);
    QImage b = b0.convertToFormat(QImage::Format_RGBX8888);
    if (b.size() != a.size())
        b = b.scaled(a.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int W = a.width(), H = a.height();
    QImage out(a.size(), QImage::Format_RGBX8888);
    if (W <= 0 || H <= 0)
        return out;
    const double P = 1 - fx::clamp01(progress);
    const Ctx c{a, b, out, W, H, P, out.bits(), out.bytesPerLine()};
    const QString &t = type;
    const double hw = W / 2.0, hh = H / 2.0;

    // ----- Balayages nets -----
    if (t == QLatin1String("wipeleft")) {
        const double z = W * P;
        maskTransition(c, [&](double x, double) { return x > z ? 1.0 : 0.0; });
    } else if (t == QLatin1String("wiperight")) {
        const double z = W * (1 - P);
        maskTransition(c, [&](double x, double) { return x > z ? 0.0 : 1.0; });
    } else if (t == QLatin1String("wipeup")) {
        const double z = H * P;
        maskTransition(c, [&](double, double y) { return y > z ? 1.0 : 0.0; });
    } else if (t == QLatin1String("wipedown")) {
        const double z = H * (1 - P);
        maskTransition(c, [&](double, double y) { return y > z ? 0.0 : 1.0; });
    } else if (t == QLatin1String("wipetl")) {
        const double zw = W * P, zh = H * P;
        maskTransition(c, [&](double x, double y) { return (y <= zh && x <= zw) ? 0.0 : 1.0; });
    } else if (t == QLatin1String("wipetr")) {
        const double zw = W * (1 - P), zh = H * P;
        maskTransition(c, [&](double x, double y) { return (y <= zh && x > zw) ? 0.0 : 1.0; });
    } else if (t == QLatin1String("wipebl")) {
        const double zw = W * P, zh = H * (1 - P);
        maskTransition(c, [&](double x, double y) { return (y > zh && x <= zw) ? 0.0 : 1.0; });
    } else if (t == QLatin1String("wipebr")) {
        const double zw = W * (1 - P), zh = H * (1 - P);
        maskTransition(c, [&](double x, double y) { return (y > zh && x > zw) ? 0.0 : 1.0; });
    }
    // ----- Balayages doux -----
    else if (t == QLatin1String("smoothleft")) {
        maskTransition(c, [&](double x, double) { return fx::smoothstep(0, 1, 1 + x / W - P * 2); });
    } else if (t == QLatin1String("smoothright")) {
        maskTransition(c, [&](double x, double) { return fx::smoothstep(0, 1, 1 + (W - 1 - x) / W - P * 2); });
    } else if (t == QLatin1String("smoothup")) {
        maskTransition(c, [&](double, double y) { return fx::smoothstep(0, 1, 1 + y / H - P * 2); });
    } else if (t == QLatin1String("smoothdown")) {
        maskTransition(c, [&](double, double y) { return fx::smoothstep(0, 1, 1 + (H - 1 - y) / H - P * 2); });
    } else if (t == QLatin1String("diagtl")) {
        maskTransition(c, [&](double x, double y) { return fx::smoothstep(0, 1, 1 + x / W * y / H - P * 2); });
    } else if (t == QLatin1String("diagtr")) {
        maskTransition(c, [&](double x, double y) { return fx::smoothstep(0, 1, 1 + (W - 1 - x) / W * y / H - P * 2); });
    } else if (t == QLatin1String("diagbl")) {
        maskTransition(c, [&](double x, double y) { return fx::smoothstep(0, 1, 1 + x / W * (H - 1 - y) / H - P * 2); });
    } else if (t == QLatin1String("diagbr")) {
        maskTransition(c, [&](double x, double y) {
            return fx::smoothstep(0, 1, 1 + (W - 1 - x) / W * (H - 1 - y) / H - P * 2);
        });
    } else if (t == QLatin1String("radial")) {
        maskTransition(c, [&](double x, double y) {
            return fx::smoothstep(0, 1, std::atan2(x - hw, y - hh) - (P - 0.5) * (kPi * 2.5));
        });
    }
    // ----- Formes -----
    else if (t == QLatin1String("circleopen") || t == QLatin1String("circleclose")) {
        const double z = std::hypot(hw, hh), p = (P - 0.5) * 3;
        const bool open = t == QLatin1String("circleopen");
        maskTransition(c, [&](double x, double y) {
            const double d = std::hypot(x - hw, y - hh) / z;
            return 1 - fx::smoothstep(0, 1, (open ? d : 1 - d) + p);
        });
    } else if (t == QLatin1String("vertopen") || t == QLatin1String("vertclose")) {
        const bool open = t == QLatin1String("vertopen");
        maskTransition(c, [&](double x, double) {
            const double d = std::abs(x - hw) / hw;
            return fx::smoothstep(0, 1, (open ? 2 - d : 1 + d) - P * 2);
        });
    } else if (t == QLatin1String("horzopen") || t == QLatin1String("horzclose")) {
        const bool open = t == QLatin1String("horzopen");
        maskTransition(c, [&](double, double y) {
            const double d = std::abs(y - hh) / hh;
            return fx::smoothstep(0, 1, (open ? 2 - d : 1 + d) - P * 2);
        });
    } else if (t == QLatin1String("circlecrop") || t == QLatin1String("rectcrop")) {
        const bool circle = t == QLatin1String("circlecrop");
        const double zc = std::pow(2 * std::abs(P - 0.5), 3) * std::hypot(hw, hh);
        const double zw = std::abs(P - 0.5) * W, zh = std::abs(P - 0.5) * H;
        static const uchar black[4] = {0, 0, 0, 255};
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const bool inside = circle ? std::hypot(x - hw, y - hh) <= zc
                                       : (std::abs(x - hw) < zw && std::abs(y - hh) < zh);
            put(d, !inside ? black : (P < 0.5 ? c.pb(x, y) : c.pa(x, y)));
        });
    }
    // ----- Glissements -----
    else if (t.startsWith(QLatin1String("slide")) || t.startsWith(QLatin1String("cover"))
             || t.startsWith(QLatin1String("reveal"))) {
        const bool horizontal = t.endsWith(QLatin1String("left")) || t.endsWith(QLatin1String("right"));
        const bool negative = t.endsWith(QLatin1String("left")) || t.endsWith(QLatin1String("up"));
        const int n = horizontal ? W : H;
        const int z = int(std::lround((negative ? -P : P) * n));
        const int mode = t.startsWith(QLatin1String("slide")) ? 0 : t.startsWith(QLatin1String("cover")) ? 1 : 2;
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const int v = horizontal ? x : y;
            const int zv = z + v;
            const int zz = wrap(zv, n);
            const bool inB = zv >= 0 && zv < n;
            const int sx = horizontal ? zz : x, sy = horizontal ? y : zz;
            if (mode == 0)
                put(d, inB ? c.pb(sx, sy) : c.pa(sx, sy));
            else if (mode == 1)
                put(d, inB ? c.pb(sx, sy) : c.pa(x, y));
            else
                put(d, inB ? c.pb(x, y) : c.pa(sx, sy));
        });
    }
    // ----- Fondus -----
    else if (t == QLatin1String("fadeblack") || t == QLatin1String("fadewhite") || t == QLatin1String("fadegrays")) {
        const double phase = 0.2;
        const double s1 = fx::smoothstep(1 - phase, 1, P), s2 = fx::smoothstep(phase, 1, P);
        const int mode = t == QLatin1String("fadeblack") ? 0 : t == QLatin1String("fadewhite") ? 1 : 2;
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const uchar *pa = c.pa(x, y), *pb = c.pb(x, y);
            double ka = mode == 1 ? 255 : 0, kb = ka;
            if (mode == 2) {
                ka = (pa[0] + pa[1] + pa[2]) / 3.0;
                kb = (pb[0] + pb[1] + pb[2]) / 3.0;
            }
            for (int k = 0; k < 3; ++k) {
                const double first = pa[k] * s1 + ka * (1 - s1);
                const double second = kb * s2 + pb[k] * (1 - s2);
                d[k] = u8(first * P + second * (1 - P));
            }
            d[3] = 255;
        });
    } else if (t == QLatin1String("fadefast") || t == QLatin1String("fadeslow")) {
        const bool fast = t == QLatin1String("fadefast");
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const uchar *pa = c.pa(x, y), *pb = c.pb(x, y);
            for (int k = 0; k < 3; ++k) {
                const double diff = std::abs(pa[k] - pb[k]) / 255.0;
                const double wa = std::pow(P, 1 + std::log(fast ? 1 + diff : 2 - diff));
                d[k] = u8(pa[k] * wa + pb[k] * (1 - wa));
            }
            d[3] = 255;
        });
    } else if (t == QLatin1String("dissolve")) {
        maskTransition(c, [&](double x, double y) {
            return fx::frand(x, y) * 2 + P * 2 - 1.5 >= 0.5 ? 0.0 : 1.0;
        });
    } else if (t == QLatin1String("distance")) {
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const uchar *pa = c.pa(x, y), *pb = c.pb(x, y);
            double dist = 0;
            for (int k = 0; k < 3; ++k) {
                const double v = (pa[k] - pb[k]) / 255.0;
                dist += v * v;
            }
            const bool near = std::sqrt(dist / 3) <= P; // distance ramenée à [0, 1]
            for (int k = 0; k < 3; ++k)
                d[k] = u8((near ? pa[k] : pb[k]) * P + pb[k] * (1 - P));
            d[3] = 255;
        });
    }
    // ----- Stylisées -----
    else if (t == QLatin1String("pixelize")) {
        const double dist = std::ceil(std::min(P, 1 - P) * 50) / 50; // même quantification que FFmpeg
        const double sq = 2 * dist * std::min(W, H) / 20.0;
        sampleTransition(c, [&](int x, int y, uchar *d) {
            int sx = x, sy = y;
            if (sq >= 1) {
                sx = std::min(int((std::floor(x / sq) + 0.5) * sq), W - 1);
                sy = std::min(int((std::floor(y / sq) + 0.5) * sq), H - 1);
            }
            mixPut(d, c.pa(sx, sy), c.pb(sx, sy), 1 - P);
        });
    } else if (t == QLatin1String("hblur")) {
        const double prog = P <= 0.5 ? P * 2 : (1 - P) * 2;
        const int size = 1 + int(W / 2 * prog);
        QImage ba = a, bb = b;
        fx::boxBlurHorizontal(ba, size);
        fx::boxBlurHorizontal(bb, size);
        const Ctx cb{ba, bb, out, W, H, P, out.bits(), out.bytesPerLine()};
        maskTransition(cb, [&](double, double) { return 1 - P; });
    } else if (t == QLatin1String("squeezeh") || t == QLatin1String("squeezev")) {
        const bool h = t == QLatin1String("squeezeh");
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const double v = h ? double(y) / H : double(x) / W;
            const double z = P > 1e-6 ? 0.5 + (v - 0.5) / P : -1;
            if (z < 0 || z > 1) {
                put(d, c.pb(x, y));
            } else {
                const int s = int(std::lround(z * ((h ? H : W) - 1)));
                put(d, h ? c.pa(x, s) : c.pa(s, y));
            }
        });
    } else if (t == QLatin1String("zoomin")) {
        const double zf = fx::smoothstep(0.5, 1, P);
        const double wa = fx::smoothstep(0, 0.5, P);
        sampleTransition(c, [&](int x, int y, uchar *d) {
            const double u = double(x) / W - 0.5, v = double(y) / H - 0.5;
            const int iu = int(std::ceil((u * zf + 0.5) * (W - 1)));
            const int iv = int(std::ceil((v * zf + 0.5) * (H - 1)));
            mixPut(d, c.pa(iu, iv), c.pb(x, y), 1 - wa);
        });
    } else if (t.endsWith(QLatin1String("slice"))) {
        const bool horizontal = t.startsWith('h');
        const bool reversed = t == QLatin1String("hrslice") || t == QLatin1String("vdslice");
        maskTransition(c, [&](double x, double y) {
            double v = horizontal ? x / W : y / H;
            if (reversed)
                v = horizontal ? (W - 1 - x) / W : (H - 1 - y) / H;
            const double smooth = fx::smoothstep(-0.5, 0, v - P * 1.5);
            return smooth <= fx::fract(10 * v) ? 0.0 : 1.0;
        });
    } else if (t.endsWith(QLatin1String("wind"))) {
        const bool horizontal = t.startsWith('h');
        const bool reversed = t == QLatin1String("hrwind") || t == QLatin1String("vdwind");
        maskTransition(c, [&](double x, double y) {
            double v = horizontal ? x / W : y / H;
            if (reversed)
                v = 1 - v;
            const double r = horizontal ? fx::frand(0, y) : fx::frand(x, 0);
            return fx::smoothstep(-0.2, 0, v * 0.8 + 0.2 * r - P * 1.2);
        });
    }
    // ----- Fondu enchaîné (par défaut) -----
    else {
        maskTransition(c, [&](double, double) { return 1 - P; });
    }
    return out;
}

QImage sampleFrame(int which, const QSize &size)
{
    QImage img(size, QImage::Format_RGBX8888);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient g(0, 0, size.width(), size.height());
    if (which == 0) {
        g.setColorAt(0, QColor(255, 140, 66));
        g.setColorAt(1, QColor(214, 40, 90));
    } else {
        g.setColorAt(0, QColor(40, 200, 220));
        g.setColorAt(1, QColor(70, 60, 200));
    }
    p.fillRect(img.rect(), g);
    // Petit paysage stylisé pour rendre les mouvements lisibles.
    const double w = size.width(), h = size.height();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, which == 0 ? 200 : 160));
    if (which == 0)
        p.drawEllipse(QPointF(w * 0.72, h * 0.32), h * 0.16, h * 0.16);
    else
        p.drawRect(QRectF(w * 0.2, h * 0.22, w * 0.16, h * 0.16));
    QPainterPath hills;
    hills.moveTo(0, h);
    hills.lineTo(0, h * 0.72);
    hills.cubicTo(w * 0.25, h * (which == 0 ? 0.5 : 0.62), w * 0.55, h * 0.9, w, h * (which == 0 ? 0.6 : 0.5));
    hills.lineTo(w, h);
    p.setBrush(QColor(0, 0, 0, 70));
    p.drawPath(hills);
    QFont f;
    f.setBold(true);
    f.setPixelSize(std::max(8, int(h * 0.42)));
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 235));
    p.drawText(QRectF(0, 0, w, h * 0.95), Qt::AlignCenter, which == 0 ? QStringLiteral("A") : QStringLiteral("B"));
    p.end();
    return img;
}

} // namespace transitions

} // namespace mt::editor
