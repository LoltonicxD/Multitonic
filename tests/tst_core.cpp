#include "core/Format.h"
#include "core/MediaInfo.h"
#include "core/Platform.h"
#include "core/ToolRegistry.h"
#include "core/Theme.h"
#include "core/Updater.h"
#include "tools/converter/ConversionRunner.h"
#include "tools/converter/ConversionSettings.h"

#include <QDateTime>
#include <QSettings>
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
    void mobileToolSelection()
    {
        // Version téléphone : seuls les outils sans programme externe (FFmpeg, yt-dlp…) sont proposés.
        ToolRegistry::registerBuiltinTools();
        QStringList mobile;
        for (const auto &tool : ToolRegistry::instance().tools())
            if (tool->availableOnMobile())
                mobile << tool->id();
        mobile.sort();
        QCOMPARE(mobile, QStringList({"document", "fillkey", "photo", "regie", "resizer", "schema", "temptaff"}));
        QVERIFY(!platform::isMobile() || qEnvironmentVariableIntValue("MULTITONIC_MOBILE") == 1);
        QVERIFY(platform::canRunExternalTools());
        QCOMPARE(platform::fontScale(), 1.0);
    }

    void toolCategoriesAndSearch()
    {
        // Chaque outil est rangé dans une famille (aucun dans « Autres outils »).
        ToolRegistry::registerBuiltinTools();
        const auto &reg = ToolRegistry::instance();
        for (const auto &tool : reg.tools())
            QVERIFY2(ToolRegistry::categoryOf(tool->id()) != QLatin1String("other"), qPrintable(tool->id()));
        QCOMPARE(reg.toolsIn(QStringLiteral("audio")).size(), size_t(2));
        // Recherche sans tenir compte des majuscules ni des accents.
        QVERIFY(ToolRegistry::matches(*reg.find(QStringLiteral("editor")), QStringLiteral("MONTAGE")));
        QVERIFY(ToolRegistry::matches(*reg.find(QStringLiteral("photo")), QStringLiteral("editeur")));
        QVERIFY(ToolRegistry::matches(*reg.find(QStringLiteral("document")), QStringLiteral("pdf word")));
        QVERIFY(ToolRegistry::matches(*reg.find(QStringLiteral("audioconv")), QStringLiteral("audio")));
        QVERIFY(!ToolRegistry::matches(*reg.find(QStringLiteral("temptaff")), QStringLiteral("montage")));
    }

    void favoritesArePersisted()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_core"));
        QSettings().remove(QStringLiteral("home/favorites"));
        ToolRegistry::registerBuiltinTools();
        QVERIFY(ToolRegistry::favorites().isEmpty());
        ToolRegistry::setFavorite(QStringLiteral("temptaff"), true);
        ToolRegistry::setFavorite(QStringLiteral("editor"), true);
        ToolRegistry::setFavorite(QStringLiteral("editor"), true); // pas de doublon
        QCOMPARE(ToolRegistry::favorites(), QStringList({"temptaff", "editor"}));
        ToolRegistry::setFavorite(QStringLiteral("temptaff"), false);
        QCOMPARE(ToolRegistry::favorites(), QStringList({"editor"}));
        // Un identifiant inconnu (outil retiré) est ignoré.
        QSettings().setValue(QStringLiteral("home/favorites"), QStringList({"ancien-outil", "editor"}));
        QCOMPARE(ToolRegistry::favorites(), QStringList({"editor"}));
        QSettings().remove(QStringLiteral("home/favorites"));
    }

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

    void targetSizeComputesBitrate()
    {
        ConversionSettings s;
        s.targetSizeMB = 25;
        s.audioBitrateKbps = 128;
        MediaInfo src;
        src.valid = src.hasVideo = true;
        src.duration = 60;
        // 25 Mo sur 60 s ≈ 3495 kb/s au total, × 0,97, moins 128 kb/s d'audio.
        const int kbps = s.targetVideoBitrateKbps(src);
        QVERIFY(kbps > 3200 && kbps < 3300);
        const QStringList a = s.buildArguments("in.mp4", "out.mp4", src);
        QCOMPARE(a.at(a.indexOf("-b:v") + 1), QStringLiteral("%1k").arg(kbps));
        QVERIFY(!a.contains("-crf"));
        // Sans durée connue : retour au mode qualité constante.
        QVERIFY(s.buildArguments("in.mp4", "out.mp4").contains("-crf"));
    }

    void settingsRoundTripThroughJson()
    {
        ConversionSettings s;
        s.container = "mkv";
        s.videoCodec = "libx265";
        s.scan = ConversionSettings::ScanMode::ProgressiveDouble;
        s.frameRate = 59.94;
        s.targetSizeMB = 100;
        const ConversionSettings r = ConversionSettings::fromJson(s.toJson());
        QCOMPARE(r.buildArguments("a", "b.mkv", interlaced1080()), s.buildArguments("a", "b.mkv", interlaced1080()));
    }

    void comparesVersions()
    {
        QVERIFY(Updater::compareVersions("0.2.0", "0.1.0") > 0);
        QVERIFY(Updater::compareVersions("v0.10.0", "0.9.9") > 0);
        QCOMPARE(Updater::compareVersions("v1.2", "1.2.0"), 0);
        QVERIFY(Updater::compareVersions("1.0.0", "1.0.1") < 0);
    }

    void parsesGithubRelease()
    {
        const QByteArray json =
            "{\"tag_name\":\"v0.3.0\",\"body\":\"- Nouveau\",\"html_url\":\"https://example.org/r\","
            "\"assets\":[{\"name\":\"Multitonic-portable.zip\",\"browser_download_url\":\"https://x/zip\",\"size\":10},"
            "{\"name\":\"Multitonic-Android.apk\",\"browser_download_url\":\"https://x/apk\",\"size\":99},"
            "{\"name\":\"Multitonic-Setup.exe\",\"browser_download_url\":\"https://x/setup\",\"size\":42}]}";
        const Updater::Release r = Updater::parseRelease(json);
        QCOMPARE(r.version, QStringLiteral("0.3.0"));
        // L'APK Android publié à côté ne change rien à l'installeur Windows.
        QCOMPARE(r.installerUrl, QStringLiteral("https://x/setup"));
        QCOMPARE(r.installerSize, qint64(42));
        QCOMPARE(r.apkUrl, QStringLiteral("https://x/apk"));
    }

    void parsesReleaseRedirect()
    {
        // Repli quand l'API GitHub refuse : la page « releases/latest » redirige vers le tag.
        const Updater::Release r = Updater::releaseFromLatestUrl(
            QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/tag/v0.9.1"));
        QCOMPARE(r.version, QStringLiteral("0.9.1"));
        QCOMPARE(r.installerUrl,
                 QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/download/v0.9.1/Multitonic-Setup.exe"));
        QCOMPARE(r.pageUrl, QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/tag/v0.9.1"));
        // Pas encore de release : redirection vers la liste.
        QVERIFY(Updater::releaseFromLatestUrl(QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases"))
                    .version.isEmpty());
        // Messages lisibles, jamais un « server replied: » vide.
        const QString limited = Updater::describeError(403, QString(), "0",
                                                       QByteArray::number(QDateTime::currentSecsSinceEpoch() + 600));
        QVERIFY(limited.contains(QStringLiteral("10 minute")));
        QVERIFY(Updater::describeError(503, QString()).contains(QStringLiteral("503")));
        QVERIFY(Updater::describeError(403, QString()).contains(QStringLiteral("403")));
    }

    void updaterFollowsProduct()
    {
        // L'application TempTaff autonome cherche ses propres fichiers dans la même release.
        const QByteArray json =
            "{\"tag_name\":\"v0.16.0\",\"assets\":["
            "{\"name\":\"Multitonic-Setup.exe\",\"browser_download_url\":\"https://x/mt\",\"size\":1},"
            "{\"name\":\"TempTaff-Setup.exe\",\"browser_download_url\":\"https://x/tt\",\"size\":2},"
            "{\"name\":\"TempTaff-Android.apk\",\"browser_download_url\":\"https://x/tt-apk\",\"size\":3},"
            "{\"name\":\"Multitonic-Android.apk\",\"browser_download_url\":\"https://x/mt-apk\",\"size\":4}]}";
        QCOMPARE(Updater::parseRelease(json).installerUrl, QStringLiteral("https://x/mt"));
        Updater::setProduct(QStringLiteral("TempTaff"));
        const Updater::Release r = Updater::parseRelease(json);
        const Updater::Release web = Updater::releaseFromLatestUrl(
            QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/tag/v0.16.0"));
        Updater::setProduct(QStringLiteral("Multitonic"));
        QCOMPARE(r.installerUrl, QStringLiteral("https://x/tt"));
        QCOMPARE(r.installerSize, qint64(2));
        QCOMPARE(r.apkUrl, QStringLiteral("https://x/tt-apk"));
        QCOMPARE(web.installerUrl,
                 QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/download/v0.16.0/TempTaff-Setup.exe"));
        QCOMPARE(web.apkUrl,
                 QStringLiteral("https://github.com/LoltonicxD/Multitonic/releases/download/v0.16.0/TempTaff-Android.apk"));
    }

    void styleSheetsHaveNoUnresolvedVariables()
    {
        for (int mode : {0, 1}) {
            for (const auto &preset : theme::accentPresets()) {
                theme::Appearance a;
                a.mode = theme::Mode(mode);
                a.accent = preset.id;
                a.textSize = theme::TextSize::Large;
                a.compact = true;
                // apply() a besoin d'une QApplication : on vérifie seulement la feuille générée.
                const QString qss = theme::styleSheet(a);
                QVERIFY2(!qss.contains('@'), qPrintable(preset.id));
                QVERIFY(qss.contains("11.5pt")); // 10pt × 1,15
            }
        }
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
