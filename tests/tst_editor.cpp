#include "core/FFmpeg.h"
#include "core/MediaInfo.h"
#include "tools/editor/ColorGrade.h"
#include "tools/editor/ColorLut.h"
#include "tools/editor/EditProject.h"
#include "tools/editor/RenderGraph.h"
#include "tools/editor/TextRenderer.h"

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
        t.animation = TextAnimation::Pop;
        p.texts << t;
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
};

QTEST_MAIN(TestEditor)
#include "tst_editor.moc"
