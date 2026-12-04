#include "core/FFmpeg.h"
#include "core/MediaInfo.h"
#include "tools/editor/ColorGrade.h"
#include "tools/editor/ColorLut.h"
#include "tools/editor/EditProject.h"
#include "tools/editor/Effects.h"
#include "tools/editor/Fonts.h"
#include "tools/editor/RenderGraph.h"
#include "tools/editor/SpeechRecognizer.h"
#include "tools/editor/Subtitles.h"
#include "tools/editor/TextRenderer.h"
#include "tools/editor/Transitions.h"
#include "tools/editor/ZoomMotion.h"

#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace mt;
using namespace mt::editor;

namespace {

VideoClip videoClip(double in, double out, double sourceDuration = 10)
{
    VideoClip c;
    c.id = EditProject::newId();
    c.path = QStringLiteral("/media/clip.mp4");
    c.sourceDuration = sourceDuration;
    c.hasAudio = true;
    c.in = in;
    c.out = out;
    return c;
}

bool close(double a, double b, double eps = 1e-6)
{
    return std::abs(a - b) <= eps;
}

bool runFfmpeg(const QStringList &args, QByteArray *out = nullptr, const QString &workDir = {})
{
    QProcess p;
    if (!workDir.isEmpty())
        p.setWorkingDirectory(workDir);
    p.start(ffmpeg::ffmpegPath(), args);
    if (!p.waitForFinished(120000))
        return false;
    if (out)
        *out = p.readAllStandardOutput();
    if (p.exitCode() != 0)
        qWarning().noquote() << p.readAllStandardError().right(2000);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

double meanDiff(const QImage &a0, const QImage &b0)
{
    const QImage a = a0.convertToFormat(QImage::Format_RGB888), b = b0.convertToFormat(QImage::Format_RGB888);
    if (a.size() != b.size())
        return 255;
    double sum = 0;
    for (int y = 0; y < a.height(); ++y) {
        const uchar *pa = a.constScanLine(y), *pb = b.constScanLine(y);
        for (int x = 0; x < a.width() * 3; ++x)
            sum += std::abs(pa[x] - pb[x]);
    }
    return sum / (a.width() * a.height() * 3.0);
}

// Image de test colorée, avec des détails (pour les effets et les transitions).
QImage testImage(const QSize &size, int variant = 0)
{
    QImage img(size, QImage::Format_RGBX8888);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) {
            const int r = (x * 255 / size.width() + variant * 90) % 256;
            const int g = (y * 255 / size.height() + variant * 40) % 256;
            const int b = ((x / 12 + y / 12) % 2) ? 200 : 40;
            img.setPixel(x, y, qRgb(r, g, b));
        }
    return img;
}

MediaInfo probe(const QString &file)
{
    QProcess p;
    p.start(ffmpeg::ffprobePath(), ffmpeg::probeArguments(file));
    p.waitForFinished(30000);
    return MediaInfo::fromProbeJson(p.readAllStandardOutput());
}

} // namespace

class TestEditor : public QObject
{
    Q_OBJECT
private slots:
    // ----- Colorimétrie -----

    void neutralGradeIsIdentity()
    {
        ColorGrade g;
        QVERIFY(g.isIdentity());
        const ColorProcessor p(g);
        QVERIFY(p.isIdentity());
        const Rgb c = p.apply({0.2f, 0.5f, 0.9f});
        QVERIFY(close(c.r, 0.2f) && close(c.g, 0.5f) && close(c.b, 0.9f));
        QVERIFY(!bakeGrade(g));
    }

    void exposureAndBrightnessBrighten()
    {
        ColorGrade g;
        g.exposure = 50; // +1 IL
        const Rgb c = ColorProcessor(g).apply({0.4f, 0.4f, 0.4f});
        QVERIFY(c.r > 0.5f);
        g = {};
        g.brightness = -60;
        const Rgb d = ColorProcessor(g).apply({0.5f, 0.5f, 0.5f});
        QVERIFY(d.r < 0.45f);
        // Noir et blanc purs ne bougent pas avec la luminosité.
        const Rgb black = ColorProcessor(g).apply({0, 0, 0});
        QVERIFY(close(black.r, 0));
    }

    void saturationMinus100IsGray()
    {
        ColorGrade g;
        g.saturation = -100;
        const Rgb c = ColorProcessor(g).apply({0.9f, 0.2f, 0.1f});
        QVERIFY(close(c.r, c.g, 1e-4) && close(c.g, c.b, 1e-4));
    }

    void temperatureWarmsAndCools()
    {
        ColorGrade g;
        g.temperature = 60;
        Rgb c = ColorProcessor(g).apply({0.5f, 0.5f, 0.5f});
        QVERIFY(c.r > c.b + 0.05f);
        g.temperature = -60;
        c = ColorProcessor(g).apply({0.5f, 0.5f, 0.5f});
        QVERIFY(c.b > c.r + 0.05f);
    }

    void contrastSpreadsTones()
    {
        ColorGrade g;
        g.contrast = 50;
        const ColorProcessor p(g);
        QVERIFY(p.apply({0.3f, 0.3f, 0.3f}).r < 0.3f);
        QVERIFY(p.apply({0.7f, 0.7f, 0.7f}).r > 0.7f);
        QVERIFY(close(p.apply({0.5f, 0.5f, 0.5f}).r, 0.5f, 1e-4));
    }

    void curvesAreMonotoneAndPassThroughPoints()
    {
        const QVector<QPointF> pts{{0, 0}, {0.25, 0.15}, {0.75, 0.85}, {1, 1}};
        QVERIFY(close(ToneCurve::evaluate(pts, 0.25), 0.15));
        QVERIFY(close(ToneCurve::evaluate(pts, 0.75), 0.85));
        double prev = -1;
        for (int i = 0; i <= 100; ++i) {
            const double y = ToneCurve::evaluate(pts, i / 100.0);
            QVERIFY(y >= prev - 1e-9);
            prev = y;
        }
        QVERIFY(ToneCurve::isIdentityCurve({{0, 0}, {1, 1}}));
        QVERIFY(ToneCurve::isIdentityCurve({}));
        QVERIFY(!ToneCurve::isIdentityCurve({{0, 0.1}, {1, 1}}));
    }

    void filtersAreKnownAndBlendable()
    {
        QVERIFY(filterPresets().size() >= 10);
        QVERIFY(findFilter("bw"));
        ColorGrade g;
        g.filter = "bw";
        g.filterIntensity = 100;
        Rgb c = ColorProcessor(g).apply({0.9f, 0.2f, 0.1f});
        QVERIFY(close(c.r, c.g, 1e-3));
        g.filterIntensity = 0;
        QVERIFY(g.isIdentity());
        g.filterIntensity = 50;
        c = ColorProcessor(g).apply({0.9f, 0.2f, 0.1f});
        QVERIFY(c.r > c.g + 0.1f); // à moitié désaturé seulement
    }

    void gradeRoundTripsThroughJson()
    {
        ColorGrade g;
        g.exposure = 12;
        g.tint = -30;
        g.lift = {200, 0.4};
        g.curveRed = {{0, 0}, {0.5, 0.6}, {1, 1}};
        g.filter = "cinema";
        g.filterIntensity = 70;
        QCOMPARE(ColorGrade::fromJson(g.toJson()), g);
        QVERIFY(ColorGrade().toJson().isEmpty());
    }

    void cubeLutRoundTripAndSampling()
    {
        ColorGrade g;
        g.saturation = -100;
        g.contrast = 20;
        const ColorProcessor p(g);
        const CubeLut lut = CubeLut::bake(p, 17);
        QVERIFY(lut.isValid());
        CubeLut parsed;
        QString err;
        QVERIFY2(parsed.parse(lut.toCube(), &err), qPrintable(err));
        QCOMPARE(parsed.size(), 17);
        const Rgb in{0.8f, 0.3f, 0.2f};
        const Rgb exact = p.apply(in), viaLut = parsed.sample(in);
        QVERIFY(close(exact.r, viaLut.r, 0.02) && close(exact.b, viaLut.b, 0.02));

        // Application à une image : identique à l'échantillonnage.
        QImage img(4, 4, QImage::Format_RGBX8888);
        img.fill(QColor(204, 77, 51));
        parsed.applyTo(img);
        const QColor px = img.pixelColor(2, 2);
        QVERIFY(std::abs(px.red() - px.green()) <= 2);

        QVERIFY(!CubeLut().parse("LUT_3D_SIZE 2\n0 0 0\n", &err));
        QVERIFY(!CubeLut().parse("LUT_1D_SIZE 16\n", &err));
    }

    // ----- Projet -----

    void timelineMathWithTransitions()
    {
        EditProject p;
        p.video << videoClip(0, 4) << videoClip(2, 5) << videoClip(0, 2);
        QVERIFY(close(p.videoDuration(), 9));
        p.video[0].transition = "fade";
        p.video[0].transitionDuration = 1;
        QVERIFY(close(p.transitionAfter(0), 1));
        QVERIFY(close(p.clipStart(1), 3));
        QVERIFY(close(p.videoDuration(), 8));
        // Pendant la transition, deux clips sont visibles.
        QCOMPARE(p.clipsAt(3.5), (QVector<int>{0, 1}));
        QCOMPARE(p.clipsAt(4.5), (QVector<int>{1}));
        QVERIFY(close(p.sourceTime(1, 4.5), 3.5));
        // La transition est limitée à 45 % du clip le plus court.
        p.video[0].transitionDuration = 3;
        QVERIFY(close(p.transitionAfter(0), 0.45 * 3));
    }

    void speedChangesLength()
    {
        EditProject p;
        p.video << videoClip(0, 4);
        p.video[0].speed = 2;
        QVERIFY(close(p.videoDuration(), 2));
        QVERIFY(close(p.sourceTime(0, 1), 2));
    }

    void splitClip()
    {
        EditProject p;
        p.video << videoClip(1, 5) << videoClip(0, 2);
        p.video[0].transition = "fade";
        const QString id = p.splitVideo(2.5);
        QVERIFY(!id.isEmpty());
        QCOMPARE(p.video.size(), 3);
        QVERIFY(close(p.video[0].out, 3.5));
        QVERIFY(close(p.video[1].in, 3.5));
        QVERIFY(p.video[0].transition.isEmpty());
        QCOMPARE(p.video[1].transition, QStringLiteral("fade"));
        QVERIFY(p.splitVideo(0.01).isEmpty()); // trop près du bord

        TextClip t;
        t.id = "t1";
        t.start = 1;
        t.duration = 4;
        p.texts << t;
        QVERIFY(!p.splitText("t1", 2).isEmpty());
        QVERIFY(close(p.texts[0].duration, 1) && close(p.texts[1].start, 2) && close(p.texts[1].duration, 3));
    }

    void projectRoundTripsThroughJson()
    {
        EditProject p;
        p.aspect = "9:16";
        p.fps = 25;
        p.video << videoClip(0.5, 3);
        p.video[0].color.saturation = 20;
        p.video[0].fit = FitMode::Fill;
        TextClip t;
        t.id = "t";
        t.text = "Bonjour\nle monde";
        t.animationIn = TextAnimation::Typewriter;
        t.animationOut = TextAnimation::Spin;
        t.loop = TextLoop::Wave;
        t.gradient = true;
        t.glow = true;
        t.letterSpacing = 12;
        p.texts << t;
        p.video[0].effects << ClipEffect{"glitch", 70} << ClipEffect{"vignette", 30};
        AudioClip a;
        a.id = "a";
        a.path = "/m.mp3";
        a.sourceDuration = 30;
        a.out = 10;
        a.fadeIn = 1;
        p.audio << a;
        const QByteArray json = QJsonDocument(p.toJson()).toJson();
        QString err;
        const EditProject r = EditProject::fromJson(QJsonDocument::fromJson(json).object(), &err);
        QVERIFY(err.isEmpty());
        QCOMPARE(r, p);
        QCOMPARE(r.frameSize(1080), QSize(1080, 1920));

        EditProject::fromJson(QJsonObject{{"format", "autre"}}, &err);
        QVERIFY(!err.isEmpty());
    }

    void sanitizeClampsValues()
    {
        EditProject p;
        p.fps = 1000;
        VideoClip c = videoClip(-3, 50, 10);
        c.speed = 99;
        p.video << c;
        p.sanitize();
        QCOMPARE(p.fps, 30.0);
        QVERIFY(close(p.video[0].in, 0) && close(p.video[0].out, 10));
        QCOMPARE(p.video[0].speed, EditProject::kMaxSpeed);
    }

    // ----- Graphe FFmpeg -----

    void atempoChains()
    {
        QCOMPARE(render::atempoChain(1), QString());
        QCOMPARE(render::atempoChain(2), QStringLiteral("atempo=2"));
        QCOMPARE(render::atempoChain(0.25), QStringLiteral("atempo=0.5,atempo=0.5"));
    }

    void graphUsesXfadeAndConcat()
    {
        EditProject p;
        p.video << videoClip(0, 3) << videoClip(0, 3) << videoClip(0, 3);
        p.video[0].transition = "wipeleft";
        p.video[0].transitionDuration = 1;
        QTemporaryDir dir;
        GraphOptions o;
        o.workDir = dir.path();
        o.frame = QSize(640, 360);
        const RenderGraph g = render::build(p, o);
        QVERIFY2(g.isValid(), qPrintable(g.error));
        QVERIFY(g.filter.contains("xfade=transition=wipeleft:duration=1:offset=2"));
        QVERIFY(g.filter.contains("acrossfade=d=1"));
        QVERIFY(g.filter.contains("concat=n=2:v=1:a=0"));
        QVERIFY(close(g.duration, 8));
        QVERIFY(!g.filter.contains("lut3d"));

        p.video[1].color.saturation = -50;
        const RenderGraph g2 = render::build(p, o);
        QVERIFY(g2.filter.contains("lut3d=file=color_1.cube"));
        QVERIFY(QFile::exists(dir.filePath("color_1.cube")));
    }

    void emptyProjectCannotExport()
    {
        QString err;
        QVERIFY(render::exportArguments(EditProject(), ExportSettings(), QDir::tempPath(), "out.mp4", nullptr, &err)
                    .isEmpty());
        QVERIFY(!err.isEmpty());
    }

    void textRendering()
    {
        TextClip t;
        t.text = "Titre";
        t.size = 10;
        const QSize frame(640, 360);
        const QRectF r = text::bounds(t, frame);
        QVERIFY(r.width() > 50 && r.height() > 30);
        QVERIFY(r.center().x() > 300 && r.center().x() < 340);
        const QImage img = text::render(t, frame, 1.0);
        QVERIFY(qAlpha(img.pixel(r.center().toPoint())) >= 0); // dessin sans plantage
        int opaque = 0;
        for (int y = int(r.top()); y < int(r.bottom()); ++y)
            for (int x = int(r.left()); x < int(r.right()); ++x)
                opaque += qAlpha(img.pixel(qBound(0, x, 639), qBound(0, y, 359))) > 200;
        QVERIFY(opaque > 100);
        QVERIFY(text::isAnimatedAt(t, 0.1));
        QVERIFY(!text::isAnimatedAt(t, 1.5));
    }

    // ----- Transitions, effets, textes -----

    void transitionCatalogIsComplete()
    {
        QVERIFY(transitionKinds().size() >= 50);
        QVERIFY(transitionKinds().first().id.isEmpty());
        QSet<QString> ids;
        for (const TransitionKind &k : transitionKinds()) {
            QVERIFY2(!ids.contains(k.id), qPrintable(k.id));
            ids.insert(k.id);
            QVERIFY(k.id.isEmpty() || !k.category.isEmpty());
        }
        QCOMPARE(transitionCategories().size(), 5);
        QVERIFY(isKnownTransition("hlwind") && !isKnownTransition("inconnue"));
    }

    void transitionsStartOnAAndEndOnB()
    {
        const QSize size(160, 90);
        const QImage a = testImage(size, 0), b = testImage(size, 1);
        for (const TransitionKind &k : transitionKinds()) {
            if (k.id.isEmpty())
                continue;
            const QImage start = transitions::render(a, b, 0, k.id);
            const QImage end = transitions::render(a, b, 1, k.id);
            const QImage mid = transitions::render(a, b, 0.5, k.id);
            QCOMPARE(start.size(), size);
            // L'horloge (« radial ») de FFmpeg laisse un petit secteur de A à la fin, comme à l'export.
            const double tolerance = k.id == QLatin1String("radial") ? 20 : 3;
            QVERIFY2(meanDiff(start, a) < tolerance, qPrintable(k.id + " début"));
            QVERIFY2(meanDiff(end, b) < tolerance, qPrintable(k.id + " fin"));
            QVERIFY2(meanDiff(mid, a) > 1 || meanDiff(mid, b) > 1, qPrintable(k.id + " milieu"));
        }
    }

    void transitionsAreAcceptedByFfmpeg()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        for (const TransitionKind &k : transitionKinds()) {
            if (k.id.isEmpty())
                continue;
            const QString graph = QStringLiteral("[0:v][1:v]xfade=transition=%1:duration=0.2:offset=0.1").arg(k.id);
            QVERIFY2(runFfmpeg({"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                                "testsrc=size=64x36:rate=10:duration=0.4", "-f", "lavfi", "-i",
                                "color=c=red:size=64x36:rate=10:duration=0.4", "-filter_complex", graph, "-f", "null",
                                "-"}),
                     qPrintable(k.id));
        }
    }

    void effectCatalogIsComplete()
    {
        QVERIFY(effectKinds().size() >= 20);
        for (const EffectKind &k : effectKinds()) {
            QVERIFY(effectKind(k.id) == &k);
            QVERIFY(!k.label.isEmpty() && !k.category.isEmpty());
        }
        EditProject p;
        p.video << videoClip(0, 3);
        p.video[0].effects << ClipEffect{"blur", 250} << ClipEffect{"inconnu", 10};
        p.sanitize();
        QCOMPARE(p.video[0].effects.size(), 1);
        QCOMPARE(p.video[0].effects[0].amount, 100.0);
    }

    void effectsPreviewChangesTheImage()
    {
        const QSize size(160, 90);
        effects::Context ctx;
        ctx.frame = size;
        ctx.clipLength = 3;
        const QImage src = testImage(size);
        for (const EffectKind &k : effectKinds()) {
            QImage img = src;
            effects::applyOne(img, ClipEffect{k.id, 80}, k.id == QLatin1String("fadeout") ? 2.9 : k.id == QLatin1String("pulse") ? 0.125 : 0.25,
                              ctx);
            QCOMPARE(img.size(), size);
            if (k.exportOnly)
                QVERIFY(meanDiff(img, src) < 0.01);
            else if (k.id != QLatin1String("glitch") && k.id != QLatin1String("kenburns")) // aléatoires ou progressifs
                QVERIFY2(meanDiff(img, src) > 0.5, qPrintable(k.id));
        }
        // Zoom progressif : rien au début, zoomé à la fin.
        QImage z0 = src, z1 = src;
        effects::applyOne(z0, ClipEffect{"kenburns", 100}, 0, ctx);
        effects::applyOne(z1, ClipEffect{"kenburns", 100}, 3, ctx);
        QVERIFY(meanDiff(z0, src) < 0.5 && meanDiff(z1, src) > 5);
    }

    void effectsRunInFfmpeg()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        effects::Context ctx;
        ctx.frame = QSize(160, 90);
        ctx.clipLength = 1;
        ctx.fps = 10;
        for (const EffectKind &k : effectKinds()) {
            QString chain = QStringLiteral("[0:v]setpts=PTS-STARTPTS");
            QStringList chains;
            effects::appendFilters(chain, chains, {ClipEffect{k.id, 70}}, ctx, QStringLiteral("e"));
            chains << chain + QStringLiteral(",format=yuv420p[out]");
            QVERIFY2(runFfmpeg({"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                                "testsrc=size=160x90:rate=10:duration=1", "-filter_complex", chains.join(';'), "-map",
                                "[out]", "-f", "null", "-"}),
                     qPrintable(k.id + " : " + chains.join(';')));
        }
    }

    void effectsPreviewMatchesExport()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        // Les effets sans hasard ni flou doivent donner presque la même image qu'à l'export.
        QTemporaryDir dir;
        const QSize size(160, 90);
        const QImage src = testImage(size).convertToFormat(QImage::Format_RGB888);
        const QString png = dir.filePath("src.png");
        QVERIFY(src.save(png));
        effects::Context ctx;
        ctx.frame = size;
        ctx.clipLength = 2;
        ctx.fps = 10;
        const QStringList ids{"bw", "sepia", "negative", "posterize", "mirror", "flip", "symmetry", "letterbox",
                              "vignette", "rgbsplit", "pixelate", "glow", "blur"};
        for (const QString &id : ids) {
            const ClipEffect e{id, 70};
            QString chain = QStringLiteral("[0:v]format=rgb24");
            QStringList chains;
            effects::appendFilters(chain, chains, {e}, ctx, QStringLiteral("e"));
            chains << chain + QStringLiteral(",format=rgb24[out]");
            QByteArray raw;
            QVERIFY(runFfmpeg({"-hide_banner", "-loglevel", "error", "-i", png, "-filter_complex", chains.join(';'),
                               "-map", "[out]", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"},
                              &raw));
            QCOMPARE(raw.size(), size.width() * size.height() * 3);
            const QImage exported(reinterpret_cast<const uchar *>(raw.constData()), size.width(), size.height(),
                                  size.width() * 3, QImage::Format_RGB888);
            QImage preview = src.convertToFormat(QImage::Format_RGBX8888);
            effects::applyOne(preview, e, 0, ctx);
            const double diff = meanDiff(preview, exported);
            QVERIFY2(diff < 8, qPrintable(QStringLiteral("%1 : écart moyen %2").arg(id).arg(diff)));
        }
    }

    void bundledFontsAreAvailable()
    {
        const auto &list = fonts::bundled();
        QVERIFY2(list.size() >= 25, qPrintable(QString::number(list.size())));
        for (const text::TextStyle &s : text::styles()) {
            QVERIFY2(fonts::isBundled(s.look.font), qPrintable(s.look.font));
            TextClip t = s.look;
            t.text = "Abc";
            const QFont f = text::font(t, QSize(640, 360));
            QCOMPARE(QFontInfo(f).family(), s.look.font);
        }
    }

    void textAnimationsAndStyles()
    {
        const QSize frame(640, 360);
        TextClip t;
        t.text = "Machine";
        t.size = 12;
        t.duration = 4;
        t.animationIn = TextAnimation::Typewriter;
        t.animationDuration = 1;
        auto opaque = [&](double local) {
            const QImage img = text::render(t, frame, local);
            int n = 0;
            for (int y = 0; y < frame.height(); y += 2)
                for (int x = 0; x < frame.width(); x += 2)
                    n += qAlpha(img.pixel(x, y)) > 128;
            return n;
        };
        const int early = opaque(0.3), full = opaque(2);
        QVERIFY2(early > 0 && early < full * 0.7, qPrintable(QStringLiteral("%1 / %2").arg(early).arg(full)));
        QVERIFY(text::isAnimatedAt(t, 0.5));
        QVERIFY(text::isAnimatedAt(t, 3.5)); // sortie en fondu par défaut
        QVERIFY(!text::isAnimatedAt(t, 2));
        t.loop = TextLoop::Pulse;
        QVERIFY(text::isAnimatedAt(t, 2));

        // Chaque style se dessine.
        for (const text::TextStyle &s : text::styles()) {
            TextClip st = t;
            text::applyStyle(st, s.look);
            st.loop = TextLoop::None;
            QCOMPARE(st.text, t.text);
            QVERIFY2(opaque(2) > 50, qPrintable(s.name));
        }

        // Ancien format de projet : « animation » unique.
        const TextClip legacy = TextClip::fromJson(QJsonObject{{"text", "x"}, {"animation", "pop"}});
        QCOMPARE(legacy.animationIn, TextAnimation::Pop);
        QCOMPARE(legacy.animationOut, TextAnimation::Fade);
        QCOMPARE(TextClip::fromJson(QJsonObject{{"animation", "none"}}).animationOut, TextAnimation::None);
    }

    void exportsEffectsAndStyledText()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        QTemporaryDir dir;
        const QString a = dir.filePath("a.mp4");
        QVERIFY(runFfmpeg({"-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=320x180:rate=25:duration=3",
                           "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", a}));
        EditProject p;
        p.fps = 25;
        VideoClip c1 = videoClip(0, 1.5, 3);
        c1.path = a;
        c1.hasAudio = false;
        c1.effects << ClipEffect{"glitch", 60} << ClipEffect{"glow", 50} << ClipEffect{"kenburns", 80};
        c1.transition = "hlwind";
        c1.transitionDuration = 0.5;
        VideoClip c2 = c1;
        c2.id = "c2";
        c2.effects = {ClipEffect{"symmetry", 100}, ClipEffect{"vhs", 50}, ClipEffect{"fadeout", 30}};
        c2.transition.clear();
        p.video << c1 << c2;
        TextClip t;
        t.id = "t";
        t.text = "Néon";
        t.duration = 1;
        text::applyStyle(t, text::styles().at(3).look);
        t.loop = TextLoop::Wave;
        p.texts << t;
        ExportSettings s;
        s.shortSide = 180;
        const QString out = dir.filePath("out.mp4");
        QString err;
        double duration = 0;
        const QStringList args = render::exportArguments(p, s, dir.path(), out, &duration, &err);
        QVERIFY2(!args.isEmpty(), qPrintable(err));
        QVERIFY(runFfmpeg(QStringList{"-loglevel", "error"} + args, nullptr, dir.path()));
        const MediaInfo info = probe(out);
        QVERIFY(info.valid);
        QVERIFY2(std::abs(info.duration - 2.5) < 0.15, qPrintable(QString::number(info.duration)));
    }

    // ----- Intégration : export réel avec FFmpeg -----

    void exportsRealVideo()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString a = dir.filePath("a.mp4"), b = dir.filePath("b.mkv"), img = dir.filePath("img.png"),
                      music = dir.filePath("music.wav");
        QVERIFY(runFfmpeg({"-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=640x360:rate=25:duration=4",
                           "-f", "lavfi", "-i", "sine=frequency=440:duration=4", "-c:v", "libx264", "-preset",
                           "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", a}));
        QVERIFY(runFfmpeg({"-y", "-loglevel", "error", "-f", "lavfi", "-i", "smptebars=size=1280x720:rate=30:duration=3",
                           "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", b}));
        QImage red(320, 240, QImage::Format_RGB32);
        red.fill(QColor(220, 30, 30));
        QVERIFY(red.save(img));
        QVERIFY(runFfmpeg({"-y", "-loglevel", "error", "-f", "lavfi", "-i", "sine=frequency=660:duration=6", music}));

        EditProject p;
        p.fps = 25;
        VideoClip ca = videoClip(0.5, 2.5, 4);
        ca.path = a;
        ca.transition = "fade";
        ca.transitionDuration = 0.5;
        VideoClip cb = videoClip(0, 2, 3);
        cb.path = b;
        cb.hasAudio = false;
        cb.color.saturation = -100;
        cb.fit = FitMode::Fill;
        VideoClip ci;
        ci.id = "img";
        ci.path = img;
        ci.kind = MediaKind::Image;
        ci.out = 1.5;
        ci.speed = 1;
        p.video << ca << cb << ci;
        TextClip t;
        t.id = "t";
        t.text = "Bonjour";
        t.start = 0.2;
        t.duration = 2;
        p.texts << t;
        AudioClip m;
        m.id = "m";
        m.path = music;
        m.sourceDuration = 6;
        m.start = 1;
        m.out = 6;
        m.volume = 0.5;
        m.fadeIn = 0.5;
        m.fadeOut = 0.5;
        p.audio << m;
        QVERIFY(close(p.videoDuration(), 5.0));

        ExportSettings s;
        s.shortSide = 360;
        const QString out = dir.filePath("out.mp4");
        double duration = 0;
        QString err;
        const QStringList args = render::exportArguments(p, s, dir.path(), out, &duration, &err);
        QVERIFY2(!args.isEmpty(), qPrintable(err));
        QVERIFY(runFfmpeg(QStringList{"-loglevel", "error"} + args, nullptr, dir.path()));

        const MediaInfo info = probe(out);
        QVERIFY(info.valid);
        QCOMPARE(info.width, 640);
        QCOMPARE(info.height, 360);
        QVERIFY(info.hasAudio);
        QVERIFY2(std::abs(info.duration - 5.0) < 0.15, qPrintable(QString::number(info.duration)));

        // Image à t = 3 s : dans le clip B passé en noir et blanc.
        QByteArray raw;
        QVERIFY(runFfmpeg({"-loglevel", "error", "-ss", "3", "-i", out, "-frames:v", "1", "-f", "rawvideo",
                           "-pix_fmt", "rgb24", "pipe:1"},
                          &raw));
        QCOMPARE(raw.size(), 640 * 360 * 3);
        int colorful = 0;
        for (int i = 0; i < raw.size(); i += 3 * 97) {
            const int r = uchar(raw[i]), g = uchar(raw[i + 1]), bl = uchar(raw[i + 2]);
            colorful += std::max({std::abs(r - g), std::abs(g - bl), std::abs(r - bl)}) > 24;
        }
        QVERIFY2(colorful < 20, qPrintable(QString::number(colorful)));

        // Image à t = 4.5 s : l'image rouge.
        QVERIFY(runFfmpeg({"-loglevel", "error", "-ss", "4.5", "-i", out, "-frames:v", "1", "-vf", "crop=2:2:320:180",
                           "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"},
                          &raw));
        QVERIFY(uchar(raw[0]) > 180 && uchar(raw[1]) < 80);

        // Aperçu sonore à partir de 1 s : 4 s de PCM stéréo 16 bits.
        const QStringList audioArgs = render::audioPreviewArguments(p, 1.0, &err);
        QVERIFY2(!audioArgs.isEmpty(), qPrintable(err));
        QVERIFY(runFfmpeg(audioArgs, &raw));
        const double seconds = raw.size() / (4.0 * render::kAudioRate);
        QVERIFY2(std::abs(seconds - 4.0) < 0.1, qPrintable(QString::number(seconds)));

        // Aperçu vidéo d'un clip : une image brute exactement.
        QVERIFY(runFfmpeg(render::clipFrameArguments(p.video[1], QSize(320, 180), 25, 1.0, true), &raw));
        QCOMPARE(raw.size(), 320 * 180 * 4);
    }

    // ----- Zooms animés -----

    void zoomEvaluatesKeyframes()
    {
        ZoomKey a;
        a.time = 0;
        a.scale = 1;
        a.ease = ZoomEase::Linear;
        ZoomKey b;
        b.time = 2;
        b.scale = 2;
        b.center = QPointF(1, 0.5);
        QVector<ZoomKey> keys{b, a}; // dans le désordre : normalize trie
        zoom::normalize(keys);
        QCOMPARE(keys.first().time, 0.0);
        QVERIFY(close(zoom::evaluate(keys, -1).scale, 1));
        QVERIFY(close(zoom::evaluate(keys, 1).scale, 1.5));
        QVERIFY(close(zoom::evaluate(keys, 1).center.x(), 0.75));
        QVERIFY(close(zoom::evaluate(keys, 5).scale, 2));
        // Le cadre reste dans l'image même en visant le bord.
        const QRectF r = zoom::sourceRect(zoom::evaluate(keys, 2));
        QVERIFY(close(r.width(), 0.5));
        QVERIFY(close(r.right(), 1.0));
        QVERIFY(close(r.top(), 0.25));
        // Courbes : bornes respectées et monotones.
        for (const zoom::EaseKind &e : zoom::eases()) {
            QVERIFY(close(zoom::ease(e.id, 0), 0));
            QVERIFY(close(zoom::ease(e.id, 1), 1));
            double prev = 0;
            for (int i = 0; i <= 20; ++i) {
                const double v = zoom::ease(e.id, i / 20.0);
                QVERIFY(v >= prev - 1e-9);
                prev = v;
            }
        }
        QVERIFY(!zoom::isActive({}));
        QVERIFY(zoom::filter({}, 30).isEmpty());
    }

    void zoomPresetsAreValid()
    {
        for (const zoom::Preset &pr : zoom::presets()) {
            for (const double len : {0.3, 3.0, 60.0}) {
                const QVector<ZoomKey> keys = zoom::makePreset(pr.id, len, 70, QPointF(0.3, 0.6));
                QVERIFY2(keys.size() >= 2, qPrintable(pr.id));
                QVERIFY2(keys.size() <= zoom::kMaxKeys, qPrintable(pr.id));
                QVERIFY2(zoom::isActive(keys), qPrintable(pr.id));
                for (int i = 0; i < keys.size(); ++i) {
                    QVERIFY(keys[i].time >= 0 && keys[i].time <= len + 1e-9);
                    QVERIFY(keys[i].scale >= zoom::kMinScale && keys[i].scale <= zoom::kMaxScale);
                    if (i > 0)
                        QVERIFY(keys[i].time > keys[i - 1].time);
                }
            }
        }
        // Le zoom sur un point finit centré sur ce point.
        const QVector<ZoomKey> focus = zoom::makePreset("focus", 4, 100, QPointF(0.2, 0.8));
        QCOMPARE(focus.last().center, QPointF(0.2, 0.8));
        QVERIFY(focus.last().scale > 2);
    }

    void zoomKeysRoundTripThroughJson()
    {
        EditProject p;
        VideoClip c = videoClip(0, 4);
        c.zoomKeys = zoom::makePreset("in_out", 4, 50, QPointF(0.4, 0.4));
        c.zoomKeys[0].ease = ZoomEase::EaseOut;
        p.video << c;
        const EditProject back = EditProject::fromJson(p.toJson());
        QCOMPARE(back.video.first().zoomKeys.size(), c.zoomKeys.size());
        QVERIFY(back.video.first().zoomKeys == c.zoomKeys);
        QVERIFY(back == p);
    }

    void zoomPreviewMatchesExport()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        QTemporaryDir dir;
        const QSize size(160, 90);
        const QImage src = testImage(size).convertToFormat(QImage::Format_RGB888);
        const QString png = dir.filePath("src.png");
        QVERIFY(src.save(png));
        ZoomKey a;
        a.center = QPointF(0.3, 0.4);
        a.ease = ZoomEase::Smooth;
        ZoomKey b;
        b.time = 1;
        b.scale = 2.2;
        b.center = QPointF(0.8, 0.7);
        b.ease = ZoomEase::EaseOut;
        ZoomKey c;
        c.time = 1.6;
        c.scale = 1.4;
        c.center = QPointF(0.5, 0.5);
        const QVector<ZoomKey> keys{a, b, c};
        const QString f = zoom::filter(keys, 10);
        QVERIFY(!f.isEmpty());
        for (const int frame : {0, 4, 7, 10, 13, 19}) {
            QByteArray raw;
            QVERIFY2(runFfmpeg({"-hide_banner", "-loglevel", "error", "-loop", "1", "-framerate", "10", "-t", "2",
                                "-i", png, "-filter_complex",
                                QStringLiteral("[0:v]format=gbrp,%1,trim=start_frame=%2,format=rgb24[out]").arg(f).arg(frame),
                                "-map", "[out]", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"},
                               &raw),
                     qPrintable(f));
            QCOMPARE(raw.size(), size.width() * size.height() * 3);
            const QImage exported(reinterpret_cast<const uchar *>(raw.constData()), size.width(), size.height(),
                                  size.width() * 3, QImage::Format_RGB888);
            QImage preview = src.convertToFormat(QImage::Format_RGBX8888);
            zoom::apply(preview, keys, frame / 10.0);
            const double diff = meanDiff(preview, exported);
            QVERIFY2(diff < 10, qPrintable(QStringLiteral("image %1 : écart moyen %2").arg(frame).arg(diff)));
        }
    }

    // ----- Sous-titres -----

    void srtRoundTrip()
    {
        QCOMPARE(subtitles::srtTime(3723.456), QStringLiteral("01:02:03,456"));
        TextClip a;
        a.text = "Bonjour à tous";
        a.start = 1.2;
        a.duration = 1.5;
        TextClip b;
        b.text = "Deuxième ligne\net suite";
        b.start = 3;
        b.duration = 2.25;
        const QString srt = subtitles::toSrt({b, a});
        QVERIFY(srt.startsWith("1\n00:00:01,200 --> 00:00:02,700\nBonjour à tous\n\n2\n"));
        const QVector<TextClip> back = subtitles::fromSrt(srt);
        QCOMPARE(back.size(), 2);
        QCOMPARE(back[0].text, a.text);
        QCOMPARE(back[1].text, b.text);
        QVERIFY(close(back[1].start, 3));
        QVERIFY(close(back[1].duration, 2.25));
        // WebVTT simple, fins de ligne Windows et balises.
        const QVector<TextClip> vtt = subtitles::fromSrt(
            "WEBVTT\r\n\r\n00:01.500 --> 00:03.000\r\n<i>Salut</i>\r\n\r\nbad --> block\r\nx\r\n");
        QCOMPARE(vtt.size(), 1);
        QCOMPARE(vtt[0].text, QStringLiteral("Salut"));
        QVERIFY(close(vtt[0].start, 1.5));
        QString err;
        QVERIFY(subtitles::fromSrt("rien", &err).isEmpty());
        QVERIFY(!err.isEmpty());
    }

    void cuesFromRecognizedSegments()
    {
        QVector<subtitles::Segment> segs;
        segs.append({0.0, 4.0, "  Bonjour et bienvenue dans cette vidéo consacrée au montage  "});
        segs.append({4.1, 4.3, "Oui."});
        segs.append({6.0, 7.0, "[Musique]"});
        segs.append({8.0, 9.0, "Fin"});
        subtitles::CueOptions opt;
        opt.maxChars = 24;
        const QVector<TextClip> cues = subtitles::cuesFromSegments(segs, opt);
        QVERIFY(cues.size() >= 4);
        for (int i = 0; i < cues.size(); ++i) {
            QVERIFY2(cues[i].text.size() <= 24 + 6, qPrintable(cues[i].text));
            QVERIFY(cues[i].duration >= EditProject::kMinClip);
            if (i > 0)
                QVERIFY(cues[i].start >= cues[i - 1].end() - 1e-9);
            QVERIFY(!cues[i].text.contains("Musique"));
        }
        // Le premier segment est découpé au prorata du texte, sans perdre de mots.
        QString joined;
        for (const TextClip &c : cues)
            if (c.start < 4.0)
                joined += (joined.isEmpty() ? "" : " ") + c.text.simplified();
        QCOMPARE(joined, QStringLiteral("Bonjour et bienvenue dans cette vidéo consacrée au montage"));
        // « Oui. » trop court est allongé jusqu'à la durée minimale.
        bool found = false;
        for (const TextClip &c : cues)
            if (c.text == "Oui.") {
                found = true;
                QVERIFY(c.duration >= 0.59);
            }
        QVERIFY(found);
        QCOMPARE(subtitles::wrapLines("un deux trois quatre cinq six", 12), QStringLiteral("un deux trois\nquatre cinq six"));
        QCOMPARE(subtitles::wrapLines("court", 12), QStringLiteral("court"));
    }

    void subtitlesInProject()
    {
        EditProject p;
        p.video << videoClip(0, 6);
        TextClip a;
        a.id = "a";
        a.text = "un deux trois quatre";
        a.start = 1;
        a.duration = 2;
        TextClip b;
        b.id = "b";
        b.text = "cinq";
        b.start = 2.5; // chevauche a
        b.duration = 1;
        p.subtitles << b << a;
        p.subtitleStyle = subtitles::styles().at(1).look;
        p.sanitize();
        QCOMPARE(p.subtitles[0].id, QStringLiteral("a"));
        QVERIFY(close(p.subtitles[0].end(), 2.5));
        // La réplique stylée garde son texte et prend l'apparence commune.
        const TextClip styled = p.styledSubtitle(0);
        QCOMPARE(styled.text, a.text);
        QVERIFY(styled.background);
        // Coupure au milieu : les mots sont partagés.
        const QString id = p.splitSubtitle("a", 1.75);
        QVERIFY(!id.isEmpty());
        QCOMPARE(p.subtitles.size(), 3);
        QCOMPARE(p.subtitles[0].text + " " + p.subtitles[1].text, a.text);
        // Enregistrement et relecture.
        const EditProject back = EditProject::fromJson(p.toJson());
        QCOMPARE(back.subtitles.size(), 3);
        QCOMPARE(back.subtitles[1].text, p.subtitles[1].text);
        QVERIFY(back.subtitleStyle.background);
        QVERIFY(back == p);
        // Un ancien projet sans sous-titres garde le style par défaut.
        QJsonObject old = p.toJson();
        old.remove("subtitles");
        old.remove("subtitleStyle");
        const EditProject legacy = EditProject::fromJson(old);
        QVERIFY(legacy.subtitles.isEmpty());
        QCOMPARE(legacy.subtitleStyle.position, EditProject::defaultSubtitleStyle().position);
    }

    void speechRecognitionHandlesMissingModel()
    {
        RecognitionOptions o;
        o.modelPath = QStringLiteral("/nexiste/pas/ggml-base.bin");
        const RecognitionResult r = transcribe(QVector<float>(16000, 0.0f), o);
        QVERIFY(!r.error.isEmpty());
        QVERIFY(r.segments.isEmpty());
        QVERIFY(!subtitles::models().isEmpty());
        for (const subtitles::Model &m : subtitles::models())
            QVERIFY(m.url().startsWith("https://huggingface.co/"));
        QCOMPARE(subtitles::languages().first().code, QString());
#ifdef MULTITONIC_HAS_WHISPER
        QVERIFY(SpeechRecognizer::isAvailable());
#endif
        // Transcription réelle si un modèle est fourni (MULTITONIC_WHISPER_MODEL + MULTITONIC_WHISPER_WAV).
        const QString model = qEnvironmentVariable("MULTITONIC_WHISPER_MODEL");
        const QString wav = qEnvironmentVariable("MULTITONIC_WHISPER_WAV");
        if (model.isEmpty() || wav.isEmpty() || !ffmpeg::isAvailable())
            return;
        QByteArray raw;
        QVERIFY(runFfmpeg({"-loglevel", "error", "-i", wav, "-f", "f32le", "-ac", "1", "-ar", "16000", "pipe:1"}, &raw));
        QVector<float> pcm(raw.size() / 4);
        memcpy(pcm.data(), raw.constData(), size_t(pcm.size()) * 4);
        o.modelPath = model;
        o.language = qEnvironmentVariable("MULTITONIC_WHISPER_LANG");
        int last = -1;
        const RecognitionResult real = transcribe(pcm, o, [&last](int v) { last = v; });
        QVERIFY2(real.error.isEmpty(), qPrintable(real.error));
        QVERIFY(!real.segments.isEmpty());
        QString all;
        for (const subtitles::Segment &s : real.segments)
            all += s.text + " ";
        qInfo().noquote() << "Transcription :" << all << "langue" << real.language << "progression" << last;
    }

    void exportsZoomAndSubtitles()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg absent");
        QTemporaryDir dir;
        const QString a = dir.filePath("a.mp4");
        QVERIFY(runFfmpeg({"-y", "-loglevel", "error", "-f", "lavfi", "-i", "color=c=0x204080:size=320x180:rate=25:duration=3",
                           "-f", "lavfi", "-i", "sine=frequency=300:duration=3", "-c:v", "libx264", "-preset",
                           "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", a}));
        EditProject p;
        p.fps = 25;
        VideoClip c = videoClip(0, 3, 3);
        c.path = a;
        c.zoomKeys = zoom::makePreset("punch_in", 3, 60, QPointF(0.3, 0.3));
        p.video << c;
        TextClip s1;
        s1.id = "s1";
        s1.text = "Premier sous-titre";
        s1.start = 0.5;
        s1.duration = 1;
        TextClip s2;
        s2.id = "s2";
        s2.text = "Second";
        s2.start = 2;
        s2.duration = 0.6;
        p.subtitles << s1 << s2;
        p.subtitleStyle = subtitles::styles().at(3).look; // animé (pop)
        p.subtitleStyle.color = Qt::white;
        ExportSettings st;
        st.shortSide = 180;
        const QString out = dir.filePath("out.mp4");
        QString err;
        double duration = 0;
        const QStringList args = render::exportArguments(p, st, dir.path(), out, &duration, &err);
        QVERIFY2(!args.isEmpty(), qPrintable(err));
        QVERIFY(args.join(' ').contains("subtitles.ffconcat"));
        QVERIFY(args.join(' ').contains("perspective"));
        QVERIFY(runFfmpeg(QStringList{"-loglevel", "error"} + args, nullptr, dir.path()));
        const MediaInfo info = probe(out);
        QVERIFY(info.valid);
        QVERIFY2(std::abs(info.duration - 3.0) < 0.15, qPrintable(QString::number(info.duration)));

        // Pixels clairs dans la zone des sous-titres pendant une réplique, aucun en dehors.
        auto brightAt = [&](double t) {
            QByteArray raw;
            if (!runFfmpeg({"-loglevel", "error", "-ss", QString::number(t), "-i", out, "-frames:v", "1", "-f",
                            "rawvideo", "-pix_fmt", "rgb24", "pipe:1"},
                           &raw))
                return -1;
            int n = 0;
            for (int i = 0; i + 2 < raw.size(); i += 3)
                n += uchar(raw[i]) > 200 && uchar(raw[i + 1]) > 200 && uchar(raw[i + 2]) > 200;
            return n;
        };
        QVERIFY2(brightAt(1.0) > 50, "sous-titre 1 absent");
        QVERIFY2(brightAt(2.3) > 20, "sous-titre 2 absent");
        QCOMPARE(brightAt(1.75), 0);

        // Son pour la reconnaissance : mono 16 kHz, flottants, toute la durée.
        QByteArray pcm;
        const QStringList speech = render::speechAudioArguments(p, &err);
        QVERIFY2(!speech.isEmpty(), qPrintable(err));
        QVERIFY(runFfmpeg(speech, &pcm));
        const double seconds = pcm.size() / (4.0 * 16000);
        QVERIFY2(std::abs(seconds - 3.0) < 0.1, qPrintable(QString::number(seconds)));
    }
};

QTEST_MAIN(TestEditor)
#include "tst_editor.moc"
