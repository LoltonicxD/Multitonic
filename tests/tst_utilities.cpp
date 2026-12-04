// Tests des outils ajoutés en 0.10.0 : téléchargeur web, convertisseur audio,
// détourage et conversion de documents en PDF.
#include <QtTest>
#include <QRegularExpression>

#include "core/FFmpeg.h"
#include "core/ToolRegistry.h"
#include "core/Zip.h"
#include "tools/audioconv/AudioConvSettings.h"
#include "tools/document/DocConverter.h"
#include "tools/document/DocumentImport.h"
#include "tools/downloader/ImageScraper.h"
#include "tools/downloader/YtDlp.h"
#include "tools/removebg/Matting.h"
#include "tools/removebg/OnnxRuntime.h"
#include "tools/removebg/RemoveBgEngine.h"

#include <QBuffer>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>

using namespace mt;

namespace {

QByteArray rawDeflate(const QByteArray &data)
{
    // qCompress = 4 octets de taille + flux zlib (2 octets d'en-tête, DEFLATE, 4 octets Adler-32).
    const QByteArray z = qCompress(data, 9);
    return z.mid(6, z.size() - 6 - 4);
}

QByteArray pngBytes(const QSize &size, const QColor &color)
{
    QImage img(size, QImage::Format_RGB32);
    img.fill(color);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

const char *kW = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                 "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                 "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
                 "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
                 "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"";

QByteArray sampleDocx()
{
    const QByteArray document = QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?><w:document ") + kW + "><w:body>"
        "<w:p><w:pPr><w:pStyle w:val=\"Heading1\"/></w:pPr><w:r><w:t>Rapport annuel</w:t></w:r></w:p>"
        "<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:r><w:rPr><w:b/><w:color w:val=\"FF0000\"/></w:rPr>"
        "<w:t xml:space=\"preserve\">Texte en gras </w:t></w:r><w:r><w:rPr><w:i/></w:rPr><w:t>et italique</w:t></w:r></w:p>"
        "<w:p><w:pPr><w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"1\"/></w:numPr></w:pPr><w:r><w:t>Premier point</w:t></w:r></w:p>"
        "<w:p><w:pPr><w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"1\"/></w:numPr></w:pPr><w:r><w:t>Second point</w:t></w:r></w:p>"
        "<w:p><w:hyperlink r:id=\"rIdLink\"><w:r><w:t>Site web</w:t></w:r></w:hyperlink></w:p>"
        "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/></w:tblPr><w:tblGrid><w:gridCol w:w=\"3000\"/><w:gridCol w:w=\"3000\"/></w:tblGrid>"
        "<w:tr><w:tc><w:p><w:r><w:t>A1</w:t></w:r></w:p></w:tc><w:tc><w:tcPr><w:shd w:fill=\"DDEEFF\"/></w:tcPr><w:p><w:r><w:t>B1</w:t></w:r></w:p></w:tc></w:tr>"
        "<w:tr><w:tc><w:tcPr><w:gridSpan w:val=\"2\"/></w:tcPr><w:p><w:r><w:t>Fusion</w:t></w:r></w:p></w:tc></w:tr>"
        "</w:tbl>"
        "<w:p><w:r><w:br w:type=\"page\"/><w:t>Page deux</w:t></w:r></w:p>"
        "<w:p><w:r><w:drawing><wp:inline><wp:extent cx=\"1270000\" cy=\"635000\"/><a:graphic><a:graphicData>"
        "<pic:pic><pic:blipFill><a:blip r:embed=\"rIdImg\"/></pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>"
        "<w:p><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText>PAGE</w:instrText></w:r>"
        "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>7</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p>"
        "<w:sectPr><w:pgSz w:w=\"15840\" w:h=\"12240\" w:orient=\"landscape\"/><w:pgMar w:top=\"720\" w:right=\"720\" w:bottom=\"720\" w:left=\"720\"/></w:sectPr>"
        "</w:body></w:document>";
    const QByteArray styles = QByteArray("<?xml version=\"1.0\"?><w:styles ") + kW + ">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Arial\"/><w:sz w:val=\"22\"/></w:rPr></w:rPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:rPr><w:b/><w:sz w:val=\"32\"/></w:rPr></w:style>"
        "<w:style w:type=\"table\" w:styleId=\"TableGrid\"><w:name w:val=\"Table Grid\"/><w:tblPr><w:tblBorders>"
        "<w:top w:val=\"single\" w:sz=\"4\"/></w:tblBorders></w:tblPr></w:style></w:styles>";
    const QByteArray numbering = QByteArray("<?xml version=\"1.0\"?><w:numbering ") + kW + ">"
        "<w:abstractNum w:abstractNumId=\"0\"><w:lvl w:ilvl=\"0\"><w:numFmt w:val=\"decimal\"/></w:lvl></w:abstractNum>"
        "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num></w:numbering>";
    const QByteArray rels = "<?xml version=\"1.0\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rIdImg\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/image1.png\"/>"
        "<Relationship Id=\"rIdLink\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"https://example.org/\" TargetMode=\"External\"/>"
        "<Relationship Id=\"rIdSt\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rIdNum\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" Target=\"numbering.xml\"/>"
        "</Relationships>";
    // Paquet OPC complet pour que LibreOffice l'ouvre aussi.
    const QByteArray types = "<?xml version=\"1.0\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Default Extension=\"png\" ContentType=\"image/png\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
        "</Types>";
    const QByteArray rootRels = "<?xml version=\"1.0\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "</Relationships>";
    return zip::createStored({{QStringLiteral("[Content_Types].xml"), types},
                              {QStringLiteral("_rels/.rels"), rootRels},
                              {QStringLiteral("word/document.xml"), document},
                              {QStringLiteral("word/styles.xml"), styles},
                              {QStringLiteral("word/numbering.xml"), numbering},
                              {QStringLiteral("word/_rels/document.xml.rels"), rels},
                              {QStringLiteral("word/media/image1.png"), pngBytes(QSize(80, 40), Qt::blue)}});
}

QByteArray sampleOdt()
{
    const QByteArray content =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
        "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
        "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" "
        "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
        "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\">"
        "<office:automatic-styles><style:style style:name=\"T1\" style:family=\"text\"><style:text-properties fo:font-weight=\"bold\"/></style:style>"
        "<style:style style:name=\"P1\" style:family=\"paragraph\"><style:paragraph-properties fo:text-align=\"center\"/></style:style>"
        "</office:automatic-styles><office:body><office:text>"
        "<text:h text:outline-level=\"1\">Titre ODT</text:h>"
        "<text:p text:style-name=\"P1\">Bonjour <text:span text:style-name=\"T1\">le monde</text:span><text:s text:c=\"2\"/>!</text:p>"
        "<text:list><text:list-item><text:p>Item un</text:p></text:list-item><text:list-item><text:p>Item deux</text:p></text:list-item></text:list>"
        "<table:table><table:table-column table:number-columns-repeated=\"2\"/><table:table-row>"
        "<table:table-cell><text:p>C1</text:p></table:table-cell><table:table-cell><text:p>C2</text:p></table:table-cell>"
        "</table:table-row></table:table>"
        "<text:p><draw:frame svg:width=\"2cm\" svg:height=\"1cm\"><draw:image xlink:href=\"Pictures/p.png\"/></draw:frame></text:p>"
        "</office:text></office:body></office:document-content>";
    return zip::createStored({{QStringLiteral("mimetype"), "application/vnd.oasis.opendocument.text"},
                              {QStringLiteral("content.xml"), content},
                              {QStringLiteral("Pictures/p.png"), pngBytes(QSize(40, 20), Qt::red)}});
}

} // namespace

class TstUtilities : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // Commun
    void zipStoredRoundTrip();
    void zipInflate();
    void toolsRegistered();
    void pagesBuild();

    // Téléchargeur
    void ytdlpVideoArguments();
    void ytdlpAudioArguments();
    void ytdlpProgress();
    void ytdlpInfo();
    void ytdlpUrlsAndErrors();
    void imageExtraction();
    void imageSrcset();
    void imageNamesAndTypes();

    // Convertisseur audio
    void audioArguments();
    void audioOutputPath();
    void audioRealConversion();

    // Détourage
    void mattingPreprocess();
    void mattingMaskFromOutput();
    void mattingFilters();
    void mattingMainRegions();
    void mattingEditsAndComposite();
    void mattingModels();
    void onnxPackageInstall();
    void onnxRealInference();

    // Documents
    void docxImport();
    void docxToPdf();
    void odtImport();
    void textFormatsAndErrors();
    void documentEngines();
    void libreOfficeConversion();
};

void TstUtilities::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_utilities"));
}

// ---------------------------------------------------------------------------

void TstUtilities::zipStoredRoundTrip()
{
    const QByteArray zipData = zip::createStored({{QStringLiteral("a.txt"), "bonjour"},
                                                  {QStringLiteral("dossier/é.bin"), QByteArray(1000, 'x')}});
    zip::Reader r;
    QVERIFY(r.setData(zipData));
    QCOMPARE(r.entries().size(), 2);
    QCOMPARE(r.read(QStringLiteral("a.txt")), QByteArray("bonjour"));
    QCOMPARE(r.read(QStringLiteral("dossier/é.bin")), QByteArray(1000, 'x'));
    QVERIFY(r.read(QStringLiteral("absent")).isEmpty());
    QVERIFY(!zip::Reader().setData("pas une archive"));
}

void TstUtilities::zipInflate()
{
    // Données variées : répétitions (copies lointaines), texte et octets aléatoires.
    QByteArray data;
    for (int i = 0; i < 4000; ++i)
        data += QByteArray::number(i * 7919 % 1000) + (i % 3 ? " lorem ipsum " : " dolor\n");
    QRandomGenerator rng(42);
    for (int i = 0; i < 20000; ++i)
        data += char(rng.bounded(256));
    bool ok = false;
    QCOMPARE(zip::inflate(rawDeflate(data), &ok), data);
    QVERIFY(ok);
    QCOMPARE(zip::inflate(rawDeflate(QByteArray()), &ok), QByteArray());
    zip::inflate("\xff\xff\xff", &ok);
    QVERIFY(!ok);
}

void TstUtilities::toolsRegistered()
{
    ToolRegistry::registerBuiltinTools();
    QStringList ids;
    for (const auto &t : ToolRegistry::instance().tools())
        ids << t->id();
    for (const char *id : {"downloader", "audioconv", "removebg", "document"})
        QVERIFY2(ids.contains(QLatin1String(id)), id);
    QCOMPARE(ids.removeDuplicates(), 0);
}

void TstUtilities::pagesBuild()
{
    ToolRegistry::registerBuiltinTools();
    for (const char *id : {"downloader", "audioconv", "removebg", "document"}) {
        Tool *tool = ToolRegistry::instance().find(QLatin1String(id));
        QVERIFY(tool);
        QVERIFY(!tool->name().contains('&'));
        std::unique_ptr<ToolPage> page(tool->createPage(nullptr));
        QVERIFY(page);
        page->resize(1280, 800);
        page->show();
        QCoreApplication::processEvents();
    }
}

// ---------------------------------------------------------------------------

void TstUtilities::ytdlpVideoArguments()
{
    ytdlp::Options o;
    o.kind = ytdlp::Kind::Video;
    o.maxHeight = 720;
    o.outputDir = QStringLiteral("/tmp/sortie");
    o.ffmpegLocation = QStringLiteral("/usr/bin/ffmpeg");
    const QStringList a = ytdlp::downloadArguments(o, QStringLiteral("https://www.youtube.com/watch?v=abc"));
    QCOMPARE(a.last(), QStringLiteral("https://www.youtube.com/watch?v=abc"));
    QCOMPARE(a.at(a.size() - 2), QStringLiteral("--")); // un lien ne peut pas passer pour une option
    QCOMPARE(a.at(a.indexOf("--merge-output-format") + 1), QStringLiteral("mp4"));
    QCOMPARE(a.at(a.indexOf("-S") + 1), QStringLiteral("vcodec:h264,res:720,acodec:aac"));
    QCOMPARE(a.at(a.indexOf("-P") + 1), QStringLiteral("/tmp/sortie"));
    QCOMPARE(a.at(a.indexOf("--ffmpeg-location") + 1), QStringLiteral("/usr/bin/ffmpeg"));
    QVERIFY(a.contains("--no-playlist"));
    QVERIFY(!a.contains("-x"));
    o.preferH264 = false;
    o.maxHeight = 0;
    o.playlist = true;
    o.subtitles = true;
    const QStringList b = ytdlp::downloadArguments(o, QStringLiteral("https://x.y/z"));
    QCOMPARE(b.at(b.indexOf("-S") + 1), QStringLiteral("res,vcodec:h264,acodec:aac"));
    QVERIFY(b.contains("--yes-playlist"));
    QVERIFY(b.contains("--embed-subs"));
    QVERIFY(b.at(b.indexOf("-o") + 1).contains(QLatin1String("playlist_index")));
}

void TstUtilities::ytdlpAudioArguments()
{
    ytdlp::Options o;
    o.kind = ytdlp::Kind::Audio;
    o.audioFormat = QStringLiteral("mp3");
    o.audioKbps = 320;
    QStringList a = ytdlp::downloadArguments(o, QStringLiteral("https://a.b/c"));
    QVERIFY(a.contains("-x"));
    QCOMPARE(a.at(a.indexOf("--audio-format") + 1), QStringLiteral("mp3"));
    QCOMPARE(a.at(a.indexOf("--audio-quality") + 1), QStringLiteral("320K"));
    QVERIFY(a.contains("--embed-thumbnail"));
    o.audioKbps = 0;
    a = ytdlp::downloadArguments(o, QStringLiteral("https://a.b/c"));
    QCOMPARE(a.at(a.indexOf("--audio-quality") + 1), QStringLiteral("0"));
    o.audioFormat = QStringLiteral("wav");
    a = ytdlp::downloadArguments(o, QStringLiteral("https://a.b/c"));
    QVERIFY(!a.contains("--audio-quality"));
    QVERIFY(!a.contains("--embed-thumbnail")); // le WAV ne porte pas de pochette
}

void TstUtilities::ytdlpProgress()
{
    ytdlp::Progress p = ytdlp::parseProgressLine(QStringLiteral("[mt]524288|1048576|NA|262144.5|2"));
    QVERIFY(p.valid);
    QCOMPARE(p.downloaded, 524288);
    QCOMPARE(p.total, 1048576);
    QCOMPARE(p.ratio(), 0.5);
    QCOMPARE(p.eta, 2.0);
    p = ytdlp::parseProgressLine(QStringLiteral("[mt]1000|NA|4000.0|NA|NA"));
    QVERIFY(p.valid);
    QCOMPARE(p.total, 4000);
    QCOMPARE(p.speed, 0.0);
    QCOMPARE(p.eta, -1.0);
    QVERIFY(!ytdlp::parseProgressLine(QStringLiteral("[download] 50% of 10MiB")).valid);
    QCOMPARE(ytdlp::parseTag(QStringLiteral("[mt-file]/home/a/Vidéo [x].mp4"), QStringLiteral("mt-file")),
             QStringLiteral("/home/a/Vidéo [x].mp4"));
    QVERIFY(ytdlp::parseTag(QStringLiteral("autre"), QStringLiteral("mt-file")).isEmpty());
}

void TstUtilities::ytdlpInfo()
{
    const QByteArray json =
        "{\"id\":\"abc\",\"title\":\"Ma vid\xc3\xa9o\",\"uploader\":\"Moi\",\"duration\":61.5,"
        "\"extractor_key\":\"Youtube\",\"thumbnail\":\"https://i/t.jpg\","
        "\"formats\":[{\"vcodec\":\"none\",\"acodec\":\"opus\"},{\"vcodec\":\"avc1\",\"height\":720},"
        "{\"vcodec\":\"vp9\",\"height\":2160},{\"vcodec\":\"avc1\",\"height\":720}]}";
    const ytdlp::Info info = ytdlp::parseInfo("WARNING: bla\n" + json);
    QVERIFY(info.valid);
    QCOMPARE(info.title, QStringLiteral("Ma vidéo"));
    QCOMPARE(info.duration, 61.5);
    QCOMPARE(info.heights, (QList<int>{2160, 720}));
    QVERIFY(info.hasAudioOnly);
    QVERIFY(!info.playlist);
    const ytdlp::Info pl = ytdlp::parseInfo("{\"_type\":\"playlist\",\"title\":\"PL\",\"entries\":[{\"id\":\"1\"},{\"id\":\"2\"}]}");
    QVERIFY(pl.playlist);
    QCOMPARE(pl.entries, 2);
    QVERIFY(!ytdlp::parseInfo("pas du json").valid);
}

void TstUtilities::ytdlpUrlsAndErrors()
{
    const QStringList urls = ytdlp::splitUrls(QStringLiteral(" https://youtu.be/a \n\nyoutube.com/watch?v=b  https://youtu.be/a\n-rm ftp://x"));
    QCOMPARE(urls, (QStringList{QStringLiteral("https://youtu.be/a"), QStringLiteral("https://youtube.com/watch?v=b")}));
    QVERIFY(ytdlp::friendlyError(QStringLiteral("ERROR: Unsupported URL: https://x")).contains(QStringLiteral("pas pris en charge")));
    QVERIFY(ytdlp::friendlyError(QStringLiteral("ERROR: [youtube] x: Sign in to confirm your age")).contains(QStringLiteral("Cookies")));
    QVERIFY(ytdlp::friendlyError(QStringLiteral("ERROR: unable to download video data: HTTP Error 403: Forbidden"))
                .contains(QStringLiteral("Mettez à jour")));
    QVERIFY(!ytdlp::downloadUrl().isEmpty());
    QVERIFY(ytdlp::installedPath().endsWith(ytdlp::binaryName()));
}

void TstUtilities::imageExtraction()
{
    const QString html = QStringLiteral(
        "<html><head><base href=\"https://cdn.site.fr/media/\">"
        "<meta property=\"og:image\" content=\"https://site.fr/partage.jpg\">"
        "<style>.hero{background:url('fond.webp')} .x{background:url(data:image/png;base64,AAAA)}</style></head>"
        "<body><img src=\"a.png\" alt=x><img data-src=\"lazy.jpg\" src=\"data:image/gif;base64,R0lG\">"
        "<IMG SRC='https://autre.com/b.gif?x=1&amp;y=2'>"
        "<picture><source srcset=\"p-480.jpg 480w, p-1080.jpg 1080w\"><img src=\"p-480.jpg\"></picture>"
        "<a href=\"/grand/photo.JPEG\">voir</a><a href=\"page.html\">non</a>"
        "<div style=\"background-image: url(&quot;motif.png&quot;)\"></div>"
        "<video poster=\"affiche.jpg\"><source src=\"film.mp4\"></video>"
        "<img src=\"a.png\"></body></html>");
    const auto list = images::extractImageUrls(html, QUrl(QStringLiteral("https://site.fr/article/page")));
    QStringList urls;
    for (const auto &c : list)
        urls << c.url.toString();
    QVERIFY(urls.contains("https://site.fr/partage.jpg"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/a.png"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/lazy.jpg"));
    QVERIFY(urls.contains("https://autre.com/b.gif?x=1&y=2"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/p-1080.jpg"));
    QVERIFY(urls.contains("https://cdn.site.fr/grand/photo.JPEG"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/motif.png"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/fond.webp"));
    QVERIFY(urls.contains("https://cdn.site.fr/media/affiche.jpg"));
    QVERIFY(!urls.join(' ').contains("data:"));
    QVERIFY(!urls.join(' ').contains("page.html"));
    QVERIFY(!urls.join(' ').contains("film.mp4"));
    QCOMPARE(urls.count("https://cdn.site.fr/media/a.png"), 1);
}

void TstUtilities::imageSrcset()
{
    QCOMPARE(images::bestFromSrcset(QStringLiteral("s.jpg 1x, m.jpg 2x, l.jpg 3x")), QStringLiteral("l.jpg"));
    QCOMPARE(images::bestFromSrcset(QStringLiteral("big.jpg 1600w,small.jpg 400w")), QStringLiteral("big.jpg"));
    QCOMPARE(images::bestFromSrcset(QStringLiteral("seul.png")), QStringLiteral("seul.png"));
    QCOMPARE(images::decodeEntities(QStringLiteral("a&amp;b&#233;&#x41;&lt;")), QStringLiteral("a&béA<"));
}

void TstUtilities::imageNamesAndTypes()
{
    QCOMPARE(images::detectExtension("\x89PNG\r\n", {}), QStringLiteral("png"));
    QCOMPARE(images::detectExtension("\xFF\xD8\xFF\xE0", {}), QStringLiteral("jpg"));
    QCOMPARE(images::detectExtension(QByteArray("RIFF\0\0\0\0WEBPVP8 ", 16), {}), QStringLiteral("webp"));
    QCOMPARE(images::detectExtension("<svg xmlns=", "text/plain"), QStringLiteral("svg"));
    QCOMPARE(images::detectExtension("????", "image/gif"), QStringLiteral("gif"));
    QVERIFY(images::detectExtension("<html>", "text/html").isEmpty());

    QCOMPARE(images::fileNameFor(QUrl("https://x.fr/img/photo%20de%20vacances.jpeg?w=200"), "image/jpeg", "\xFF\xD8\xFF"),
             QStringLiteral("photo de vacances.jpeg"));
    QCOMPARE(images::fileNameFor(QUrl("https://x.fr/image.php?id=3"), "image/png", "\x89PNG"), QStringLiteral("image.png"));
    QCOMPARE(images::fileNameFor(QUrl("https://x.fr/"), "image/webp", QByteArray("RIFF\0\0\0\0WEBP", 12)),
             QStringLiteral("image-x.fr.webp"));
    QTemporaryDir dir;
    QFile f(dir.filePath(QStringLiteral("a.png")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    QCOMPARE(images::uniqueName(dir.path(), QStringLiteral("a.png")), QStringLiteral("a (2).png"));
    QCOMPARE(images::uniqueName(dir.path(), QStringLiteral("a.png"), {QStringLiteral("a (2).png")}), QStringLiteral("a (3).png"));
    QCOMPARE(images::uniqueName(dir.path(), QStringLiteral("b.png")), QStringLiteral("b.png"));
}

// ---------------------------------------------------------------------------

void TstUtilities::audioArguments()
{
    audioconv::Settings s;
    s.format = QStringLiteral("mp3");
    s.bitrateKbps = 320;
    QStringList a = audioconv::buildArguments(s, QStringLiteral("in.flac"), QStringLiteral("out.mp3"), 96000);
    QCOMPARE(a.last(), QStringLiteral("out.mp3"));
    QCOMPARE(a.at(a.indexOf("-c:a") + 1), QStringLiteral("libmp3lame"));
    QCOMPARE(a.at(a.indexOf("-b:a") + 1), QStringLiteral("320k"));
    QCOMPARE(a.at(a.indexOf("-ar") + 1), QStringLiteral("48000")); // le MP3 ne monte pas à 96 kHz
    QVERIFY(a.contains("-0:V?"));                                  // pochette seulement
    s.bitrateKbps = 0;
    s.vbrQuality = 0;
    s.keepCover = false;
    a = audioconv::buildArguments(s, QStringLiteral("in.wav"), QStringLiteral("out.mp3"), 44100);
    QCOMPARE(a.at(a.indexOf("-q:a") + 1), QStringLiteral("0"));
    QVERIFY(a.contains("-vn"));
    QVERIFY(!a.contains("-ar"));
    s.format = QStringLiteral("opus");
    s.bitrateKbps = 128;
    a = audioconv::buildArguments(s, QStringLiteral("in.wav"), QStringLiteral("out.opus"), 44100);
    QCOMPARE(a.at(a.indexOf("-ar") + 1), QStringLiteral("48000"));
    s.format = QStringLiteral("wav");
    s.bitDepth = 24;
    s.normalize = true;
    s.channels = 1;
    a = audioconv::buildArguments(s, QStringLiteral("in.mp3"), QStringLiteral("out.wav"), 44100);
    QCOMPARE(a.at(a.indexOf("-c:a") + 1), QStringLiteral("pcm_s24le"));
    QCOMPARE(a.at(a.indexOf("-ar") + 1), QStringLiteral("44100")); // loudnorm sortirait en 192 kHz
    QCOMPARE(a.at(a.indexOf("-ac") + 1), QStringLiteral("1"));
    QVERIFY(a.at(a.indexOf("-af") + 1).startsWith(QLatin1String("loudnorm")));
    s.keepMetadata = false;
    a = audioconv::buildArguments(s, QStringLiteral("i"), QStringLiteral("o.wav"));
    QCOMPARE(a.at(a.indexOf("-map_metadata") + 1), QStringLiteral("-1"));

    const audioconv::Settings back = audioconv::Settings::fromJson(s.toJson());
    QCOMPARE(back.format, s.format);
    QCOMPARE(back.bitDepth, 24);
    QCOMPARE(back.normalize, true);
}

void TstUtilities::audioOutputPath()
{
    QTemporaryDir dir;
    const QString in = dir.filePath(QStringLiteral("chanson.mp3"));
    QFile f(in);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    // Même dossier et même extension : jamais la source elle-même.
    QCOMPARE(audioconv::outputPath(in, QString(), QStringLiteral("mp3")), dir.filePath(QStringLiteral("chanson (2).mp3")));
    QCOMPARE(audioconv::outputPath(in, QString(), QStringLiteral("flac")), dir.filePath(QStringLiteral("chanson.flac")));
    QCOMPARE(audioconv::outputPath(in, QString(), QStringLiteral("flac"), {dir.filePath(QStringLiteral("chanson.flac"))}),
             dir.filePath(QStringLiteral("chanson (2).flac")));
}

void TstUtilities::audioRealConversion()
{
    const QString ffmpegExe = ffmpeg::ffmpegPath();
    if (ffmpegExe.isEmpty())
        QSKIP("FFmpeg absent");
    QTemporaryDir dir;
    const QString src = dir.filePath(QStringLiteral("source.wav"));
    QCOMPARE(QProcess::execute(ffmpegExe, {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                           "sine=frequency=440:duration=1", "-metadata", "title=Essai", src}), 0);
    for (const char *fmt : {"mp3", "m4a", "flac", "opus", "ogg", "wav", "alac", "aiff"}) {
        audioconv::Settings s;
        s.format = QLatin1String(fmt);
        s.normalize = QByteArray(fmt) == "mp3";
        const audioconv::Format f = audioconv::format(s.format);
        const QString out = audioconv::outputPath(src, dir.path(), f.extension);
        QProcess p;
        p.start(ffmpegExe, audioconv::buildArguments(s, src, out, 44100));
        QVERIFY(p.waitForFinished(60000));
        QVERIFY2(p.exitCode() == 0, qPrintable(QString::fromUtf8(p.readAllStandardError())));
        QVERIFY2(QFileInfo(out).size() > 1000, fmt);
    }
}

// ---------------------------------------------------------------------------

void TstUtilities::mattingPreprocess()
{
    QImage img(4, 2, QImage::Format_RGB32);
    img.fill(QColor(200, 100, 0));
    const float mean[3] = {0.5f, 0.5f, 0.5f}, std[3] = {1.0f, 1.0f, 1.0f};
    const std::vector<float> t = matting::preprocess(img, 8, 8, mean, std);
    QCOMPARE(t.size(), size_t(3 * 64));
    // Division par la valeur maximale de l'image (200), puis normalisation.
    QVERIFY(qAbs(t[0] - 0.5f) < 1e-3);          // rouge : 200/200 − 0,5
    QVERIFY(qAbs(t[64] - 0.0f) < 1e-3);         // vert : 100/200 − 0,5
    QVERIFY(qAbs(t[128] + 0.5f) < 1e-3);        // bleu : 0 − 0,5
}

void TstUtilities::mattingMaskFromOutput()
{
    const float data[4] = {-2.0f, 0.0f, 2.0f, 6.0f};
    const QImage m = matting::maskFromOutput(data, 2, 2, false, QSize());
    QCOMPARE(m.format(), QImage::Format_Grayscale8);
    QCOMPARE(int(m.constScanLine(0)[0]), 0);
    QCOMPARE(int(m.constScanLine(1)[1]), 255);
    QCOMPARE(int(m.constScanLine(0)[1]), 64);
    const QImage s = matting::maskFromOutput(data, 2, 2, true, QSize(20, 10));
    QCOMPARE(s.size(), QSize(20, 10));
}

void TstUtilities::mattingFilters()
{
    QImage m(41, 41, QImage::Format_Grayscale8);
    m.fill(0);
    m.scanLine(20)[20] = 255;
    const QImage d = matting::morphology(m, 3, true);
    QCOMPARE(int(d.constScanLine(17)[17]), 255);
    QCOMPARE(int(d.constScanLine(23)[23]), 255);
    QCOMPARE(int(d.constScanLine(16)[20]), 0);
    const QImage e = matting::morphology(d, 3, false);
    QCOMPARE(int(e.constScanLine(20)[20]), 255);
    QCOMPARE(int(e.constScanLine(19)[20]), 0);
    // Un flou ne change pas une image uniforme et conserve à peu près la somme.
    QImage flat(30, 30, QImage::Format_Grayscale8);
    flat.fill(123);
    const QImage b = matting::boxBlur(flat, 5);
    QCOMPARE(int(b.constScanLine(0)[0]), 123);
    QCOMPARE(int(b.constScanLine(15)[15]), 123);
    const QImage soft = matting::boxBlur(d, 4);
    QVERIFY(soft.constScanLine(20)[20] < 255 && soft.constScanLine(20)[20] > 0);
    // Réglages : netteté maximale = masque binaire.
    QImage grad(256, 1, QImage::Format_Grayscale8);
    for (int x = 0; x < 256; ++x)
        grad.scanLine(0)[x] = uchar(x);
    matting::Refine r;
    r.hardness = 100;
    const QImage hard = matting::refineMask(grad, r);
    QCOMPARE(int(hard.constScanLine(0)[100]), 0);
    QCOMPARE(int(hard.constScanLine(0)[160]), 255);
}

void TstUtilities::mattingMainRegions()
{
    QImage m(200, 200, QImage::Format_Grayscale8);
    m.fill(0);
    QPainter p(&m);
    p.fillRect(40, 40, 100, 100, Qt::white); // sujet
    p.fillRect(180, 5, 6, 6, Qt::white);      // tache isolée
    p.end();
    const QImage clean = matting::keepMainRegions(m, 0.05);
    QCOMPARE(int(clean.constScanLine(90)[90]), 255);
    QVERIFY(clean.constScanLine(8)[183] < 20);
    const QRect box = matting::subjectBounds(clean, 128);
    QCOMPARE(box, QRect(40, 40, 100, 100));
    QCOMPARE(matting::subjectBounds(clean, 128, 10), QRect(30, 30, 120, 120));
}

void TstUtilities::mattingEditsAndComposite()
{
    QImage mask(10, 10, QImage::Format_Grayscale8);
    mask.fill(0);
    QImage edits(10, 10, QImage::Format_ARGB32);
    edits.fill(Qt::transparent);
    edits.setPixel(2, 2, qRgba(255, 0, 0, 255)); // garder
    const QImage edited = matting::applyEdits(mask, edits);
    QCOMPARE(int(edited.constScanLine(2)[2]), 255);
    QCOMPARE(int(edited.constScanLine(3)[3]), 0);

    QImage src(10, 10, QImage::Format_RGB32);
    src.fill(QColor(10, 200, 30));
    matting::Background bg;
    QImage out = matting::composite(src, edited, bg, false);
    QCOMPARE(qAlpha(out.pixel(2, 2)), 255);
    QCOMPARE(qAlpha(out.pixel(5, 5)), 0);
    QCOMPARE(qGreen(out.pixel(2, 2)), 200);
    bg.kind = matting::Background::Color;
    bg.color = QColor(0, 0, 255);
    out = matting::composite(src, edited, bg, true);
    QCOMPARE(out.pixel(5, 5), qRgb(0, 0, 255));
    QCOMPARE(qGreen(out.pixel(2, 2)), 200); // pixel opaque : couleur d'origine
    bg.kind = matting::Background::Picture;
    QImage pic(3, 3, QImage::Format_RGB32);
    pic.fill(Qt::red);
    bg.picture = pic;
    out = matting::composite(src, edited, bg, false);
    QCOMPARE(out.pixel(9, 9), qRgb(255, 0, 0));
    bg.kind = matting::Background::Blur;
    out = matting::composite(src, edited, bg, false);
    QCOMPARE(out.size(), src.size());

    // Halo : un bord semi-transparent sur fond rouge perd sa teinte rouge.
    QImage photo(60, 60, QImage::Format_RGB32);
    QImage alpha(60, 60, QImage::Format_Grayscale8);
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 60; ++x) {
            const int a = x < 25 ? 255 : x > 35 ? 0 : 255 - (x - 25) * 25;
            alpha.scanLine(y)[x] = uchar(a);
            // Premier plan bleu mélangé au fond rouge selon alpha.
            photo.setPixel(x, y, qRgb((255 - a), 0, a));
        }
    const QImage fg = matting::estimateForeground(photo, alpha, 8);
    QVERIFY(qRed(fg.pixel(30, 30)) < qRed(photo.pixel(30, 30)));
    QCOMPARE(fg.pixel(5, 5), photo.pixel(5, 5));
}

void TstUtilities::mattingModels()
{
    const auto list = matting::models();
    QVERIFY(list.size() >= 4);
    QCOMPARE(list.first().id, QStringLiteral("isnet"));
    for (const auto &m : list) {
        QVERIFY(m.url.toString().startsWith(QLatin1String("https://github.com/danielgatis/rembg/releases/")));
        QVERIFY(m.url.toString().endsWith(m.file));
        QVERIFY(m.size == 320 || m.size == 1024);
        QVERIFY(m.bytes > 1000000);
    }
    QCOMPARE(matting::model(QStringLiteral("inconnu")).id, QStringLiteral("isnet"));
    QVERIFY(!matting::isInstalled(matting::model(QStringLiteral("u2netp"))) || QFileInfo(matting::modelPath(matting::model(QStringLiteral("u2netp")))).size() > 0);
}

void TstUtilities::onnxPackageInstall()
{
    QVERIFY(onnx::packageUrl().toString().startsWith(QLatin1String("https://api.nuget.org/")));
    QVERIFY(onnx::packageEntry().startsWith(QLatin1String("runtimes/")));
    QVERIFY(onnx::packageEntry().endsWith(onnx::libraryName()));
    // Paquet factice : la bibliothèque est extraite vers le dossier des outils.
    QTemporaryDir dir;
    const QString pkg = dir.filePath(QStringLiteral("ort.nupkg"));
    QFile f(pkg);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(zip::createStored({{onnx::packageEntry(), QByteArray(2 * 1024 * 1024, 'L')}}));
    f.close();
    QString err;
    QVERIFY2(onnx::installFromPackage(pkg, &err), qPrintable(err));
    const QString installed = QDir(onnx::installDirectory()).filePath(onnx::libraryName());
    QCOMPARE(QFileInfo(installed).size(), 2 * 1024 * 1024);
    QVERIFY(!QFileInfo::exists(pkg)); // le paquet téléchargé est supprimé
    // Une fausse bibliothèque est refusée proprement, sans plantage.
    if (qEnvironmentVariableIsEmpty("MULTITONIC_ONNXRUNTIME"))
        QVERIFY(!onnx::load(&err));
    QFile::remove(installed);
    // Paquet sans la bonne entrée.
    QFile g(pkg);
    QVERIFY(g.open(QIODevice::WriteOnly));
    g.write(zip::createStored({{QStringLiteral("autre"), "x"}}));
    g.close();
    QVERIFY(!onnx::installFromPackage(pkg, &err));
    QVERIFY(!err.isEmpty());
}

void TstUtilities::onnxRealInference()
{
    // Essai réel, seulement si un moteur et un modèle sont fournis (pas en CI).
    const QString model = qEnvironmentVariable("MULTITONIC_TEST_MODEL");
    if (qEnvironmentVariableIsEmpty("MULTITONIC_ONNXRUNTIME") || model.isEmpty())
        QSKIP("Définir MULTITONIC_ONNXRUNTIME et MULTITONIC_TEST_MODEL pour l'essai réel");
    QString err;
    QVERIFY2(onnx::load(&err), qPrintable(err));
    // Disque clair sur fond sombre : le sujet doit ressortir au centre.
    QImage img(400, 300, QImage::Format_RGB32);
    img.fill(QColor(20, 30, 40));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor(240, 180, 60));
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPoint(200, 150), 80, 80);
    p.end();
    matting::Model m = matting::model(qEnvironmentVariable("MULTITONIC_TEST_MODEL_ID", QStringLiteral("u2netp")));
    const removebg::Prediction pred = removebg::predict(img, m, model);
    QVERIFY2(pred.error.isEmpty(), qPrintable(pred.error));
    QCOMPARE(pred.mask.size(), img.size());
    qInfo() << "ONNX Runtime" << onnx::version() << "inférence" << pred.milliseconds << "ms";
    QVERIFY(pred.mask.pixelColor(200, 150).red() > 128);
    QVERIFY(pred.mask.pixelColor(10, 10).red() < 128);
}

// ---------------------------------------------------------------------------

void TstUtilities::docxImport()
{
    QTextDocument doc;
    docs::PageSetup page;
    QString err;
    QStringList warnings;
    QVERIFY2(docs::importDocx(sampleDocx(), &doc, &page, &err, &warnings), qPrintable(err));
    const QString text = doc.toPlainText();
    QVERIFY(text.contains(QStringLiteral("Rapport annuel")));
    QVERIFY(text.contains(QStringLiteral("Texte en gras et italique")));
    QVERIFY(text.contains(QStringLiteral("Page deux")));
    QVERIFY(text.contains(QStringLiteral("7")));
    QVERIFY(!text.contains(QStringLiteral("PAGE"))); // code du champ masqué
    // Format de page : US Letter paysage, marges de 0,5 pouce.
    QVERIFY(qAbs(page.sizeMm.width() - 279.4) < 0.5);
    QVERIFY(qAbs(page.sizeMm.height() - 215.9) < 0.5);
    QVERIFY(qAbs(page.marginsMm.left() - 12.7) < 0.1);
    QCOMPARE(doc.defaultFont().family(), QStringLiteral("Arial"));

    bool foundHeading = false, foundBold = false, foundList = false, foundPageBreak = false, foundLink = false;
    int images = 0;
    QTextTable *table = nullptr;
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        if (b.text() == QLatin1String("Rapport annuel")) {
            foundHeading = b.blockFormat().headingLevel() == 1;
            QCOMPARE(b.begin().fragment().charFormat().fontPointSize(), 16.0);
        }
        if (b.text().startsWith(QLatin1String("Texte en gras"))) {
            const QTextCharFormat f = b.begin().fragment().charFormat();
            foundBold = f.fontWeight() == QFont::Bold && f.foreground().color() == QColor(255, 0, 0);
            QVERIFY(b.blockFormat().alignment() & Qt::AlignHCenter);
        }
        if (b.textList() && b.text() == QLatin1String("Second point")) {
            foundList = b.textList()->count() == 2 && b.textList()->format().style() == QTextListFormat::ListDecimal;
        }
        if (b.text().contains(QLatin1String("Page deux")))
            foundPageBreak = b.blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore;
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextCharFormat f = it.fragment().charFormat();
            if (f.isImageFormat()) {
                ++images;
                QVERIFY(qAbs(f.toImageFormat().width() - 100.0 * docs::kLayoutDpi / 72.0) < 1); // 1 270 000 EMU = 100 pt
            }
            if (f.isAnchor() && f.anchorHref() == QLatin1String("https://example.org/"))
                foundLink = true;
        }
        if (!table)
            table = qobject_cast<QTextTable *>(QTextCursor(b).currentTable());
    }
    QVERIFY(foundHeading);
    QVERIFY(foundBold);
    QVERIFY(foundList);
    QVERIFY(foundPageBreak);
    QVERIFY(foundLink);
    QCOMPARE(images, 1);
    QVERIFY(table);
    QCOMPARE(table->rows(), 2);
    QCOMPARE(table->columns(), 2);
    QCOMPARE(table->cellAt(1, 0).columnSpan(), 2);
    QCOMPARE(table->cellAt(0, 1).format().background().color(), QColor(0xDD, 0xEE, 0xFF));
    QVERIFY(table->format().border() > 0); // style « Table Grid » avec bordures
    QVERIFY(!docs::importDocx("pas un zip", &doc, &page, &err));
}

void TstUtilities::docxToPdf()
{
    QTemporaryDir dir;
    const QString in = dir.filePath(QStringLiteral("rapport.docx"));
    QFile f(in);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(sampleDocx());
    f.close();
    const QString out = dir.filePath(QStringLiteral("rapport.pdf"));
    QString err;
    int pages = 0;
    QVERIFY2(docs::convertBuiltin(in, out, &err, nullptr, &pages), qPrintable(err));
    QCOMPARE(pages, 2); // saut de page explicite
    QFile pdf(out);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const QByteArray bytes = pdf.readAll();
    QVERIFY(bytes.startsWith("%PDF-"));
    QVERIFY(bytes.size() > 2000);
    // Page paysage : la largeur de MediaBox dépasse la hauteur (792 × 612 points).
    const QRegularExpression box(QStringLiteral("/MediaBox \\[0 0 792(\\.0+)? 612(\\.0+)?\\]"));
    QVERIFY2(box.match(QString::fromLatin1(bytes)).hasMatch(), bytes.mid(bytes.indexOf("/MediaBox"), 40).constData());
}

void TstUtilities::odtImport()
{
    QTextDocument doc;
    docs::PageSetup page;
    QString err;
    QVERIFY2(docs::importOdt(sampleOdt(), &doc, &page, &err), qPrintable(err));
    const QString text = doc.toPlainText();
    QVERIFY(text.contains(QStringLiteral("Titre ODT")));
    QVERIFY(text.contains(QStringLiteral("Bonjour le monde  !")));
    QVERIFY(text.contains(QStringLiteral("Item deux")));
    QVERIFY(text.contains(QStringLiteral("C2")));
    int lists = 0, images = 0;
    bool bold = false;
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        if (b.textList() && b.text() == QLatin1String("Item deux"))
            lists = b.textList()->count();
        if (b.text().startsWith(QLatin1String("Bonjour")))
            QVERIFY(b.blockFormat().alignment() & Qt::AlignHCenter);
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            if (it.fragment().text() == QLatin1String("le monde"))
                bold = it.fragment().charFormat().fontWeight() == QFont::Bold;
            images += it.fragment().charFormat().isImageFormat();
        }
    }
    QCOMPARE(lists, 2);
    QVERIFY(bold);
    QCOMPARE(images, 1);
    QTemporaryDir dir;
    QCOMPARE(docs::writePdf(&doc, page, dir.filePath(QStringLiteral("o.pdf")), &err), 1);
}

void TstUtilities::textFormatsAndErrors()
{
    QTemporaryDir dir;
    auto write = [&](const QString &name, const QByteArray &data) {
        QFile f(dir.filePath(name));
        f.open(QIODevice::WriteOnly);
        f.write(data);
        return f.fileName();
    };
    QString err;
    QVERIFY(docs::convertBuiltin(write("notes.md", "# Titre\n\n- un\n- deux\n"), dir.filePath("md.pdf"), &err));
    QVERIFY(docs::convertBuiltin(write("page.html", "<h1>Bonjour</h1><p>Texte</p>"), dir.filePath("h.pdf"), &err));
    QString longText;
    for (int i = 0; i < 400; ++i)
        longText += QStringLiteral("Ligne %1 d'un long texte.\n").arg(i);
    int pages = 0;
    QVERIFY(docs::convertBuiltin(write("long.txt", longText.toUtf8()), dir.filePath("t.pdf"), &err, nullptr, &pages));
    QVERIFY(pages >= 5);
    QVERIFY(!docs::convertBuiltin(write("ancien.doc", "\xD0\xCF\x11\xE0"), dir.filePath("d.pdf"), &err));
    QVERIFY(err.contains(QStringLiteral("LibreOffice")));
    QVERIFY(docs::isBuiltinSupported(QStringLiteral("a.DOCX")));
    QVERIFY(!docs::isBuiltinSupported(QStringLiteral("a.doc")));
}

void TstUtilities::documentEngines()
{
    QString reason;
    QCOMPARE(docs::resolveEngine(docs::Engine::Builtin, QStringLiteral("x.docx"), &reason), docs::Engine::Builtin);
    QCOMPARE(docs::resolveEngine(docs::Engine::Builtin, QStringLiteral("x.doc"), &reason), docs::Engine::Auto);
    QVERIFY(reason.contains(QStringLiteral("LibreOffice")));
    const docs::Engine autoDocx = docs::resolveEngine(docs::Engine::Auto, QStringLiteral("x.docx"));
    QVERIFY(autoDocx != docs::Engine::Auto);
    if (docs::libreOfficePath().isEmpty() && !docs::wordAvailable())
        QCOMPARE(autoDocx, docs::Engine::Builtin);
    const QStringList args = docs::libreOfficeArguments(QStringLiteral("/a/b.docx"), QStringLiteral("/out"), QStringLiteral("/p"));
    QVERIFY(args.first().startsWith(QLatin1String("-env:UserInstallation=file:///")));
    QCOMPARE(args.at(args.indexOf("--convert-to") + 1), QStringLiteral("pdf"));
    QVERIFY(args.contains("--headless"));
    const QString script = docs::wordScript(QStringLiteral("C:/a/l'été.docx"), QStringLiteral("C:/a/b.pdf"));
    QVERIFY(script.contains(QStringLiteral("ExportAsFixedFormat")));
    QVERIFY(script.contains(QStringLiteral("l''été"))); // apostrophe échappée pour PowerShell
    QTemporaryDir dir;
    const QString pdf = docs::pdfPathFor(dir.filePath("doc.docx"), QString());
    QCOMPARE(pdf, dir.filePath("doc.pdf"));
    QCOMPARE(docs::pdfPathFor(dir.filePath("doc.docx"), QString(), {pdf}), dir.filePath("doc (2).pdf"));
}

void TstUtilities::libreOfficeConversion()
{
    if (docs::libreOfficePath().isEmpty())
        QSKIP("LibreOffice absent");
    QTemporaryDir dir;
    const QString in = dir.filePath(QStringLiteral("essai.docx"));
    QFile f(in);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(sampleDocx());
    f.close();
    docs::Converter conv;
    QSignalSpy spy(&conv, &docs::Converter::finished);
    const QString out = dir.filePath(QStringLiteral("essai.pdf"));
    conv.start(in, out, docs::Engine::LibreOffice);
    QVERIFY(spy.wait(180000));
    QVERIFY2(spy.first().at(0).toBool(), qPrintable(spy.first().at(1).toString()));
    QVERIFY(QFileInfo(out).size() > 1000);
}

QTEST_MAIN(TstUtilities)
#include "tst_utilities.moc"
