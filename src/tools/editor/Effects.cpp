#include "tools/editor/Effects.h"

#include "tools/editor/ImageFx.h"
#include "tools/editor/RenderGraph.h"

#include <QObject>
#include <QPainter>
#include <QVector>
#include <QtConcurrent/QtConcurrentMap>

#include <cmath>
#include <numeric>

namespace mt::editor {

namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

// ---------------------------------------------------------------------------
// Catalogue
// ---------------------------------------------------------------------------

const QVector<EffectKind> &effectKinds()
{
    const QString basics = QObject::tr("Essentiels"), styles = QObject::tr("Styles"),
                  retro = QObject::tr("Rétro et glitch"), motion = QObject::tr("Mouvement");
    // id, libellé, catégorie, description, intensité ?, défaut, export seul, animé
    static const QVector<EffectKind> list{
        {"blur", QObject::tr("Flou"), basics, QObject::tr("Flou gaussien de toute l'image."), true, 35},
        {"sharpen", QObject::tr("Netteté"), basics, QObject::tr("Renforce les détails."), true, 40},
        {"vignette", QObject::tr("Vignette"), basics, QObject::tr("Assombrit les bords de l'image."), true, 55},
        {"grain", QObject::tr("Grain de film"), basics, QObject::tr("Grain argentique qui change à chaque image."),
         true, 40, false, true},
        {"letterbox", QObject::tr("Bandes cinéma"), basics, QObject::tr("Bandes noires en haut et en bas."), true, 60},
        {"fadein", QObject::tr("Ouverture au noir"), basics, QObject::tr("Le clip apparaît depuis le noir."), true, 30,
         false, true},
        {"fadeout", QObject::tr("Fermeture au noir"), basics, QObject::tr("Le clip disparaît vers le noir."), true, 30,
         false, true},
        {"stabilize", QObject::tr("Stabilisation"), basics,
         QObject::tr("Atténue les tremblements de la caméra. Calculée à l'export uniquement (invisible dans l'aperçu)."),
         false, 100, true},

        {"bw", QObject::tr("Noir et blanc"), styles, QObject::tr("Désature l'image."), true, 100},
        {"sepia", QObject::tr("Sépia"), styles, QObject::tr("Teinte photo ancienne."), true, 80},
        {"negative", QObject::tr("Négatif"), styles, QObject::tr("Inverse les couleurs."), false, 100},
        {"posterize", QObject::tr("Postérisation"), styles, QObject::tr("Aplats de couleurs façon BD."), true, 55},
        {"glow", QObject::tr("Lueur"), styles, QObject::tr("Halo lumineux et doux autour des zones claires."), true, 50},
        {"pixelate", QObject::tr("Mosaïque"), styles, QObject::tr("Gros pixels (anonymisation, rétro)."), true, 40},
        {"mirror", QObject::tr("Miroir"), styles, QObject::tr("Retourne l'image horizontalement."), false, 100},
        {"flip", QObject::tr("Retournement"), styles, QObject::tr("Retourne l'image de haut en bas."), false, 100},
        {"symmetry", QObject::tr("Symétrie"), styles, QObject::tr("La moitié gauche se reflète à droite."), false, 100},

        {"glitch", QObject::tr("Glitch"), retro, QObject::tr("Bandes décalées et franges colorées aléatoires."), true,
         55, false, true},
        {"rgbsplit", QObject::tr("Aberration chromatique"), retro,
         QObject::tr("Décale le rouge et le bleu (effet RGB split)."), true, 45},
        {"vhs", QObject::tr("VHS"), retro, QObject::tr("Cassette vidéo : bavures de couleur, bruit et lignes."), true,
         60, false, true},

        {"kenburns", QObject::tr("Zoom progressif"), motion,
         QObject::tr("Zoom lent et continu tout au long du clip (effet Ken Burns)."), true, 45, false, true},
        {"pulse", QObject::tr("Zoom pulsé"), motion, QObject::tr("Petits zooms rythmés, deux par seconde."), true, 50,
         false, true},
        {"shake", QObject::tr("Tremblement"), motion, QObject::tr("Caméra secouée."), true, 45, false, true},
        {"flash", QObject::tr("Flash"), motion, QObject::tr("Éclair lumineux une fois par seconde."), true, 55, false,
         true},
        {"rainbow", QObject::tr("Arc-en-ciel"), motion, QObject::tr("Les teintes tournent en continu."), true, 35,
         false, true},
    };
    return list;
}

const EffectKind *effectKind(const QString &id)
{
    for (const EffectKind &k : effectKinds())
        if (k.id == id)
            return &k;
    return nullptr;
}

QString effectLabel(const QString &id)
{
    const EffectKind *k = effectKind(id);
    return k ? k->label : id;
}

QStringList effectCategories()
{
    QStringList out;
    for (const EffectKind &k : effectKinds())
        if (!out.contains(k.category))
            out << k.category;
    return out;
}

namespace effects {

namespace {

using render::number;

double amountOf(const ClipEffect &e)
{
    return fx::clamp01(e.amount / 100.0);
}

int evenInt(double v)
{
    return std::max(2, int(std::lround(v / 2.0)) * 2);
}

// ----- Paramètres partagés par l'export et l'aperçu -----

double blurSigma(double a, const QSize &f) { return a * 0.025 * std::min(f.width(), f.height()); }
double glowSigma(const QSize &f) { return 0.02 * std::min(f.width(), f.height()); }
int sharpenSize(const QSize &f)
{
    int m = int(std::lround(5.0 * std::min(f.width(), f.height()) / 1080.0));
    m = std::clamp(m, 3, 23);
    return m % 2 ? m : m + 1;
}
int rgbShift(double a, const QSize &f) { return std::max(1, int(std::lround(a * 0.012 * f.width()))); }
int letterboxHeight(double a, const QSize &f) { return int(std::lround(a * 0.15 * f.height())); }
int posterizeLevels(double a) { return int(std::lround(2 + (1 - a) * 10)); }
QSize mosaicGrid(double a, const QSize &f)
{
    const double block = 2 + a * 0.05 * std::min(f.width(), f.height());
    return {std::max(1, int(std::lround(f.width() / block))), std::max(1, int(std::lround(f.height() / block)))};
}
double fadeDuration(double a, double len) { return std::min(len / 2, 0.2 + 1.8 * a); }
double rainbowTurns(double a) { return 0.1 + 0.9 * a; }

struct VhsParams
{
    int shift, scanPeriod, scanThickness;
    double noise, blur, scanOpacity;
};
VhsParams vhsParams(double a, const QSize &f)
{
    VhsParams p;
    p.shift = std::max(1, int(std::lround((0.002 + 0.006 * a) * f.width())));
    p.noise = 6 + 14 * a;
    p.blur = 0.0012 * std::min(f.width(), f.height());
    p.scanPeriod = std::max(2, int(std::lround(f.height() / 180.0)));
    p.scanThickness = std::max(1, p.scanPeriod / 2);
    p.scanOpacity = 0.15 + 0.25 * a;
    return p;
}

struct GlitchParams
{
    double band, maxShift, probability;
};
GlitchParams glitchParams(double a, const QSize &f)
{
    return {std::max(2.0, std::round(f.height() / 18.0)), a * 0.08 * f.width(), 0.1 + 0.3 * a};
}

// Décalage horizontal d'une bande de l'effet glitch à l'instant t (même calcul que l'expression geq).
double glitchOffset(const GlitchParams &g, double y, double t)
{
    const double band = std::floor(y / g.band), seed = std::floor(t * 12);
    const double active = fx::hash(band * 12.9898 + seed * 78.233) > 1 - g.probability ? 1 : 0;
    return active * (fx::hash(band * 3.7 + seed * 1.3) - 0.5) * 2 * g.maxShift;
}

double kenBurnsZoom(double a, double t, double len)
{
    return 1 + 0.35 * a * std::min(len > 0 ? t / len : 1.0, 1.0);
}
double pulseZoom(double a, double t)
{
    return 1 + 0.12 * a * std::pow(std::max(0.0, std::sin(4 * kPi * t)), 4);
}
double flashLevel(double a, double t)
{
    return 0.6 * a * std::pow(std::max(0.0, std::sin(t * kPi * 2)), 8);
}
double shakeX(double t) { return 0.6 * std::sin(t * 23) + 0.4 * std::sin(t * 37 + 1.3); }
double shakeY(double t) { return 0.6 * std::sin(t * 29 + 0.7) + 0.4 * std::sin(t * 41 + 2.1); }

QString zoomFilter(const QString &zoomExpr)
{
    // perspective : coins de la zone source envoyés aux coins de l'image (rééchantillonnage bilinéaire).
    const QString lo = QStringLiteral("W/2-W/2/(%1)").arg(zoomExpr), hi = QStringLiteral("W/2+W/2/(%1)").arg(zoomExpr);
    const QString top = QStringLiteral("H/2-H/2/(%1)").arg(zoomExpr), bot = QStringLiteral("H/2+H/2/(%1)").arg(zoomExpr);
    return QStringLiteral("perspective=x0='%1':y0='%3':x1='%2':y1='%3':x2='%1':y2='%4':x3='%2':y3='%4':eval=frame")
        .arg(lo, hi, top, bot);
}

QString matrixFilter(const double m[9], double a)
{
    // (1 − a)·identité + a·m
    double r[9];
    for (int i = 0; i < 9; ++i)
        r[i] = (1 - a) * (i % 4 == 0 ? 1 : 0) + a * m[i];
    return QStringLiteral("colorchannelmixer=rr=%1:rg=%2:rb=%3:gr=%4:gg=%5:gb=%6:br=%7:bg=%8:bb=%9")
        .arg(number(r[0]), number(r[1]), number(r[2]), number(r[3]), number(r[4]), number(r[5]), number(r[6]),
             number(r[7]), number(r[8]));
}

const double kGray[9] = {0.299, 0.587, 0.114, 0.299, 0.587, 0.114, 0.299, 0.587, 0.114};
const double kSepia[9] = {0.393, 0.769, 0.189, 0.349, 0.686, 0.168, 0.272, 0.534, 0.131};

// ----- Aperçu : boucles sur les pixels -----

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

inline uchar u8(double v)
{
    return uchar(std::clamp(int(std::lround(v)), 0, 255));
}

// Lecture bilinéaire (bords répétés), comme le filtre perspective de FFmpeg.
void sampleBilinear(const QImage &src, double x, double y, uchar *out)
{
    const int w = src.width(), h = src.height();
    x = std::clamp(x, 0.0, w - 1.0);
    y = std::clamp(y, 0.0, h - 1.0);
    const int x0 = int(x), y0 = int(y);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const double fx_ = x - x0, fy = y - y0;
    const uchar *a = src.constScanLine(y0) + x0 * 4, *b = src.constScanLine(y0) + x1 * 4;
    const uchar *c = src.constScanLine(y1) + x0 * 4, *d = src.constScanLine(y1) + x1 * 4;
    for (int k = 0; k < 3; ++k)
        out[k] = u8((a[k] * (1 - fx_) + b[k] * fx_) * (1 - fy) + (c[k] * (1 - fx_) + d[k] * fx_) * fy);
    out[3] = 255;
}

void zoomImage(QImage &img, double z)
{
    if (std::abs(z - 1) < 1e-4)
        return;
    uchar *const bits = img.bits(); // détache l'image avant le travail en parallèle
    const qsizetype bpl = img.bytesPerLine();
    const QImage src = img.copy();
    const double w = img.width(), h = img.height();
    eachRow(img.height(), [&](int y) {
        uchar *row = (bits + y * bpl);
        for (int x = 0; x < img.width(); ++x)
            sampleBilinear(src, w / 2 + (x - w / 2) / z, h / 2 + (y - h / 2) / z, row + x * 4);
    });
}

void applyMatrix(QImage &img, const double m[9], double a)
{
    uchar *const bits = img.bits(); // détache l'image avant le travail en parallèle
    const qsizetype bpl = img.bytesPerLine();
    double r[9];
    for (int i = 0; i < 9; ++i)
        r[i] = (1 - a) * (i % 4 == 0 ? 1 : 0) + a * m[i];
    eachRow(img.height(), [&](int y) {
        uchar *p = (bits + y * bpl);
        for (int x = 0; x < img.width(); ++x, p += 4) {
            const double R = p[0], G = p[1], B = p[2];
            p[0] = u8(r[0] * R + r[1] * G + r[2] * B);
            p[1] = u8(r[3] * R + r[4] * G + r[5] * B);
            p[2] = u8(r[6] * R + r[7] * G + r[8] * B);
        }
    });
}

void addLumaNoise(QImage &img, double strength, double t, quint32 salt)
{
    if (strength <= 0)
        return;
    uchar *const bits = img.bits(); // détache l'image avant le travail en parallèle
    const qsizetype bpl = img.bytesPerLine();
    const quint32 frame = quint32(std::llround(t * 1000)) * 2654435761u ^ salt;
    eachRow(img.height(), [&](int y) {
        quint32 s = frame ^ (quint32(y) * 374761393u + 0x9E3779B9u);
        uchar *p = (bits + y * bpl);
        for (int x = 0; x < img.width(); ++x, p += 4) {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            const double n = ((s & 0x7fff) / double(0x7fff) - 0.5) * strength;
            for (int k = 0; k < 3; ++k)
                p[k] = u8(p[k] + n);
        }
    });
}

void shiftChannels(QImage &img, int redShift, int blueShift)
{
    uchar *const bits = img.bits(); // détache l'image avant le travail en parallèle
    const qsizetype bpl = img.bytesPerLine();
    const QImage src = img.copy();
    const int w = img.width();
    eachRow(img.height(), [&](int y) {
        const uchar *s = src.constScanLine(y);
        uchar *d = (bits + y * bpl);
        for (int x = 0; x < w; ++x) {
            d[x * 4 + 0] = s[std::clamp(x - redShift, 0, w - 1) * 4 + 0];
            d[x * 4 + 2] = s[std::clamp(x - blueShift, 0, w - 1) * 4 + 2];
        }
    });
}

} // namespace

QString linearFilter(const ClipEffect &e, const Context &ctx)
{
    const double a = amountOf(e);
    const QSize f = ctx.frame;
    const QString &id = e.id;
    if (id == QLatin1String("blur")) {
        const double s = blurSigma(a, f);
        return s < 0.3 ? QString() : QStringLiteral("gblur=sigma=%1").arg(number(s));
    }
    if (id == QLatin1String("sharpen"))
        return QStringLiteral("unsharp=lx=%1:ly=%1:la=%2:cx=3:cy=3:ca=0").arg(sharpenSize(f)).arg(number(2.5 * a));
    if (id == QLatin1String("vignette"))
        return QStringLiteral("format=rgb24,vignette=angle=%1").arg(number(std::max(0.01, a * kPi / 2)));
    if (id == QLatin1String("grain"))
        return a <= 0 ? QString() : QStringLiteral("format=yuv444p,noise=c0s=%1:c0f=t+u").arg(qRound(a * 40));
    if (id == QLatin1String("letterbox")) {
        const int bh = letterboxHeight(a, f);
        if (bh <= 0)
            return {};
        return QStringLiteral("drawbox=x=0:y=0:w=iw:h=%1:color=black:t=fill,drawbox=x=0:y=ih-%1:w=iw:h=%1:color=black:t=fill")
            .arg(bh);
    }
    if (id == QLatin1String("fadein"))
        return QStringLiteral("fade=t=in:st=0:d=%1").arg(number(fadeDuration(a, ctx.clipLength)));
    if (id == QLatin1String("fadeout")) {
        const double d = fadeDuration(a, ctx.clipLength);
        return QStringLiteral("fade=t=out:st=%1:d=%2").arg(number(std::max(0.0, ctx.clipLength - d)), number(d));
    }
    if (id == QLatin1String("stabilize"))
        return QStringLiteral("deshake");
    if (id == QLatin1String("bw"))
        return matrixFilter(kGray, a);
    if (id == QLatin1String("sepia"))
        return matrixFilter(kSepia, a);
    if (id == QLatin1String("negative"))
        return QStringLiteral("lutrgb=r=negval:g=negval:b=negval");
    if (id == QLatin1String("posterize")) {
        const int l = posterizeLevels(a);
        const QString expr = QStringLiteral("'floor(val*%1/256)*255/%2'").arg(l).arg(l - 1);
        return QStringLiteral("lutrgb=r=%1:g=%1:b=%1").arg(expr);
    }
    if (id == QLatin1String("pixelate")) {
        const QSize g = mosaicGrid(a, f);
        return QStringLiteral("scale=%1:%2:flags=area,scale=%3:%4:flags=neighbor")
            .arg(g.width())
            .arg(g.height())
            .arg(f.width())
            .arg(f.height());
    }
    if (id == QLatin1String("mirror"))
        return QStringLiteral("hflip");
    if (id == QLatin1String("flip"))
        return QStringLiteral("vflip");
    if (id == QLatin1String("glitch")) {
        if (a <= 0)
            return {};
        const GlitchParams g = glitchParams(a, f);
        const QString off = QStringLiteral(
                                "st(0,floor(Y/%1));st(1,floor(T*12));"
                                "st(2,gt(mod(abs(sin(ld(0)*12.9898+ld(1)*78.233)*43758.5453),1),%2)"
                                "*(mod(abs(sin(ld(0)*3.7+ld(1)*1.3)*43758.5453),1)-0.5)*%3);")
                                .arg(number(g.band), number(1 - g.probability), number(2 * g.maxShift));
        return QStringLiteral("geq=r='%1p(X+ld(2)*1.25,Y)':g='%1p(X+ld(2),Y)':b='%1p(X+ld(2)*0.75,Y)'").arg(off);
    }
    if (id == QLatin1String("rgbsplit")) {
        const int d = rgbShift(a, f);
        return QStringLiteral("rgbashift=rh=%1:bh=%2:edge=smear").arg(-d).arg(d);
    }
    if (id == QLatin1String("vhs")) {
        const VhsParams p = vhsParams(a, f);
        return QStringLiteral("rgbashift=rh=%1:bh=%2:edge=smear,format=yuv444p,noise=c0s=%3:c0f=t+u,gblur=sigma=%4,"
                              "drawgrid=w=0:h=%5:t=%6:c=black@%7")
            .arg(2 * p.shift)
            .arg(-p.shift)
            .arg(qRound(p.noise))
            .arg(number(p.blur), QString::number(p.scanPeriod), QString::number(p.scanThickness),
                 number(p.scanOpacity));
    }
    if (id == QLatin1String("kenburns")) {
        const QString t = QStringLiteral("min(in/%1,1)").arg(number(std::max(0.01, ctx.fps * ctx.clipLength)));
        return zoomFilter(QStringLiteral("1+%1*%2").arg(number(0.35 * a), t));
    }
    if (id == QLatin1String("pulse"))
        return zoomFilter(QStringLiteral("1+%1*pow(max(0,sin(4*PI*in/%2)),4)").arg(number(0.12 * a), number(ctx.fps)));
    if (id == QLatin1String("shake")) {
        const int sw = evenInt(f.width() * 1.1), sh = evenInt(f.height() * 1.1);
        return QStringLiteral("scale=%1:%2:flags=bicubic,crop=%3:%4:x='(iw-ow)/2*(1+%5*(0.6*sin(t*23)+0.4*sin(t*37+1.3)))'"
                              ":y='(ih-oh)/2*(1+%5*(0.6*sin(t*29+0.7)+0.4*sin(t*41+2.1)))'")
            .arg(sw)
            .arg(sh)
            .arg(f.width())
            .arg(f.height())
            .arg(number(a));
    }
    if (id == QLatin1String("flash"))
        return QStringLiteral("eq=brightness='%1*pow(max(0,sin(t*PI*2)),8)':eval=frame").arg(number(0.6 * a));
    if (id == QLatin1String("rainbow"))
        return QStringLiteral("hue=H='2*PI*t*%1'").arg(number(rainbowTurns(a)));
    return {};
}

void appendFilters(QString &chain, QStringList &chains, const QVector<ClipEffect> &list, const Context &ctx,
                   const QString &prefix)
{
    int n = 0;
    for (const ClipEffect &e : list) {
        const double a = amountOf(e);
        const QString p = QStringLiteral("[%1%2").arg(prefix).arg(n++);
        if (e.id == QLatin1String("glow")) {
            if (a <= 0)
                continue;
            chain += QStringLiteral(",format=gbrp,split=2%1a]%1b]").arg(p);
            chains << chain;
            chains << QStringLiteral("%1b]gblur=sigma=%2%1c]").arg(p, number(glowSigma(ctx.frame)));
            chain = QStringLiteral("%1a]%1c]blend=all_mode=screen:all_opacity=%2").arg(p, number(0.9 * a));
        } else if (e.id == QLatin1String("symmetry")) {
            chain += QStringLiteral(",format=gbrp,split=2%1a]%1b]").arg(p);
            chains << chain;
            chains << QStringLiteral("%1b]hflip,crop=iw/2:ih:iw/2:0%1c]").arg(p);
            chain = QStringLiteral("%1a]%1c]overlay=x=main_w-overlay_w:y=0").arg(p);
        } else {
            const QString f = linearFilter(e, ctx);
            if (!f.isEmpty())
                chain += ',' + f;
        }
    }
}

bool isAnimated(const QVector<ClipEffect> &list)
{
    for (const ClipEffect &e : list)
        if (const EffectKind *k = effectKind(e.id); k && k->animated)
            return true;
    return false;
}

void applyOne(QImage &img, const ClipEffect &e, double t, const Context &ctx)
{
    if (img.isNull())
        return;
    if (img.format() != QImage::Format_RGBX8888)
        img = img.convertToFormat(QImage::Format_RGBX8888);
    // Accès direct aux lignes : scanLine() ne doit pas être appelé depuis plusieurs fils (détachement).
    uchar *const bits = img.bits();
    const qsizetype bpl = img.bytesPerLine();
    const double a = amountOf(e);
    const QSize f = img.size();
    const int W = f.width(), H = f.height();
    const QString &id = e.id;

    if (id == QLatin1String("blur")) {
        fx::blur(img, blurSigma(a, f));
    } else if (id == QLatin1String("sharpen")) {
        QImage soft = img.copy();
        fx::blur(soft, std::max(1.0, sharpenSize(f) / 3.0));
        const double k = 2.5 * a;
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            const uchar *s = soft.constScanLine(y);
            for (int x = 0; x < W * 4; ++x)
                if (x % 4 != 3)
                    p[x] = u8(p[x] + k * (p[x] - s[x]));
        });
    } else if (id == QLatin1String("vignette")) {
        const double angle = std::max(0.01, a * kPi / 2), dmax = std::hypot(W / 2.0, H / 2.0);
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            for (int x = 0; x < W; ++x, p += 4) {
                const double dn = std::hypot(x - W / 2.0, y - H / 2.0) / dmax;
                const double c = dn > 1 ? 0 : std::cos(angle * dn);
                const double k = c * c * c * c;
                for (int ch = 0; ch < 3; ++ch)
                    p[ch] = u8(p[ch] * k);
            }
        });
    } else if (id == QLatin1String("grain")) {
        addLumaNoise(img, a * 40, t, 0x1234u);
    } else if (id == QLatin1String("letterbox")) {
        const int bh = letterboxHeight(a, f);
        if (bh > 0) {
            QPainter p(&img);
            p.fillRect(0, 0, W, bh, Qt::black);
            p.fillRect(0, H - bh, W, bh, Qt::black);
        }
    } else if (id == QLatin1String("fadein") || id == QLatin1String("fadeout")) {
        const double d = fadeDuration(a, ctx.clipLength);
        const double k = d <= 0 ? 1
                       : id == QLatin1String("fadein") ? fx::clamp01(t / d)
                                                       : fx::clamp01((ctx.clipLength - t) / d);
        if (k < 1) {
            eachRow(H, [&](int y) {
                uchar *p = (bits + y * bpl);
                for (int x = 0; x < W; ++x, p += 4)
                    for (int ch = 0; ch < 3; ++ch)
                        p[ch] = u8(p[ch] * k);
            });
        }
    } else if (id == QLatin1String("bw")) {
        applyMatrix(img, kGray, a);
    } else if (id == QLatin1String("sepia")) {
        applyMatrix(img, kSepia, a);
    } else if (id == QLatin1String("negative")) {
        img.invertPixels(QImage::InvertRgb);
    } else if (id == QLatin1String("posterize")) {
        const int l = posterizeLevels(a);
        uchar lut[256];
        for (int v = 0; v < 256; ++v)
            lut[v] = u8(std::floor(v * l / 256.0) * 255.0 / (l - 1));
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            for (int x = 0; x < W; ++x, p += 4)
                for (int ch = 0; ch < 3; ++ch)
                    p[ch] = lut[p[ch]];
        });
    } else if (id == QLatin1String("glow")) {
        QImage soft = img.copy();
        fx::blur(soft, glowSigma(f));
        const double o = 0.9 * a;
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            const uchar *s = soft.constScanLine(y);
            for (int x = 0; x < W * 4; ++x) {
                if (x % 4 == 3)
                    continue;
                const double screen = 255 - (255 - p[x]) * (255 - s[x]) / 255.0;
                p[x] = u8(p[x] + (screen - p[x]) * o);
            }
        });
    } else if (id == QLatin1String("pixelate")) {
        const QSize g = mosaicGrid(a, f);
        img = img.scaled(g, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .scaled(f, Qt::IgnoreAspectRatio, Qt::FastTransformation)
                  .convertToFormat(QImage::Format_RGBX8888);
    } else if (id == QLatin1String("mirror")) {
        img = img.mirrored(true, false);
    } else if (id == QLatin1String("flip")) {
        img = img.mirrored(false, true);
    } else if (id == QLatin1String("symmetry")) {
        const int half = W / 2;
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            for (int x = W - half; x < W; ++x)
                std::copy(p + (W - 1 - x) * 4, p + (W - 1 - x) * 4 + 4, p + x * 4);
        });
    } else if (id == QLatin1String("glitch")) {
        if (a > 0) {
            const GlitchParams g = glitchParams(a, f);
            const QImage src = img.copy();
            eachRow(H, [&](int y) {
                const double off = glitchOffset(g, y, t);
                if (off == 0)
                    return;
                uchar *d = (bits + y * bpl);
                for (int x = 0; x < W; ++x) {
                    uchar px[4];
                    sampleBilinear(src, x + off * 1.25, y, px);
                    d[x * 4 + 0] = px[0];
                    sampleBilinear(src, x + off, y, px);
                    d[x * 4 + 1] = px[1];
                    sampleBilinear(src, x + off * 0.75, y, px);
                    d[x * 4 + 2] = px[2];
                }
            });
        }
    } else if (id == QLatin1String("rgbsplit")) {
        const int d = rgbShift(a, f);
        shiftChannels(img, -d, d);
    } else if (id == QLatin1String("vhs")) {
        const VhsParams p = vhsParams(a, f);
        shiftChannels(img, 2 * p.shift, -p.shift);
        addLumaNoise(img, p.noise, t, 0xBEEFu);
        fx::blur(img, p.blur);
        const double keep = 1 - p.scanOpacity;
        eachRow(H, [&](int y) {
            uchar *px = (bits + y * bpl);
            const bool line = y % p.scanPeriod < p.scanThickness;
            for (int x = 0; x < W; ++x, px += 4)
                if (line || x < p.scanThickness)
                    for (int ch = 0; ch < 3; ++ch)
                        px[ch] = u8(px[ch] * keep);
        });
    } else if (id == QLatin1String("kenburns")) {
        zoomImage(img, kenBurnsZoom(a, t, ctx.clipLength));
    } else if (id == QLatin1String("pulse")) {
        zoomImage(img, pulseZoom(a, t));
    } else if (id == QLatin1String("shake")) {
        const int sw = evenInt(W * 1.1), sh = evenInt(H * 1.1);
        const double ox = (sw - W) / 2.0 * (1 + a * shakeX(t)), oy = (sh - H) / 2.0 * (1 + a * shakeY(t));
        const double sx = double(sw) / W, sy = double(sh) / H;
        const QImage src = img.copy();
        eachRow(H, [&](int y) {
            uchar *row = (bits + y * bpl);
            for (int x = 0; x < W; ++x)
                sampleBilinear(src, (x + ox) / sx, (y + oy) / sy, row + x * 4);
        });
    } else if (id == QLatin1String("flash")) {
        const double add = flashLevel(a, t) * 255;
        if (add > 0.5) {
            eachRow(H, [&](int y) {
                uchar *p = (bits + y * bpl);
                for (int x = 0; x < W; ++x, p += 4)
                    for (int ch = 0; ch < 3; ++ch)
                        p[ch] = u8(p[ch] + add);
            });
        }
    } else if (id == QLatin1String("rainbow")) {
        const double angle = 2 * kPi * t * rainbowTurns(a);
        const double cs = std::cos(angle), sn = std::sin(angle);
        // Rotation de la chrominance (YCbCr BT.601), comme le filtre « hue ».
        eachRow(H, [&](int y) {
            uchar *p = (bits + y * bpl);
            for (int x = 0; x < W; ++x, p += 4) {
                const double R = p[0], G = p[1], B = p[2];
                const double Y = 0.299 * R + 0.587 * G + 0.114 * B;
                const double U = -0.168736 * R - 0.331264 * G + 0.5 * B;
                const double V = 0.5 * R - 0.418688 * G - 0.081312 * B;
                const double u = U * cs - V * sn, v = U * sn + V * cs;
                p[0] = u8(Y + 1.402 * v);
                p[1] = u8(Y - 0.344136 * u - 0.714136 * v);
                p[2] = u8(Y + 1.772 * u);
            }
        });
    }
    // stabilize : calculée à l'export uniquement.
}

void apply(QImage &img, const QVector<ClipEffect> &list, double t, const Context &ctx)
{
    for (const ClipEffect &e : list)
        applyOne(img, e, t, ctx);
}

} // namespace effects

} // namespace mt::editor
