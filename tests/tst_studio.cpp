// Tests du studio de diffusion : réglages, lignes de commande FFmpeg, géométrie, composition,
// transitions, filtres vidéo, DSP audio, mixeur, et (si FFmpeg est présent) un enregistrement
// et une diffusion RTMP réels vers un serveur local.

#include "core/FFmpeg.h"
#include "tools/studio/AudioDsp.h"
#include "tools/studio/AudioMixer.h"
#include "tools/studio/Compositor.h"
#include "tools/studio/OutputArgs.h"
#include "tools/studio/Outputs.h"
#include "tools/studio/Scene.h"
#include "tools/studio/Source.h"
#include "tools/studio/StudioModel.h"
#include "tools/studio/StudioPage.h"
#include "tools/studio/StudioSettings.h"
#include "tools/studio/StudioSettingsDialog.h"
#include "tools/studio/VideoFilters.h"

#include <QtMath>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace mt;
using namespace mt::studio;

namespace {

// Source audio de test : pousse un signal connu dans son tampon.
class ToneSource : public Source
{
public:
    explicit ToneSource(const QString &id) : Source(id, QStringLiteral("audio_in")) {}
    void feed(float left, float right, int frames)
    {
        std::vector<float> buf(size_t(frames) * 2);
        for (int i = 0; i < frames; ++i) {
            buf[size_t(i) * 2] = left;
            buf[size_t(i) * 2 + 1] = right;
        }
        pushAudio(buf.data(), frames);
    }
};

std::shared_ptr<Source> colorSource(const QString &id, const QColor &c, const QSize &size)
{
    std::shared_ptr<Source> s(Source::create(QStringLiteral("color"), id));
    s->setSettings({{"color", c.name(QColor::HexArgb)}, {"width", size.width()}, {"height", size.height()}});
    s->start();
    return s;
}

QJsonObject probe(const QString &file)
{
    QProcess p;
    p.start(ffmpeg::ffprobePath(), ffmpeg::probeArguments(file));
    p.waitForFinished(30000);
    return QJsonDocument::fromJson(p.readAllStandardOutput()).object();
}

float sampleAt(const QByteArray &track, int index)
{
    return reinterpret_cast<const float *>(track.constData())[index];
}

} // namespace

class TestStudio : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    // ---------------------------------------------------------------- réglages
    void settingsRoundTrip()
    {
        StudioSettings s = StudioSettings::defaults();
        s.stream.service = QStringLiteral("youtube");
        s.stream.key = QStringLiteral("abcd-efgh");
        s.stream.video.encoder = QStringLiteral("nvenc_h264");
        s.stream.video.bitrateKbps = 4500;
        s.record.format = QStringLiteral("mp4");
        s.record.tracksMask = 0x5;
        s.video.output = QSize(1280, 720);
        s.video.fpsNum = 60000;
        s.video.fpsDen = 1001;
        s.audio.sampleRate = 44100;
        s.hotkeys.insert(QStringLiteral("stream.start"), QStringLiteral("Ctrl+F9"));
        const StudioSettings r = StudioSettings::fromMap(s.toMap());
        QCOMPARE(r.stream.service, s.stream.service);
        QCOMPARE(r.stream.key, s.stream.key);
        QCOMPARE(r.stream.video.encoder, s.stream.video.encoder);
        QCOMPARE(r.stream.video.bitrateKbps, 4500);
        QCOMPARE(r.record.format, QStringLiteral("mp4"));
        QCOMPARE(r.record.tracksMask, 0x5);
        QCOMPARE(r.video.output, QSize(1280, 720));
        QVERIFY(qAbs(r.video.fps() - 59.94) < 0.01);
        QCOMPARE(r.audio.sampleRate, 44100);
        QCOMPARE(r.hotkeys.value(QStringLiteral("stream.start")), QStringLiteral("Ctrl+F9"));
    }

    void filenamePattern()
    {
        const QDateTime when(QDate(2026, 12, 3), QTime(15, 4, 5));
        QCOMPARE(formatFilename(QStringLiteral("%Y-%m-%d %H-%M-%S"), when), QStringLiteral("2026-12-03 15-04-05"));
    }

    // --------------------------------------------------------------- services
    void streamUrls()
    {
        StreamSettings st;
        st.service = QStringLiteral("twitch");
        st.key = QStringLiteral("live_123456_secret");
        QCOMPARE(streamUrl(st), QStringLiteral("rtmp://live.twitch.tv/app/live_123456_secret"));
        const QString masked = maskedStreamUrl(st);
        QVERIFY(!masked.contains(QStringLiteral("secret")));
        QVERIFY(masked.startsWith(QStringLiteral("rtmp://live.twitch.tv/app/liv")));

        st.service = QStringLiteral("custom");
        st.server = QStringLiteral("rtmp://example.org/live/{stream_key}?x=1");
        st.key = QStringLiteral("k");
        QCOMPARE(streamUrl(st), QStringLiteral("rtmp://example.org/live/k?x=1"));

        st.server = QStringLiteral("rtmp://example.org/live");
        st.useAuth = true;
        st.username = QStringLiteral("me");
        st.password = QStringLiteral("pw");
        QVERIFY(streamUrl(st).contains(QStringLiteral("me:pw@example.org")));
        QVERIFY(!maskedStreamUrl(st).contains(QStringLiteral(":pw@")));

        QVERIFY(findService(QStringLiteral("youtube")));
        QVERIFY(findService(QStringLiteral("kick")));
    }

    void twitchIngests()
    {
        const QByteArray json =
            "{\"ingests\":["
            "{\"name\":\"EU: Paris, FR\",\"url_template\":\"rtmp://cdg.contribute.live-video.net/app/{stream_key}\"},"
            "{\"name\":\"vide\",\"url_template\":\"\"}]}";
        const auto servers = parseTwitchIngests(json);
        QCOMPARE(servers.size(), 1);
        QCOMPARE(servers.first().name, QStringLiteral("EU: Paris, FR"));
        StreamSettings st;
        st.service = QStringLiteral("twitch");
        st.server = servers.first().url;
        st.key = QStringLiteral("abc");
        QCOMPARE(streamUrl(st), QStringLiteral("rtmp://cdg.contribute.live-video.net/app/abc"));
    }

    // -------------------------------------------------------------- encodeurs
    void encoderListParse()
    {
        const QByteArray out = " V....D libx264              libx264 H.264\n"
                               " V....D h264_nvenc           NVIDIA NVENC H.264 encoder\n"
                               " A....D aac                  AAC\n";
        const QSet<QString> ids = EncoderCatalog::parseEncoderList(out);
        QVERIFY(ids.contains(QStringLiteral("x264")));
        QVERIFY(ids.contains(QStringLiteral("nvenc_h264")));
        QVERIFY(!ids.contains(QStringLiteral("nvenc_hevc")));
        for (const EncoderInfo &e : EncoderCatalog::forStreaming())
            QCOMPARE(e.codec, QStringLiteral("h264"));
    }

    void encoderArgs_data()
    {
        QTest::addColumn<QString>("encoder");
        QTest::addColumn<QString>("rc");
        QTest::addColumn<bool>("streaming");
        QTest::addColumn<QStringList>("expect");
        QTest::newRow("x264 cbr") << "x264" << "CBR" << true
                                  << QStringList{"libx264", "-minrate", "6000k", "nal-hrd=cbr", "-g", "60"};
        QTest::newRow("x264 crf record") << "x264" << "CRF" << false << QStringList{"-crf", "23"};
        QTest::newRow("x264 crf stream→cbr") << "x264" << "CRF" << true << QStringList{"-minrate", "6000k"};
        QTest::newRow("nvenc cbr") << "nvenc_h264" << "CBR" << true << QStringList{"h264_nvenc", "-rc", "cbr", "ll"};
    }

    void encoderArgs()
    {
        QFETCH(QString, encoder);
        QFETCH(QString, rc);
        QFETCH(bool, streaming);
        QFETCH(QStringList, expect);
        EncoderSettings e;
        e.encoder = encoder;
        e.rateControl = rc;
        VideoSettings v;
        const QStringList a = videoEncoderArgs(e, v, streaming);
        for (const QString &x : expect)
            QVERIFY2(a.contains(x) || a.join(' ').contains(x), qPrintable(x + " absent de : " + a.join(' ')));
        if (rc == QLatin1String("CRF") && streaming)
            QVERIFY(!a.contains(QStringLiteral("-crf")));
    }

    void outputPlans()
    {
        EncoderCatalog::setAvailable({QStringLiteral("x264")});
        StudioSettings s = StudioSettings::defaults();
        s.video.output = QSize(1280, 720);

        // Diffusion sans clé : refusée avec un message.
        s.stream.service = QStringLiteral("twitch");
        s.stream.key.clear();
        QVERIFY(!planStream(s, QStringLiteral("tcp://127.0.0.1:1")).ok());

        s.stream.key = QStringLiteral("live_secret");
        const OutputPlan st = planStream(s, QStringLiteral("tcp://127.0.0.1:1"));
        QVERIFY2(st.ok(), qPrintable(st.error));
        QVERIFY(st.args.contains(QStringLiteral("flv")));
        QVERIFY(st.args.join(' ').contains(QStringLiteral("scale=1280:720")));
        QVERIFY(!st.displayTarget.contains(QStringLiteral("secret")));
        QCOMPARE(st.tracks.size(), 1);

        s.record.format = QStringLiteral("mkv");
        s.record.tracksMask = 0x3;
        const OutputPlan rec = planRecord(s, QStringLiteral("tcp://127.0.0.1:1"), QStringLiteral("/tmp/x.mkv"));
        QVERIFY2(rec.ok(), qPrintable(rec.error));
        QCOMPARE(rec.tracks, (QList<int>{1, 2}));
        QCOMPARE(rec.args.last(), QStringLiteral("/tmp/x.mkv"));

        // Multi-diffusion : un seul encodage, muxer « tee » vers chaque plateforme active.
        StreamDestination yt;
        yt.service = QStringLiteral("youtube");
        yt.key = QStringLiteral("yt-secret|key");
        StreamDestination fb;
        fb.service = QStringLiteral("facebook");
        fb.key = QStringLiteral("fb-secret");
        fb.enabled = false;
        StreamDestination srt;
        srt.service = QStringLiteral("custom");
        srt.name = QStringLiteral("Régie");
        srt.server = QStringLiteral("srt://10.0.0.2:9000?streamid=abc");
        s.stream.extraDestinations = {yt, fb, srt};
        const OutputPlan multi = planStream(s, QStringLiteral("tcp://127.0.0.1:1"));
        QVERIFY2(multi.ok(), qPrintable(multi.error));
        QCOMPARE(multi.destinations.size(), 3); // Facebook désactivé
        QCOMPARE(multi.destinations.at(0).name, QStringLiteral("Twitch"));
        QCOMPARE(multi.destinations.at(1).name, QStringLiteral("YouTube"));
        QCOMPARE(multi.destinations.at(2).name, QStringLiteral("Régie"));
        QCOMPARE(multi.args.count(QStringLiteral("-c:v")), 1);
        const int tee = multi.args.indexOf(QStringLiteral("tee"));
        QVERIFY(tee > 0 && multi.args.at(tee - 1) == QLatin1String("-f"));
        QVERIFY(multi.args.contains(QStringLiteral("+global_header")));
        const QString list = multi.args.last();
        QCOMPARE(list.count(QStringLiteral("onfail=ignore")), 3);
        QVERIFY(list.contains(QStringLiteral("[f=flv:flvflags=no_duration_filesize:onfail=ignore]rtmp://live.twitch.tv/app/live_secret")));
        QVERIFY(list.contains(QStringLiteral("rtmps://a.rtmps.youtube.com:443/live2/yt-secret\\|key")));
        QVERIFY(list.contains(QStringLiteral("[f=mpegts:onfail=ignore]srt://10.0.0.2:9000?streamid=abc")));
        QVERIFY(!multi.displayTarget.contains(QStringLiteral("secret")));
        QVERIFY(!multi.args.contains(QStringLiteral("fb-secret")));

        // Destination principale désactivée : seules les supplémentaires partent (une seule → FLV direct).
        s.stream.primaryEnabled = false;
        s.stream.extraDestinations = {yt};
        const OutputPlan only = planStream(s, QStringLiteral("tcp://127.0.0.1:1"));
        QVERIFY2(only.ok(), qPrintable(only.error));
        QCOMPARE(only.destinations.size(), 1);
        QVERIFY(!only.args.contains(QStringLiteral("tee")));
        QVERIFY(only.args.last().startsWith(QStringLiteral("rtmps://a.rtmps.youtube.com")));
        // Une destination supplémentaire sans clé est refusée en la nommant.
        yt.key.clear();
        s.stream.extraDestinations = {yt};
        const OutputPlan missing = planStream(s, QStringLiteral("tcp://127.0.0.1:1"));
        QVERIFY(!missing.ok());
        QVERIFY2(missing.error.contains(QStringLiteral("YouTube")), qPrintable(missing.error));
        s.stream.extraDestinations.clear();
        QVERIFY(!planStream(s, QStringLiteral("tcp://127.0.0.1:1")).ok()); // aucune destination
        s.stream.primaryEnabled = true;

        QCOMPARE(recordingExtension(QStringLiteral("fmp4")), QStringLiteral("mp4"));
        QCOMPARE(recordingExtension(QStringLiteral("ts")), QStringLiteral("ts"));
    }

    void multistreamHelpers()
    {
        QCOMPARE(teeEscape(QStringLiteral("rtmp://h/a|b'c\\d")), QStringLiteral("rtmp://h/a\\|b\\'c\\\\d"));
        QString why;
        QCOMPARE(parseTeeFailure(QStringLiteral("[tee @ 0x55d] Slave muxer #1 failed: Connection refused, continuing with 2/3 slaves."), &why), 1);
        QCOMPARE(why, QStringLiteral("Connection refused"));
        QCOMPARE(parseTeeFailure(QStringLiteral("[tee @ 0x1] Slave muxer #0 failed, aborting."), &why), 0);
        QCOMPARE(parseTeeFailure(QStringLiteral("frame=  10 fps=0.0")), -1);

        // Les destinations survivent à un aller-retour des réglages.
        StudioSettings s = StudioSettings::defaults();
        StreamDestination d;
        d.name = QStringLiteral("Seconde chaîne");
        d.service = QStringLiteral("kick");
        d.server = QStringLiteral("rtmps://x.example/app");
        d.key = QStringLiteral("sk_123");
        d.enabled = false;
        s.stream.extraDestinations = {d};
        s.stream.primaryEnabled = false;
        const StudioSettings back = StudioSettings::fromMap(s.toMap());
        QCOMPARE(back.stream.primaryEnabled, false);
        QCOMPARE(back.stream.extraDestinations.size(), 1);
        const StreamDestination &b = back.stream.extraDestinations.first();
        QCOMPARE(b.name, d.name);
        QCOMPARE(b.service, d.service);
        QCOMPARE(b.server, d.server);
        QCOMPARE(b.key, d.key);
        QCOMPARE(b.enabled, false);
        QVERIFY(back.stream.activeDestinations().isEmpty());
        QCOMPARE(StreamDestination().displayName(), QStringLiteral("YouTube"));
    }

    void progressParse()
    {
        OutputStats st;
        QVERIFY(!parseProgressLine("frame=120", st));
        QVERIFY(!parseProgressLine("fps=30.0", st));
        QVERIFY(!parseProgressLine("bitrate=5980.3kbits/s", st));
        QVERIFY(!parseProgressLine("total_size=3000000", st));
        QVERIFY(!parseProgressLine("drop_frames=2", st));
        QVERIFY(parseProgressLine("progress=continue", st));
        QCOMPARE(st.frames, 120);
        QCOMPARE(st.totalBytes, 3000000);
        QCOMPARE(st.dropFrames, 2);
        QVERIFY(qAbs(st.bitrateKbps - 5980.3) < 0.1);
    }

    // --------------------------------------------------------------- géométrie
    void geometry()
    {
        ItemTransform t;
        t.scale = QSizeF(0.5, 0.5);
        ItemGeometry g = computeGeometry(t, QSize(1920, 1080));
        QCOMPARE(g.box, QSizeF(960, 540));

        t = ItemTransform();
        t.cropLeft = 100;
        t.cropRight = 100;
        g = computeGeometry(t, QSize(1000, 500));
        QCOMPARE(g.sourceRect, QRect(100, 0, 800, 500));

        t = ItemTransform();
        t.boundsType = BoundsType::ScaleInner;
        t.bounds = QSizeF(1920, 1080);
        g = computeGeometry(t, QSize(1000, 1000));
        QCOMPARE(g.drawRect.size(), QSizeF(1080, 1080));
        QCOMPARE(g.drawRect.left(), 420.0);

        t = ItemTransform();
        t.pos = QPointF(100, 100);
        t.rotation = 90;
        g = computeGeometry(t, QSize(200, 100));
        // Rotation autour du centre du cadre (200, 150) : la boîte devient 100 × 200.
        const QRectF br = g.canvasBoundingRect();
        QVERIFY(qAbs(br.width() - 100) < 0.01 && qAbs(br.height() - 200) < 0.01);
        QVERIFY(qAbs(br.center().x() - 200) < 0.01 && qAbs(br.center().y() - 150) < 0.01);

        // Aller-retour JSON.
        t.flipH = true;
        t.cropTop = 7;
        QVERIFY(ItemTransform::fromMap(t.toMap()) == t);
    }

    // ------------------------------------------------------------- composition
    void compositorLayers()
    {
        auto red = colorSource(QStringLiteral("red"), Qt::red, QSize(1920, 1080));
        auto blue = colorSource(QStringLiteral("blue"), Qt::blue, QSize(960, 540));
        RenderState st;
        st.canvas = QSize(1920, 1080);
        RenderScene sc;
        RenderItem a;
        a.source = red;
        a.itemId = QStringLiteral("a");
        RenderItem b;
        b.source = blue;
        b.itemId = QStringLiteral("b");
        b.transform.pos = QPointF(960, 540);
        sc.items = {a, b};
        st.scenes.insert(QStringLiteral("s1"), sc);
        st.program = QStringLiteral("s1");

        const QImage img = renderScene(st, QStringLiteral("s1"), QSize(192, 108), 0);
        QCOMPARE(img.size(), QSize(192, 108));
        QCOMPARE(QColor(img.pixel(10, 10)), QColor(Qt::red));
        QCOMPARE(QColor(img.pixel(150, 90)), QColor(Qt::blue));

        // Scène imbriquée.
        std::shared_ptr<Source> nested(Source::create(QStringLiteral("scene"), QStringLiteral("n")));
        nested->setSettings({{"scene", QStringLiteral("s1")}});
        RenderScene outer;
        RenderItem n;
        n.source = nested;
        n.itemId = QStringLiteral("n");
        n.nestedScene = QStringLiteral("s1");
        outer.items = {n};
        st.scenes.insert(QStringLiteral("s2"), outer);
        const QImage img2 = renderScene(st, QStringLiteral("s2"), QSize(192, 108), 0);
        QCOMPARE(QColor(img2.pixel(150, 90)), QColor(Qt::blue));
    }

    void transitions()
    {
        QImage from(64, 36, QImage::Format_ARGB32_Premultiplied);
        from.fill(Qt::black);
        QImage to(64, 36, QImage::Format_ARGB32_Premultiplied);
        to.fill(Qt::white);
        TransitionSpec fade;
        fade.type = QStringLiteral("fade");
        const QImage half = blendTransition(from, to, fade, 0.5);
        QVERIFY(qAbs(qRed(half.pixel(10, 10)) - 128) <= 2);
        QCOMPARE(QColor(blendTransition(from, to, fade, 1.0).pixel(5, 5)), QColor(Qt::white));

        TransitionSpec cut;
        cut.type = QStringLiteral("cut");
        QCOMPARE(QColor(blendTransition(from, to, cut, 0.1).pixel(5, 5)), QColor(Qt::white));

        TransitionSpec slide;
        slide.type = QStringLiteral("slide");
        slide.direction = QStringLiteral("left");
        const QImage s = blendTransition(from, to, slide, 0.5);
        QCOMPARE(QColor(s.pixel(5, 18)), QColor(Qt::black));
        QCOMPARE(QColor(s.pixel(60, 18)), QColor(Qt::white));

        // Tous les types déclarés produisent une image de la bonne taille.
        for (const auto &t : transitionTypes()) {
            TransitionSpec sp;
            sp.type = t.id;
            QCOMPARE(blendTransition(from, to, sp, 0.3).size(), from.size());
        }
    }

    void chromaKey()
    {
        QImage img(16, 16, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(0, 255, 0));
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 8; ++x)
                img.setPixel(x, y, qRgb(200, 30, 40));
        FilterInstance f;
        f.type = QStringLiteral("chroma_key");
        f.settings = withDefaults(videoFilterProperties(f.type), {});
        const QImage out = applyVideoFilter(img, f, 0);
        QVERIFY(qAlpha(out.pixel(12, 8)) < 20);
        QVERIFY(qAlpha(out.pixel(2, 8)) > 240);

        FilterInstance cc;
        cc.type = QStringLiteral("color_correction");
        cc.settings = withDefaults(videoFilterProperties(cc.type), {});
        cc.settings.insert(QStringLiteral("opacity"), 50);
        const QImage half = applyVideoFilter(img, cc, 0);
        QVERIFY(qAbs(qAlpha(half.pixel(2, 2)) - 128) <= 3);
        // Tous les filtres s'appliquent sans planter.
        for (const auto &t : videoFilterTypes()) {
            FilterInstance x;
            x.type = t.id;
            x.settings = withDefaults(videoFilterProperties(t.id), {});
            QCOMPARE(applyVideoFilter(img, x, 0.5).size(), img.size());
        }
    }

    // --------------------------------------------------------------- audio DSP
    void audioRing()
    {
        AudioRing r(100);
        std::vector<float> in(2 * 60, 0.25f), out(2 * 80, 1.f);
        r.push(in.data(), 60);
        QCOMPARE(r.available(), 60);
        QCOMPARE(r.read(out.data(), 80), 60);
        QCOMPARE(out[0], 0.25f);
        QCOMPARE(out[2 * 70], 0.f); // le manque est complété par du silence
        r.push(in.data(), 60);
        r.trim(10);
        QCOMPARE(r.available(), 10);
    }

    void gainAndMeters()
    {
        QVERIFY(qAbs(dbToLinear(-6.f) - 0.501f) < 0.01f);
        QVERIFY(qAbs(linearToDb(0.5f) + 6.02f) < 0.05f);

        AudioFilterChain chain;
        FilterInstance g;
        g.id = QStringLiteral("g");
        g.type = QStringLiteral("gain");
        g.settings = {{"db", 6.0}};
        chain.update({g}, 48000);
        std::vector<float> buf(2 * 480, 0.25f);
        chain.process(buf.data(), 480);
        QVERIFY(qAbs(buf[100] - 0.25f * dbToLinear(6.f)) < 0.001f);

        LevelMeter m;
        std::vector<float> sine(2 * 4800);
        for (int i = 0; i < 4800; ++i)
            sine[size_t(i) * 2] = sine[size_t(i) * 2 + 1] = 0.5f * std::sin(2 * M_PI * 1000 * i / 48000.0);
        for (int k = 0; k < 20; ++k) // la moyenne efficace est lissée : on laisse converger
            m.process(sine.data(), 4800, 48000);
        const MeterLevels lv = m.levels(); // niveaux linéaires
        QVERIFY(qAbs(lv.peak[0] - 0.5f) < 0.01f);
        QVERIFY(qAbs(lv.rms[0] - 0.5f / std::sqrt(2.f)) < 0.01f);
    }

    void dynamics()
    {
        // Porte de bruit : un signal très faible est coupé.
        AudioFilterChain gate;
        FilterInstance f;
        f.id = QStringLiteral("gate");
        f.type = QStringLiteral("gate");
        f.settings = withDefaults(audioFilterProperties(f.type), {});
        gate.update({f}, 48000);
        std::vector<float> quiet(2 * 48000, 0.001f);
        gate.process(quiet.data(), 48000);
        QVERIFY(std::fabs(quiet[2 * 47000]) < 0.0002f);

        // Compresseur : un signal fort est réduit, un signal faible est conservé.
        AudioFilterChain comp;
        FilterInstance c;
        c.id = QStringLiteral("c");
        c.type = QStringLiteral("compressor");
        c.settings = withDefaults(audioFilterProperties(c.type), {});
        c.settings.insert(QStringLiteral("output"), 0);
        comp.update({c}, 48000);
        std::vector<float> loud(2 * 48000, 0.9f);
        comp.process(loud.data(), 48000);
        QVERIFY(loud[2 * 47000] < 0.6f);

        // Limiteur : jamais au-dessus du seuil.
        AudioFilterChain lim;
        FilterInstance l;
        l.id = QStringLiteral("l");
        l.type = QStringLiteral("limiter");
        l.settings = withDefaults(audioFilterProperties(l.type), {});
        l.settings.insert(QStringLiteral("threshold"), -6.0);
        lim.update({l}, 48000);
        std::vector<float> hot(2 * 48000, 1.0f);
        lim.process(hot.data(), 48000);
        QVERIFY(hot[2 * 47000] <= dbToLinear(-6.f) + 0.01f);

        // Tous les filtres audio se construisent.
        for (const auto &t : audioFilterTypes())
            QVERIFY2(createAudioFilter(t.id) != nullptr, qPrintable(t.id));
    }

    void mixerRouting()
    {
        auto a = std::make_shared<ToneSource>(QStringLiteral("a"));
        auto b = std::make_shared<ToneSource>(QStringLiteral("b"));
        auto c = std::make_shared<ToneSource>(QStringLiteral("c"));
        AudioParams pa;
        pa.tracks = 0x1;         // piste 1
        a->setAudioParams(pa);
        AudioParams pb;
        pb.tracks = 0x2;         // piste 2
        pb.volume = 0.5f;
        b->setAudioParams(pb);
        AudioParams pc;
        pc.tracks = 0x3;
        pc.muted = true;          // coupé : nulle part
        c->setAudioParams(pc);

        AudioMixer mixer;
        AudioSettings as;
        as.monitorDevice = QStringLiteral("disabled");
        mixer.configure(as);
        QList<std::shared_ptr<Source>> list{a, b, c};
        mixer.setProviders([&] { return list; }, [] { return QSet<QString>{"a", "b", "c"}; });

        QVector<QByteArray> last;
        connect(&mixer, &AudioMixer::audioBlock, this, [&](const QVector<QByteArray> &t, qint64) { last = t; });
        a->feed(0.2f, 0.2f, 480);
        b->feed(0.4f, 0.4f, 480);
        c->feed(0.9f, 0.9f, 480);
        mixer.processBlock(480);
        QCOMPARE(last.size(), kAudioTracks);
        QVERIFY(qAbs(sampleAt(last[0], 10) - 0.2f) < 1e-4f);
        QVERIFY(qAbs(sampleAt(last[1], 10) - 0.2f) < 1e-4f); // 0,4 × 0,5
        QCOMPARE(sampleAt(last[2], 10), 0.f);
        QVERIFY(qAbs(mixer.levels(QStringLiteral("a")).peak[0] - 0.2f) < 1e-3f);

        // Balance à gauche toute : le canal droit se tait.
        pa.balance = 0.f;
        a->setAudioParams(pa);
        a->feed(0.2f, 0.2f, 480);
        mixer.processBlock(480);
        QVERIFY(qAbs(sampleAt(last[0], 10) - 0.2f) < 1e-4f);
        QCOMPARE(sampleAt(last[0], 11), 0.f);

        // Source absente du programme : rien en sortie.
        mixer.setProviders([&] { return list; }, [] { return QSet<QString>{}; });
        a->feed(0.2f, 0.2f, 480);
        mixer.processBlock(480);
        QCOMPARE(sampleAt(last[0], 10), 0.f);
    }

    // ------------------------------------------------------------------ modèle
    void modelScenes()
    {
        QTemporaryDir dir;
        StudioModel m;
        m.setAutoSave(false);
        m.createDefaultCollection();
        const QString s1 = m.scenes().first().id;
        const QString s2 = m.addScene(QStringLiteral("Deuxième"));
        const QString itemId = m.addSource(s1, QStringLiteral("color"), QStringLiteral("Fond"), {{"color", "#ff112233"}});
        QVERIFY(m.item(s1, itemId));
        const QString src = m.item(s1, itemId)->sourceId;
        QVERIFY(m.addExistingSource(s2, src).size() > 0);
        QCOMPARE(m.referenceCount(src), 2);

        // Mode studio : la sélection change l'aperçu, pas le programme.
        m.selectScene(s1);
        m.finishTransition();
        m.setStudioMode(true);
        m.selectScene(s2);
        QCOMPARE(m.previewScene(), s2);
        QCOMPARE(m.programScene(), s1);
        TransitionSpec cut;
        cut.type = QStringLiteral("cut");
        m.transitionPreviewToProgram(cut);
        m.finishTransition();
        QCOMPARE(m.programScene(), s2);
        QCOMPARE(m.previewScene(), s1); // permutation après transition

        const QString path = dir.filePath(QStringLiteral("scenes.json"));
        QVERIFY(m.save(path));
        StudioModel m2;
        m2.setAutoSave(false);
        QVERIFY(m2.load(path));
        QCOMPARE(m2.scenes().size(), m.scenes().size());
        QVERIFY(m2.source(src));
        QCOMPARE(m2.source(src)->name(), QStringLiteral("Fond"));
    }

    // -------------------------------------------------------- sorties réelles
    void recordAndStream()
    {
        if (!ffmpeg::isAvailable())
            QSKIP("FFmpeg introuvable");
        EncoderCatalog::setAvailable({QStringLiteral("x264")});
        QTemporaryDir dir;
        StudioModel model;
        model.setAutoSave(false);
        model.setCanvasSize(QSize(640, 360));
        model.createDefaultCollection();
        const QString scene = model.scenes().first().id;
        model.addSource(scene, QStringLiteral("color"), QStringLiteral("Fond"), {{"color", "#ff2050a0"}});
        model.addSource(scene, QStringLiteral("text"), QStringLiteral("Titre"), {{"text", "Multitonic"}});
        model.selectScene(scene);
        model.finishTransition();

        AudioMixer mixer;
        AudioSettings as;
        as.desktop1 = as.mic1 = QStringLiteral("disabled");
        as.monitorDevice = QStringLiteral("disabled");
        mixer.configure(as);
        auto tone = std::make_shared<ToneSource>(QStringLiteral("tone"));
        mixer.setProviders([&] { return QList<std::shared_ptr<Source>>{tone}; }, [] { return QSet<QString>{"tone"}; });
        QTimer feeder;
        connect(&feeder, &QTimer::timeout, this, [&] {
            if (tone->audioRing()->available() < 9600)
                tone->feed(0.1f, -0.1f, 960);
        });
        feeder.start(10);

        RenderThread *render = model.renderThread();
        render->setFrameRate(30, 1);
        render->start();
        mixer.start();
        OutputManager out(render, &mixer);

        StudioSettings s = StudioSettings::defaults();
        s.video.base = s.video.output = QSize(640, 360);
        s.record.folder = dir.path();
        s.record.format = QStringLiteral("mkv");
        s.record.video.encoder = QStringLiteral("x264");
        s.record.video.rateControl = QStringLiteral("CRF");
        s.record.tracksMask = 0x3;

        QString err;
        QSignalSpy saved(&out, &OutputManager::recordingSaved);
        QVERIFY2(out.startRecord(s, &err), qPrintable(err));
        QTest::qWait(3000);
        QVERIFY(out.isActive(OutputManager::Record));
        out.stopRecord();
        QVERIFY(saved.wait(20000));
        const QString file = saved.first().first().toString();
        const QJsonObject info = probe(file);
        const QJsonArray streams = info.value("streams").toArray();
        int video = 0, audio = 0;
        for (const auto &v : streams) {
            const QJsonObject o = v.toObject();
            if (o.value("codec_type") == QLatin1String("video")) {
                ++video;
                QCOMPARE(o.value("width").toInt(), 640);
                QCOMPARE(o.value("codec_name").toString(), QStringLiteral("h264"));
            } else if (o.value("codec_type") == QLatin1String("audio")) {
                ++audio;
            }
        }
        QCOMPARE(video, 1);
        QCOMPARE(audio, 2); // deux pistes demandées
        const double duration = info.value("format").toObject().value("duration").toString().toDouble();
        QVERIFY2(duration > 2.0 && duration < 5.0, qPrintable(QString::number(duration)));

        // Diffusion RTMP vers un serveur FFmpeg local.
        QTcpServer probePort;
        QVERIFY(probePort.listen(QHostAddress::LocalHost));
        const quint16 port = probePort.serverPort();
        probePort.close();
        const QString received = dir.filePath(QStringLiteral("received.flv"));
        QProcess server;
        server.start(ffmpeg::ffmpegPath(),
                     {"-hide_banner", "-loglevel", "error", "-y", "-listen", "1", "-i",
                      QStringLiteral("rtmp://127.0.0.1:%1/live/testkey").arg(port), "-c", "copy", received});
        QVERIFY(server.waitForStarted());
        QTest::qWait(800);

        s.stream.service = QStringLiteral("custom");
        s.stream.server = QStringLiteral("rtmp://127.0.0.1:%1/live").arg(port);
        s.stream.key = QStringLiteral("testkey");
        s.stream.video.bitrateKbps = 1500;
        s.advanced.autoReconnect = false;
        QVERIFY2(out.startStream(s, &err), qPrintable(err));
        QTest::qWait(3000);
        QVERIFY(out.isActive(OutputManager::Stream));
        QVERIFY(out.stats(OutputManager::Stream).frames > 30);
        out.stopStream();
        QVERIFY(server.waitForFinished(20000));
        const QJsonObject rinfo = probe(received);
        QCOMPARE(rinfo.value("streams").toArray().size(), 2);
        const double rdur = rinfo.value("format").toObject().value("duration").toString().toDouble();
        QVERIFY2(rdur > 1.5, qPrintable(QString::number(rdur)));

        // Multi-diffusion réelle : deux serveurs RTMP locaux + une plateforme injoignable.
        // L'injoignable décroche sans couper les deux autres.
        auto freePort = [] {
            QTcpServer p;
            p.listen(QHostAddress::LocalHost);
            return p.serverPort();
        };
        const quint16 portA = freePort();
        const quint16 portB = freePort();
        const quint16 dead = freePort();
        const QString recvA = dir.filePath(QStringLiteral("a.flv"));
        const QString recvB = dir.filePath(QStringLiteral("b.flv"));
        QProcess serverA, serverB;
        serverA.start(ffmpeg::ffmpegPath(), {"-hide_banner", "-loglevel", "error", "-y", "-listen", "1", "-i",
                                             QStringLiteral("rtmp://127.0.0.1:%1/live/keyA").arg(portA), "-c", "copy", recvA});
        serverB.start(ffmpeg::ffmpegPath(), {"-hide_banner", "-loglevel", "error", "-y", "-listen", "1", "-i",
                                             QStringLiteral("rtmp://127.0.0.1:%1/live/keyB").arg(portB), "-c", "copy", recvB});
        QVERIFY(serverA.waitForStarted());
        QVERIFY(serverB.waitForStarted());
        QTest::qWait(800);
        s.stream.server = QStringLiteral("rtmp://127.0.0.1:%1/live").arg(portA);
        s.stream.key = QStringLiteral("keyA");
        StreamDestination b;
        b.name = QStringLiteral("Serveur B");
        b.service = QStringLiteral("custom");
        b.server = QStringLiteral("rtmp://127.0.0.1:%1/live").arg(portB);
        b.key = QStringLiteral("keyB");
        StreamDestination gone;
        gone.name = QStringLiteral("Injoignable");
        gone.service = QStringLiteral("custom");
        gone.server = QStringLiteral("rtmp://127.0.0.1:%1/live").arg(dead);
        gone.key = QStringLiteral("nokey");
        s.stream.extraDestinations = {b, gone};
        QVERIFY2(out.startStream(s, &err), qPrintable(err));
        QCOMPARE(out.destinations().size(), 3);
        QTest::qWait(3500);
        QVERIFY(out.isActive(OutputManager::Stream));
        QVERIFY(out.stats(OutputManager::Stream).frames > 30);
        const auto states = out.destinations();
        QCOMPARE(states.at(0).state, OutputManager::DestinationState::Live);
        QCOMPARE(states.at(1).state, OutputManager::DestinationState::Live);
        QCOMPARE(states.at(2).state, OutputManager::DestinationState::Failed);
        out.stopStream();
        QVERIFY(serverA.waitForFinished(20000));
        QVERIFY(serverB.waitForFinished(20000));
        for (const QString &f : {recvA, recvB}) {
            const QJsonObject mi = probe(f);
            QCOMPARE(mi.value("streams").toArray().size(), 2);
            const double d = mi.value("format").toObject().value("duration").toString().toDouble();
            QVERIFY2(d > 1.5, qPrintable(f + QLatin1Char(' ') + QString::number(d)));
        }

        feeder.stop();
        mixer.stop();
        render->stopRendering();
    }

    // -------------------------------------------------------------- interface
    void pageBuilds()
    {
        StudioPage page;
        page.resize(1500, 900);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY(page.model()->scenes().size() >= 1);
        QTest::qWait(300);
    }

    void settingsDialogKeepsDestinations()
    {
        StudioSettings s = StudioSettings::defaults();
        StreamDestination d;
        d.service = QStringLiteral("youtube");
        d.key = QStringLiteral("abcd");
        StreamDestination off;
        off.service = QStringLiteral("facebook");
        off.enabled = false;
        s.stream.extraDestinations = {d, off};
        s.stream.primaryEnabled = false;
        StudioSettingsDialog dlg(s, false);
        dlg.showPage(QStringLiteral("stream"));
        const StudioSettings back = dlg.settings();
        QCOMPARE(back.stream.primaryEnabled, false);
        QCOMPARE(back.stream.extraDestinations.size(), 2);
        QCOMPARE(back.stream.extraDestinations.at(0).key, QStringLiteral("abcd"));
        QCOMPARE(back.stream.extraDestinations.at(1).enabled, false);
    }
};

QTEST_MAIN(TestStudio)
#include "tst_studio.moc"
