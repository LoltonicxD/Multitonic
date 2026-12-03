#include "core/Format.h"
#include "core/MediaInfo.h"
#include "tools/converter/ConversionRunner.h"
#include "tools/converter/ConversionSettings.h"

#include <QtTest>

using namespace mt;

namespace {

const char *kProbeInterlaced = R"({
  "streams": [
    { "index": 0, "codec_name": "h264", "profile": "High", "codec_type": "video",
      "width": 1920, "height": 1080, "pix_fmt": "yuv420p", "field_order": "tt",
      "r_frame_rate": "25/1", "avg_frame_rate": "25/1", "disposition": { "attached_pic": 0 } },
    { "index": 1, "codec_name": "aac", "codec_type": "audio", "sample_rate": "48000", "channels": 2 }
  ],
  "format": { "format_name": "mov,mp4,m4a,3gp,3g2,mj2", "duration": "12.480000",
              "size": "15728640", "bit_rate": "10082461" }
})";

MediaInfo interlaced1080()
{
    return MediaInfo::fromProbeJson(kProbeInterlaced);
}

} // namespace

class TestCore : public QObject
{
    Q_OBJECT
private slots:
    void parsesProbeOutput()
    {
        const MediaInfo m = interlaced1080();
        QVERIFY(m.valid);
        QCOMPARE(m.width, 1920);
        QCOMPARE(m.height, 1080);
        QCOMPARE(m.fps, 25.0);
        QVERIFY(m.isInterlaced());
        QCOMPARE(m.scanLabel(), QStringLiteral("1080i"));
        QCOMPARE(m.videoCodec, QStringLiteral("h264"));
        QCOMPARE(m.audioCodec, QStringLiteral("aac"));
        QCOMPARE(m.channels, 2);
        QCOMPARE(m.size, qint64(15728640));
        QVERIFY(qAbs(m.duration - 12.48) < 1e-6);
    }

    void mediaInfoRoundTripsThroughJson()
    {
        const MediaInfo m = interlaced1080();
        const MediaInfo r = MediaInfo::fromJson(m.toJson());
        QCOMPARE(r.scanLabel(), m.scanLabel());
        QCOMPARE(r.fps, m.fps);
        QCOMPARE(r.size, m.size);
        QCOMPARE(r.audioCodec, m.audioCodec);
    }

    void invalidProbeIsNotValid()
    {
        QVERIFY(!MediaInfo::fromProbeJson("not json").valid);
        QVERIFY(!MediaInfo::fromProbeJson("{}").valid);
    }

    void formatsValues()
    {
        QCOMPARE(fmt::duration(65), QStringLiteral("1:05"));
        QCOMPARE(fmt::duration(3725), QStringLiteral("1:02:05"));
        QCOMPARE(fmt::rate(29.97), QStringLiteral("29.97"));
        QCOMPARE(fmt::rate(25), QStringLiteral("25"));
    }

    void deinterlaceAndScale()
    {
        ConversionSettings s;
        s.targetHeight = 720;
        s.scan = ConversionSettings::ScanMode::Progressive;
        s.frameRate = 50;
        const QStringList a = s.buildArguments("in.mov", "out.mp4", interlaced1080());
        const QString vf = a.at(a.indexOf("-vf") + 1);
        QCOMPARE(vf, QStringLiteral("bwdif=mode=send_frame:parity=auto:deint=all,fps=50,"
                                    "scale=-2:720:flags=lanczos,format=yuv420p"));
        QVERIFY(a.contains("libx264"));
        QVERIFY(!a.contains("+ilme+ildct"));
        QCOMPARE(a.first(), QStringLiteral("-hide_banner"));
        QCOMPARE(a.last(), QStringLiteral("out.mp4"));
        QCOMPARE(a.at(a.indexOf("-i") + 1), QStringLiteral("in.mov"));
    }

    void doubleRateDeinterlace()
    {
        ConversionSettings s;
        s.scan = ConversionSettings::ScanMode::ProgressiveDouble;
        const MediaInfo src = interlaced1080();
        QVERIFY(s.videoFilters(src).first().startsWith("bwdif=mode=send_field"));
        QCOMPARE(conversion::outputFrameRate(s, src), 50.0);
        QCOMPARE(s.suggestedFileName("/videos/clip.mts", src), QStringLiteral("clip_1080p50_h264.mp4"));
    }

    void interlacedOutput()
    {
        ConversionSettings s;
        s.scan = ConversionSettings::ScanMode::Interlaced;
        s.frameRate = 25;
        s.targetHeight = 1080;
        MediaInfo src;
        src.valid = src.hasVideo = true;
        src.width = 1920; src.height = 1080; src.fps = 50; src.fieldOrder = "progressive";
        const QStringList a = s.buildArguments("in.mp4", "out.mp4", src);
        const QString vf = a.at(a.indexOf("-vf") + 1);
        QVERIFY(vf.contains("fps=50"));       // 50 images progressives…
        QVERIFY(vf.contains("interlace=scan=tff"));  // …tissées en 25 images entrelacées
        QVERIFY(vf.indexOf("scale") < vf.indexOf("interlace"));
        QVERIFY(a.contains("+ilme+ildct"));
        QCOMPARE(s.suggestedFileName("in.mp4", src), QStringLiteral("in_1080i50_h264.mp4"));
    }

    void ntscRatesUseFractions()
    {
        ConversionSettings s;
        s.frameRate = 29.97;
        QVERIFY(s.videoFilters().contains("fps=30000/1001"));
        s.fpsMethod = ConversionSettings::FpsMethod::Interpolate;
        QVERIFY(s.videoFilters().first().startsWith("minterpolate=fps=30000/1001"));
    }

    void codecSpecificOptions()
    {
        ConversionSettings s;
        s.videoCodec = "libx265";
        s.container = "mp4";
        QStringList a = s.buildArguments("a", "b.mp4");
        QVERIFY(a.contains("hvc1"));
        QVERIFY(a.contains("-crf"));

        s.videoCodec = "prores_ks";
        s.container = "mov";
        a = s.buildArguments("a", "b.mov");
        QVERIFY(a.contains("-profile:v"));
        QVERIFY(a.at(a.indexOf("-vf") + 1).contains("yuv422p10le"));

        s.videoCodec = "copy";
        s.targetHeight = 720;
        a = s.buildArguments("a", "b.mov");
        QVERIFY(!a.contains("-vf"));
        QVERIFY(!s.warnings().isEmpty());
    }

    void audioOnlyContainer()
    {
        ConversionSettings s;
        s.container = "mp3";
        s.audioCodec = "libmp3lame";
        s.audioBitrateKbps = 320;
        const QStringList a = s.buildArguments("film.mkv", "film.mp3");
        QVERIFY(a.contains("-vn"));
        QVERIFY(a.contains("320k"));
        QCOMPARE(s.suggestedFileName("film.mkv"), QStringLiteral("film_mp3.mp3"));
        QVERIFY(s.warnings().isEmpty());
    }

    void webmWarnings()
    {
        ConversionSettings s;
        s.container = "webm";
        QCOMPARE(s.warnings().size(), 2);
        s.videoCodec = "libvpx-vp9";
        s.audioCodec = "libopus";
        QVERIFY(s.warnings().isEmpty());
    }

    void parsesProgressLines()
    {
        QCOMPARE(ConversionRunner::parseProgressTime("out_time_us=2500000"), 2.5);
        QCOMPARE(ConversionRunner::parseProgressTime("out_time_ms=1000000"), 1.0);
        QCOMPARE(ConversionRunner::parseProgressTime("out_time=00:01:02.500000"), 62.5);
        QCOMPARE(ConversionRunner::parseProgressTime("frame=12"), -1.0);
        QCOMPARE(ConversionRunner::parseProgressTime("out_time_us=N/A"), -1.0);
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "tst_core.moc"
