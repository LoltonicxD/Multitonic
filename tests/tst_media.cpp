// Tests des ajouts de la 0.11.0 : Fill et Key, redimensionneur d'images,
// dépôt de médias persistant et publication YouTube (contre un serveur local simulé).
#include <QtTest>

#include "core/SecretStore.h"
#include "core/ToolRegistry.h"
#include "tools/fillkey/FillKey.h"
#include "tools/fillkey/FillKeyTool.h"
#include "tools/imaging/ImageIO.h"
#include "tools/library/LibraryPage.h"
#include "tools/library/MediaVault.h"
#include "tools/library/VideoLibraryModel.h"
#include "tools/library/YouTube.h"
#include "tools/library/YouTubeDialog.h"
#include "tools/resizer/Resize.h"
#include "tools/resizer/ResizerTool.h"

#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <functional>

using namespace mt;

namespace {

QImage solid(const QSize &size, const QColor &color)
{
    QImage img(size, QImage::Format_ARGB32);
    img.fill(color);
    return img;
}

void touch(const QString &path, const QByteArray &data = QByteArray("x"))
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

// Petit serveur HTTP/1.1 pour simuler Google (jetons, envoi « resumable »).
class FakeHttp : public QObject
{
public:
    struct Request
    {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers; // noms en minuscules
        QByteArray body;
    };
    struct Response
    {
        int status = 200;
        QList<QPair<QByteArray, QByteArray>> headers;
        QByteArray body;
    };
    std::function<Response(const Request &)> handler;
    QList<Request> requests;

    FakeHttp()
    {
        QVERIFY(m_server.listen(QHostAddress::LocalHost, 0));
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (m_server.hasPendingConnections()) {
                QTcpSocket *s = m_server.nextPendingConnection();
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()); }

private:
    void onData(QTcpSocket *s)
    {
        QByteArray buf = s->property("buf").toByteArray() + s->readAll();
        for (;;) {
            const int end = buf.indexOf("\r\n\r\n");
            if (end < 0)
                break;
            const QList<QByteArray> lines = buf.left(end).split('\n');
            Request r;
            const QList<QByteArray> first = lines.first().trimmed().split(' ');
            r.method = first.value(0);
            r.path = first.value(1);
            for (int i = 1; i < lines.size(); ++i) {
                const int c = lines.at(i).indexOf(':');
                if (c > 0)
                    r.headers.insert(lines.at(i).left(c).trimmed().toLower(), lines.at(i).mid(c + 1).trimmed());
            }
            const int length = r.headers.value("content-length", "0").toInt();
            if (buf.size() < end + 4 + length)
                break;
            r.body = buf.mid(end + 4, length);
            buf = buf.mid(end + 4 + length);
            requests << r;
            const Response resp = handler ? handler(r) : Response{404, {}, {}};
            QByteArray out = "HTTP/1.1 " + QByteArray::number(resp.status) + " X\r\n";
            for (const auto &h : resp.headers)
                out += h.first + ": " + h.second + "\r\n";
            out += "Content-Length: " + QByteArray::number(resp.body.size()) + "\r\n\r\n" + resp.body;
            s->write(out);
        }
        s->setProperty("buf", buf);
    }
    QTcpServer m_server;
};

} // namespace

class TstMedia : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();

    // Fill et Key
    void keyLevels();
    void splitPremultipliedAndStraight();
    void splitThenCombineRoundTrip();
    void rasterPlacement();
    void sideBySideImage();
    void keyPairing();

    // Entrées / sorties
    void tgaWriter();
    void jpegFlattensAlpha();
    void uniquePaths();

    // Redimensionneur
    void geometryModes();
    void geometryExact();
    void lanczosKeepsFlatColors();
    void lanczosNoDarkFringe();
    void applyPadTransparent();
    void outputNames();
    void specRoundTrip();

    // Dépôt de médias
    void vaultKinds();
    void vaultScanAndCopy();
    void librarySyncsVaultFolder();
    void libraryRelinksMissing();
    void secretsStoredSafely();

    // YouTube
    void pkceVector();
    void authorizationUrl();
    void redirectParsing();
    void videoResource();
    void validation();
    void errorMessages();
    void signInLoopback();
    void resumableUpload();

    // Interface
    void toolsRegistered();
    void pagesBuild();
};

void TstMedia::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_media"));
    QSettings().clear();
}

// ---------------------------------------------------------------------------
// Fill et Key
// ---------------------------------------------------------------------------

void TstMedia::keyLevels()
{
    fillkey::Settings s;
    QCOMPARE(fillkey::keyValue(0, s), 0);
    QCOMPARE(fillkey::keyValue(128, s), 128);
    QCOMPARE(fillkey::keyValue(255, s), 255);
    s.invertKey = true;
    QCOMPARE(fillkey::keyValue(255, s), 0);
    QCOMPARE(fillkey::keyValue(0, s), 255);
    s.invertKey = false;
    s.keyLow = 50;
    s.keyHigh = 150;
    QCOMPARE(fillkey::keyValue(40, s), 0);
    QCOMPARE(fillkey::keyValue(160, s), 255);
    QCOMPARE(fillkey::keyValue(100, s), 128);
}

void TstMedia::splitPremultipliedAndStraight()
{
    QImage img(2, 1, QImage::Format_ARGB32);
    img.setPixel(0, 0, qRgba(200, 100, 50, 128));
    img.setPixel(1, 0, qRgba(10, 20, 30, 0));
    fillkey::Settings s;
    fillkey::Pair p = fillkey::split(img, s);
    QCOMPARE(p.fill.size(), img.size());
    QVERIFY(!p.fill.hasAlphaChannel());
    QCOMPARE(qRed(p.fill.pixel(0, 0)), 100);
    QCOMPARE(qGreen(p.fill.pixel(0, 0)), 50);
    QCOMPARE(qBlue(p.fill.pixel(0, 0)), 25);
    QCOMPARE(p.fill.pixel(1, 0), qRgb(0, 0, 0));
    QCOMPARE(p.key.pixel(0, 0), qRgb(128, 128, 128));
    QCOMPARE(p.key.pixel(1, 0), qRgb(0, 0, 0));

    s.fillMode = fillkey::FillMode::Straight;
    p = fillkey::split(img, s);
    QCOMPARE(p.fill.pixel(0, 0), qRgb(200, 100, 50));
    QCOMPARE(p.key.pixel(0, 0), qRgb(128, 128, 128));
}

void TstMedia::splitThenCombineRoundTrip()
{
    QImage img(64, 1, QImage::Format_ARGB32);
    for (int x = 0; x < 64; ++x)
        img.setPixel(x, 0, qRgba(240, 120, 30, x * 4 + 3));
    fillkey::Settings s;
    const fillkey::Pair p = fillkey::split(img, s);
    const QImage back = fillkey::combine(p.fill, p.key, s);
    QVERIFY(back.hasAlphaChannel());
    for (int x = 0; x < 64; ++x) {
        const QRgb a = img.pixel(x, 0), b = back.pixel(x, 0);
        QCOMPARE(qAlpha(b), qAlpha(a));
        // Le prémultiplié perd un peu de précision dans les zones presque transparentes.
        const int tol = qAlpha(a) < 32 ? 40 : 3;
        QVERIFY2(qAbs(qRed(a) - qRed(b)) <= tol, qPrintable(QString::number(x)));
        QVERIFY(qAbs(qGreen(a) - qGreen(b)) <= tol);
    }
    // Fill non prémultiplié → couleurs reprises telles quelles.
    s.fillMode = fillkey::FillMode::Straight;
    s.fillIsPremultiplied = false;
    const fillkey::Pair straight = fillkey::split(img, s);
    const QImage back2 = fillkey::combine(straight.fill, straight.key, s);
    QCOMPARE(back2.pixel(10, 0), img.pixel(10, 0));
}

void TstMedia::rasterPlacement()
{
    const QImage small = solid(QSize(100, 50), QColor(255, 0, 0, 255));
    QImage placed = fillkey::placeInRaster(small, QSize(1920, 1080));
    QCOMPARE(placed.size(), QSize(1920, 1080));
    QCOMPARE(qAlpha(placed.pixel(0, 0)), 0);
    QCOMPARE(placed.pixel(960, 540), qRgba(255, 0, 0, 255));
    // Plus grande que le cadre : réduite en gardant le ratio.
    const QImage big = solid(QSize(3840, 1080), Qt::blue);
    placed = fillkey::placeInRaster(big, QSize(1920, 1080));
    QCOMPARE(placed.size(), QSize(1920, 1080));
    QCOMPARE(qAlpha(placed.pixel(960, 100)), 0);   // bande vide en haut
    QCOMPARE(qAlpha(placed.pixel(960, 540)), 255);
    // Cadre invalide : image inchangée.
    QCOMPARE(fillkey::placeInRaster(small, QSize()).size(), small.size());
}

void TstMedia::sideBySideImage()
{
    fillkey::Settings s;
    const fillkey::Pair p = fillkey::split(solid(QSize(10, 4), QColor(255, 255, 255, 255)), s);
    const QImage both = fillkey::sideBySide(p);
    QCOMPARE(both.size(), QSize(20, 4));
}

void TstMedia::keyPairing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString fill = dir.filePath("Titre_Fill.png");
    touch(fill);
    touch(dir.filePath("Titre_Key.png"));
    QCOMPARE(fillkey::findKeyFor(fill), dir.filePath("Titre_Key.png"));
    const QString logo = dir.filePath("logo.tga");
    touch(logo);
    touch(dir.filePath("logo_alpha.png"));
    QCOMPARE(fillkey::findKeyFor(logo), dir.filePath("logo_alpha.png"));
    touch(dir.filePath("seul.png"));
    QVERIFY(fillkey::findKeyFor(dir.filePath("seul.png")).isEmpty());
    QVERIFY(fillkey::looksLikeKey("habillage_key.png"));
    QVERIFY(fillkey::looksLikeKey("/x/Logo-MASK.tga"));
    QVERIFY(!fillkey::looksLikeKey("/x/keyboard.png"));
    QVERIFY(!fillkey::looksLikeKey("/x/monkey.png"));
}

// ---------------------------------------------------------------------------
// Entrées / sorties
// ---------------------------------------------------------------------------

void TstMedia::tgaWriter()
{
    QTemporaryDir dir;
    QImage img(3, 2, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    img.setPixel(0, 0, qRgba(10, 20, 30, 40));
    img.setPixel(2, 1, qRgba(200, 150, 100, 255));
    const QString path = dir.filePath("a.tga");
    QString err;
    QVERIFY2(imageio::writeTga(img, path, &err), qPrintable(err));
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray data = f.readAll();
    QCOMPARE(data.size(), 18 + 3 * 2 * 4 + 26);
    QCOMPARE(int(uchar(data[2])), 2);
    QCOMPARE(int(uchar(data[12])), 3);
    QCOMPARE(int(uchar(data[14])), 2);
    QCOMPARE(int(uchar(data[16])), 32);
    QCOMPARE(int(uchar(data[17])), 0x28);
    // Premier pixel (haut gauche) en BGRA.
    QCOMPARE(int(uchar(data[18])), 30);
    QCOMPARE(int(uchar(data[19])), 20);
    QCOMPARE(int(uchar(data[20])), 10);
    QCOMPARE(int(uchar(data[21])), 40);
    QVERIFY(data.endsWith(QByteArray("TRUEVISION-XFILE.") + '\0'));

    // Image opaque : 24 bits.
    QVERIFY(imageio::writeTga(solid(QSize(4, 4), Qt::red).convertToFormat(QImage::Format_RGB32), dir.filePath("b.tga")));
    QFile f2(dir.filePath("b.tga"));
    QVERIFY(f2.open(QIODevice::ReadOnly));
    QCOMPARE(f2.size(), qint64(18 + 4 * 4 * 3 + 26));

    if (QImageReader::supportedImageFormats().contains("tga")) {
        const QImage back(path);
        QVERIFY(!back.isNull());
        QCOMPARE(back.size(), QSize(3, 2));
        QCOMPARE(qRed(back.pixel(2, 1)), 200);
        QCOMPARE(qAlpha(back.pixel(2, 1)), 255);
    }
}

void TstMedia::jpegFlattensAlpha()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("a.jpg");
    QVERIFY(imageio::write(solid(QSize(16, 16), QColor(0, 0, 0, 0)), path, "jpg", 90, Qt::white));
    const QImage back(path);
    QVERIFY(!back.isNull());
    QVERIFY(qRed(back.pixel(8, 8)) > 245);
    QVERIFY(imageio::canWrite("png"));
    QVERIFY(imageio::canWrite("tga"));
    QCOMPARE(imageio::extensionFor("jpeg"), QStringLiteral("jpg"));
    QVERIFY(imageio::formatHasAlpha("tga"));
    QVERIFY(!imageio::formatHasAlpha("jpg"));
}

void TstMedia::uniquePaths()
{
    QTemporaryDir dir;
    QCOMPARE(imageio::uniquePath(dir.path(), "x", "png"), dir.filePath("x.png"));
    touch(dir.filePath("x.png"));
    QCOMPARE(imageio::uniquePath(dir.path(), "x", "png"), dir.filePath("x (2).png"));
}

// ---------------------------------------------------------------------------
// Redimensionneur
// ---------------------------------------------------------------------------

void TstMedia::geometryModes()
{
    resize::Spec s;
    s.mode = resize::Mode::Percent;
    s.percent = 50;
    QCOMPARE(resize::compute(QSize(4000, 3000), s).canvas, QSize(2000, 1500));
    s.percent = 200;
    QCOMPARE(resize::compute(QSize(400, 300), s).canvas, QSize(400, 300)); // jamais agrandie
    s.noUpscale = false;
    QCOMPARE(resize::compute(QSize(400, 300), s).canvas, QSize(800, 600));

    s.noUpscale = true;
    s.mode = resize::Mode::Width;
    s.size = QSize(1000, 1);
    QCOMPARE(resize::compute(QSize(4000, 3000), s).canvas, QSize(1000, 750));
    s.mode = resize::Mode::Height;
    s.size = QSize(1, 600);
    QCOMPARE(resize::compute(QSize(4000, 3000), s).canvas, QSize(800, 600));
    s.mode = resize::Mode::LongEdge;
    s.size = QSize(1200, 1);
    QCOMPARE(resize::compute(QSize(3000, 4000), s).canvas, QSize(900, 1200));
    QVERIFY(!resize::compute(QSize(), s).valid());
}

void TstMedia::geometryExact()
{
    resize::Spec s;
    s.mode = resize::Mode::Exact;
    s.size = QSize(1920, 1080);
    s.fit = resize::Fit::Contain;
    QCOMPARE(resize::compute(QSize(4000, 3000), s).canvas, QSize(1440, 1080));

    s.fit = resize::Fit::Cover;
    resize::Geometry g = resize::compute(QSize(4000, 3000), s);
    QCOMPARE(g.canvas, QSize(1920, 1080));
    QCOMPARE(g.scaled, QSize(1920, 1440));
    QCOMPARE(g.crop, QRect(0, 180, 1920, 1080));
    // Cover sans agrandissement : recadrage au bon ratio à la taille de la source.
    g = resize::compute(QSize(1000, 1000), s);
    QCOMPARE(g.canvas, QSize(1000, 563));
    QCOMPARE(g.scaled, QSize(1000, 1000));

    s.fit = resize::Fit::Stretch;
    QCOMPARE(resize::compute(QSize(4000, 3000), s).canvas, QSize(1920, 1080));

    s.fit = resize::Fit::Pad;
    g = resize::compute(QSize(4000, 3000), s);
    QCOMPARE(g.canvas, QSize(1920, 1080));
    QCOMPARE(g.scaled, QSize(1440, 1080));
    QCOMPARE(g.offset, QPoint(240, 0));
}

void TstMedia::lanczosKeepsFlatColors()
{
    const QImage src = solid(QSize(301, 157), QColor(37, 140, 220));
    for (const QSize &target : {QSize(97, 51), QSize(640, 333)}) {
        const QImage out = resize::lanczos(src, target);
        QCOMPARE(out.size(), target);
        for (const QPoint &pt : {QPoint(0, 0), QPoint(target.width() / 2, target.height() / 2),
                                 QPoint(target.width() - 1, target.height() - 1)}) {
            const QRgb p = out.pixel(pt);
            QVERIFY(qAbs(qRed(p) - 37) <= 1);
            QVERIFY(qAbs(qGreen(p) - 140) <= 1);
            QVERIFY(qAbs(qBlue(p) - 220) <= 1);
        }
    }
}

void TstMedia::lanczosNoDarkFringe()
{
    // Moitié rouge opaque, moitié transparente (couleur cachée : noir).
    QImage src(100, 20, QImage::Format_ARGB32);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 100; ++x)
            src.setPixel(x, y, x < 50 ? qRgba(255, 0, 0, 255) : qRgba(0, 0, 0, 0));
    const QImage out = resize::lanczos(src, QSize(33, 7)).convertToFormat(QImage::Format_ARGB32);
    for (int x = 0; x < out.width(); ++x) {
        const QRgb p = out.pixel(x, 3);
        if (qAlpha(p) > 40)
            QVERIFY2(qRed(p) > 225, qPrintable(QStringLiteral("x=%1 r=%2 a=%3").arg(x).arg(qRed(p)).arg(qAlpha(p))));
    }
    QCOMPARE(qAlpha(out.pixel(32, 3)), 0);
}

void TstMedia::applyPadTransparent()
{
    resize::Spec s;
    s.mode = resize::Mode::Exact;
    s.size = QSize(200, 200);
    s.fit = resize::Fit::Pad;
    s.padColor = Qt::transparent;
    s.quality = resize::Quality::Smooth;
    const QImage out = resize::apply(solid(QSize(400, 200), Qt::green), s);
    QCOMPARE(out.size(), QSize(200, 200));
    QVERIFY(out.hasAlphaChannel());
    QCOMPARE(qAlpha(out.pixel(100, 5)), 0);
    QCOMPARE(qAlpha(out.pixel(100, 100)), 255);
    // Bandes noires : image opaque.
    s.padColor = Qt::black;
    QVERIFY(!resize::apply(solid(QSize(400, 200), Qt::green).convertToFormat(QImage::Format_RGB32), s).hasAlphaChannel());
}

void TstMedia::outputNames()
{
    QCOMPARE(resize::outputName("{nom}_{l}x{h}", "photo", QSize(1920, 1080), 50), QStringLiteral("photo_1920x1080"));
    QCOMPARE(resize::outputName("{nom}-{pct}", "a", QSize(1, 1), 33.4), QStringLiteral("a-33"));
    QCOMPARE(resize::outputName("", "a", QSize(1, 1), 1), QStringLiteral("a"));
    QCOMPARE(resize::outputName("{nom}/x:y", "a", QSize(1, 1), 1), QStringLiteral("a_x_y"));
}

void TstMedia::specRoundTrip()
{
    resize::Spec s;
    s.mode = resize::Mode::LongEdge;
    s.size = QSize(1234, 567);
    s.fit = resize::Fit::Cover;
    s.padColor = QColor(1, 2, 3, 4);
    s.noUpscale = false;
    s.quality = resize::Quality::Fast;
    const resize::Spec b = resize::Spec::fromJson(s.toJson());
    QCOMPARE(int(b.mode), int(s.mode));
    QCOMPARE(b.size, s.size);
    QCOMPARE(int(b.fit), int(s.fit));
    QCOMPARE(b.padColor, s.padColor);
    QCOMPARE(b.noUpscale, false);
    QCOMPARE(int(b.quality), int(s.quality));
    QVERIFY(resize::presets().size() >= 12);

    fillkey::Settings f;
    f.fillMode = fillkey::FillMode::Straight;
    f.raster = QSize(1920, 1080);
    f.format = "tga";
    f.keyLow = 10;
    const fillkey::Settings g = fillkey::Settings::fromJson(f.toJson());
    QCOMPARE(int(g.fillMode), int(f.fillMode));
    QCOMPARE(g.raster, f.raster);
    QCOMPARE(g.format, f.format);
    QCOMPARE(g.keyLow, 10);
    QVERIFY(!fillkey::Settings::fromJson({}).raster.isValid());
}

// ---------------------------------------------------------------------------
// Dépôt de médias
// ---------------------------------------------------------------------------

void TstMedia::vaultKinds()
{
    QCOMPARE(vault::kindOf("a.MP4"), vault::Kind::Video);
    QCOMPARE(vault::kindOf("a.png"), vault::Kind::Image);
    QCOMPARE(vault::kindOf("a.flac"), vault::Kind::Audio);
    QCOMPARE(vault::kindOf("a.txt"), vault::Kind::Other);
    QCOMPARE(vault::folderFor(vault::Kind::Video), QStringLiteral("Vidéos"));
    QVERIFY(vault::isInside("/a/b/c.mp4", "/a/b"));
    QVERIFY(!vault::isInside("/a/bc/c.mp4", "/a/b"));
}

void TstMedia::vaultScanAndCopy()
{
    QTemporaryDir dir;
    touch(dir.filePath("Vidéos/clip.mp4"));
    touch(dir.filePath("Images/photo.jpg"));
    touch(dir.filePath("notes.txt"));
    touch(dir.filePath("Vidéos/en-cours.mp4.part"));
    touch(dir.filePath(".cache/thumb.png"));
    const QStringList found = vault::scan(dir.path());
    QCOMPARE(found.size(), 2);

    QTemporaryDir src;
    touch(src.filePath("son.wav"), "RIFF");
    const QString copied = vault::copyIntoVault(src.filePath("son.wav"), dir.path());
    QCOMPARE(copied, dir.filePath("Audio/son.wav"));
    QVERIFY(QFileInfo::exists(src.filePath("son.wav")));
    QCOMPARE(vault::copyIntoVault(src.filePath("son.wav"), dir.path()), dir.filePath("Audio/son (2).wav"));
    QCOMPARE(vault::indexByName(dir.path()).value("son.wav").size(), 1);
}

void TstMedia::librarySyncsVaultFolder()
{
    QTemporaryDir storage, vaultDir;
    QSettings().remove("library");
    QDir().mkpath(vaultDir.filePath("Images"));
    QImage img(32, 24, QImage::Format_RGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(vaultDir.filePath("Images/a.png")));
    QVERIFY(img.save(vaultDir.filePath("b.png")));

    {
        VideoLibraryModel model(storage.path());
        QSignalSpy synced(&model, &VideoLibraryModel::vaultSynced);
        model.setVaultDirectory(vaultDir.path());
        QVERIFY(vault::directoryChosen());
        QVERIFY(synced.wait(5000) || synced.count() > 0);
        QCOMPARE(model.rowCount(), 2);
        // Les images sont analysées sans FFmpeg : dimensions et miniature.
        QTRY_VERIFY_WITH_TIMEOUT(model.item(0).probed && model.item(1).probed, 5000);
        QCOMPARE(model.item(0).imageSize, QSize(32, 24));

        // Retirer un fichier du dépôt sans le supprimer : il ne revient pas au prochain passage.
        model.removeRows({model.rowOf(model.item(0).id)}, false);
        QCOMPARE(model.rowCount(), 1);
        synced.clear();
        model.syncVault();
        QVERIFY(synced.wait(5000));
        QCOMPARE(model.rowCount(), 1);

        // Un fichier déposé dans le dossier surveillé apparaît tout seul.
        model.setWatchVault(true);
        synced.clear();
        QVERIFY(img.save(vaultDir.filePath("Images/c.png")));
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 2, 8000);
        model.save();
    }
    // Au redémarrage : la bibliothèque est relue.
    VideoLibraryModel again(storage.path());
    again.load();
    QCOMPARE(again.rowCount(), 2);
    QSignalSpy synced(&again, &VideoLibraryModel::vaultSynced);
    again.syncVault();
    QVERIFY(synced.wait(5000));
    QCOMPARE(again.rowCount(), 2);
}

void TstMedia::libraryRelinksMissing()
{
    QTemporaryDir storage, vaultDir, outside, moved;
    QSettings().remove("library");
    vault::setDirectory(vaultDir.path());
    QImage img(8, 8, QImage::Format_RGB32);
    img.fill(Qt::blue);
    QVERIFY(img.save(outside.filePath("ext.png")));

    VideoLibraryModel model(storage.path());
    QSignalSpy imported(&model, &VideoLibraryModel::importFinished);
    QSignalSpy importedPaths(&model, &VideoLibraryModel::mediaImported);
    model.importFiles({outside.filePath("ext.png")}, false);
    QCOMPARE(importedPaths.count(), 1);
    QCOMPARE(importedPaths.first().first().toStringList(), QStringList{outside.filePath("ext.png")});
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.item(0).path, outside.filePath("ext.png"));

    // Attendre la fin de l'analyse : sous Windows, un fichier ouvert ne peut pas être déplacé.
    QTRY_VERIFY_WITH_TIMEOUT(model.item(0).probed && !model.isBusy(), 5000);
    // Le fichier est déplacé : signalé introuvable, puis retrouvé par son nom.
    QVERIFY(QFile::rename(outside.filePath("ext.png"), moved.filePath("ext.png")));
    QSignalSpy synced(&model, &VideoLibraryModel::vaultSynced);
    model.syncVault();
    QVERIFY(synced.wait(5000));
    QCOMPARE(model.missingCount(), 1);
    QCOMPARE(model.relinkMissing(moved.path()), 1);
    QCOMPARE(model.missingCount(), 0);
    QCOMPARE(model.item(0).path, moved.filePath("ext.png"));

    // Import avec copie : le fichier va dans <dépôt>/Images.
    QVERIFY(img.save(outside.filePath("copie.png")));
    imported.clear();
    model.importFiles({outside.filePath("copie.png")}, true);
    QVERIFY(imported.wait(5000) || imported.count() > 0);
    QCOMPARE(model.rowCount(), 2);
    QVERIFY(QFileInfo::exists(vaultDir.filePath("Images/copie.png")));
    // La proposition de publication reçoit le chemin de la copie dans le dépôt.
    QTRY_COMPARE_WITH_TIMEOUT(importedPaths.count(), 2, 5000);
    QCOMPARE(QFileInfo(importedPaths.last().first().toStringList().value(0)),
             QFileInfo(vaultDir.filePath("Images/copie.png")));

    model.setPublished(0, "abc123");
    QCOMPARE(model.item(0).youtubeId, QStringLiteral("abc123"));
    QTRY_VERIFY_WITH_TIMEOUT(!model.isBusy(), 5000);
    QVERIFY(QFile::remove(moved.filePath("ext.png")));
    synced.clear();
    model.syncVault();
    QVERIFY(synced.wait(5000));
    QCOMPARE(model.removeMissing(), 1);
    QCOMPARE(model.rowCount(), 1);
}

void TstMedia::secretsStoredSafely()
{
    QCOMPARE(secrets::protect(QString()), QString());
    const QString stored = secrets::protect(QStringLiteral("GOCSPX-secret"));
    QCOMPARE(secrets::unprotect(stored), QStringLiteral("GOCSPX-secret"));
    QCOMPARE(secrets::unprotect(QStringLiteral("ancienne valeur")), QStringLiteral("ancienne valeur"));
    if (secrets::available()) {
        QVERIFY(secrets::isProtected(stored));
        QVERIFY(!stored.contains(QStringLiteral("secret")));
    }
    // Ancienne valeur en clair : relue puis rechiffrée sur place.
    QSettings().setValue("youtube/clientSecret", "en-clair");
    QCOMPARE(youtube::Account::instance()->clientSecret(), QStringLiteral("en-clair"));
    if (secrets::available())
        QVERIFY(secrets::isProtected(QSettings().value("youtube/clientSecret").toString()));
    youtube::Account::instance()->setCredentials(QStringLiteral("id.apps.googleusercontent.com"), QStringLiteral("s3cr3t"));
    QCOMPARE(youtube::Account::instance()->clientSecret(), QStringLiteral("s3cr3t"));
    if (secrets::available())
        QVERIFY(!QSettings().value("youtube/clientSecret").toString().contains(QStringLiteral("s3cr3t")));
    secrets::write(QStringLiteral("test/secret"), QStringLiteral("x"));
    QCOMPARE(secrets::read(QStringLiteral("test/secret")), QStringLiteral("x"));
    secrets::remove(QStringLiteral("test/secret"));
    QVERIFY(secrets::read(QStringLiteral("test/secret")).isEmpty());
    youtube::Account::instance()->setCredentials(QString(), QString());

    // Proposition après import : toutes les vidéos cochées par défaut ; réglage mémorisé.
    YouTubeImportPrompt prompt({QStringLiteral("/tmp/a.mp4"), QStringLiteral("/tmp/b.mov")});
    QCOMPARE(prompt.selectedVideos().size(), 2);
    QVERIFY(!prompt.dontAskAgain());
    QVERIFY(askYouTubeOnImport());
    setAskYouTubeOnImport(false);
    QVERIFY(!askYouTubeOnImport());
    setAskYouTubeOnImport(true);
    YouTubeCredentialsDialog creds;
    QVERIFY(creds.findChild<YouTubeAccountWidget *>());
}

// ---------------------------------------------------------------------------
// YouTube
// ---------------------------------------------------------------------------

void TstMedia::pkceVector()
{
    // Exemple de la RFC 7636, annexe B.
    QCOMPARE(youtube::challengeFor("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
             QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
    const QByteArray v = youtube::randomVerifier();
    QVERIFY(v.size() >= 43 && v.size() <= 128);
    QVERIFY(!v.contains('+') && !v.contains('/') && !v.contains('='));
    QVERIFY(youtube::randomVerifier() != v);
}

void TstMedia::authorizationUrl()
{
    const QUrl url = youtube::authorizationUrl("cid.apps.googleusercontent.com", "http://127.0.0.1:5555", "CHAL", "st8");
    QCOMPARE(url.host(), QStringLiteral("accounts.google.com"));
    const QUrlQuery q(url);
    QCOMPARE(q.queryItemValue("client_id"), QStringLiteral("cid.apps.googleusercontent.com"));
    QCOMPARE(q.queryItemValue("redirect_uri", QUrl::FullyDecoded), QStringLiteral("http://127.0.0.1:5555"));
    QCOMPARE(q.queryItemValue("code_challenge_method"), QStringLiteral("S256"));
    QCOMPARE(q.queryItemValue("code_challenge"), QStringLiteral("CHAL"));
    QCOMPARE(q.queryItemValue("state"), QStringLiteral("st8"));
    QCOMPARE(q.queryItemValue("access_type"), QStringLiteral("offline"));
    QVERIFY(q.queryItemValue("scope", QUrl::FullyDecoded).contains("https://www.googleapis.com/auth/youtube.upload"));
    QVERIFY(url.toEncoded().contains("youtube.upload%20https"));
}

void TstMedia::redirectParsing()
{
    youtube::Redirect r = youtube::parseRedirect("GET /?state=abc&code=4%2F0AX-y_z&scope=x HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    QVERIFY(r.valid);
    QCOMPARE(r.code, QStringLiteral("4/0AX-y_z"));
    QCOMPARE(r.state, QStringLiteral("abc"));
    r = youtube::parseRedirect("GET /?error=access_denied&state=abc HTTP/1.1\r\n\r\n");
    QVERIFY(r.valid);
    QCOMPARE(r.error, QStringLiteral("access_denied"));
    QVERIFY(!youtube::parseRedirect("GET /favicon.ico HTTP/1.1\r\n\r\n").valid);
    QVERIFY(!youtube::parseRedirect("POST /?code=1 HTTP/1.1\r\n\r\n").valid);
}

void TstMedia::videoResource()
{
    youtube::Metadata m;
    m.title = "  Mon concert  ";
    m.description = "Live";
    m.tags = {"live", " ", "concert"};
    m.privacy = "unlisted";
    m.categoryId = "10";
    QJsonObject o = youtube::videoResource(m);
    QCOMPARE(o["snippet"].toObject()["title"].toString(), QStringLiteral("Mon concert"));
    QCOMPARE(o["snippet"].toObject()["tags"].toArray().size(), 2);
    QCOMPARE(o["snippet"].toObject()["categoryId"].toString(), QStringLiteral("10"));
    QCOMPARE(o["status"].toObject()["privacyStatus"].toString(), QStringLiteral("unlisted"));
    QCOMPARE(o["status"].toObject()["selfDeclaredMadeForKids"].toBool(), false);
    QVERIFY(!o["status"].toObject().contains("publishAt"));
    // Publication programmée : la vidéo reste privée jusqu'à la date.
    m.publishAt = QDateTime(QDate(2030, 1, 2), QTime(3, 4, 5), Qt::UTC);
    o = youtube::videoResource(m);
    QCOMPARE(o["status"].toObject()["privacyStatus"].toString(), QStringLiteral("private"));
    QCOMPARE(o["status"].toObject()["publishAt"].toString(), QStringLiteral("2030-01-02T03:04:05Z"));
}

void TstMedia::validation()
{
    youtube::Metadata m;
    QVERIFY(!youtube::validate(m).isEmpty());
    m.title = "Ok";
    QVERIFY(youtube::validate(m).isEmpty());
    m.title = QString(101, 'a');
    QVERIFY(!youtube::validate(m).isEmpty());
    m.title = "a <b>";
    QVERIFY(!youtube::validate(m).isEmpty());
    m.title = "Ok";
    m.publishAt = QDateTime::currentDateTime().addSecs(-60);
    QVERIFY(!youtube::validate(m).isEmpty());
    m.publishAt = {};
    m.thumbnail = "/nexiste/pas.jpg";
    QVERIFY(!youtube::validate(m).isEmpty());
    QTemporaryDir dir;
    m.thumbnail = dir.filePath("t.gif");
    touch(m.thumbnail);
    QVERIFY(!youtube::validate(m).isEmpty());
    m.thumbnail = dir.filePath("t.jpg");
    touch(m.thumbnail);
    QVERIFY(youtube::validate(m).isEmpty());
}

void TstMedia::errorMessages()
{
    QVERIFY(youtube::errorMessage(403, "{\"error\":{\"code\":403,\"message\":\"x\",\"errors\":[{\"reason\":\"quotaExceeded\"}]}}")
                .contains("Quota"));
    QVERIFY(youtube::errorMessage(400, "{\"error\":\"invalid_grant\",\"error_description\":\"Bad\"}").contains("reconnectez"));
    QVERIFY(youtube::errorMessage(401, "{\"error\":\"invalid_client\"}").contains("ID client"));
    QVERIFY(youtube::errorMessage(500, "").contains("500"));
    QVERIFY(youtube::errorMessage(0, "").contains("connexion"));
    QCOMPARE(youtube::watchUrl("abc"), QStringLiteral("https://youtu.be/abc"));
}

void TstMedia::signInLoopback()
{
    FakeHttp google;
    youtube::Endpoints &e = youtube::endpoints();
    const youtube::Endpoints saved = e;
    e.token = QUrl(google.base() + "/token");
    e.api = QUrl(google.base() + "/youtube/v3");
    google.handler = [](const FakeHttp::Request &r) -> FakeHttp::Response {
        if (r.path == "/token") {
            const QUrlQuery q(QString::fromUtf8(r.body));
            if (q.queryItemValue("grant_type") != "authorization_code" || q.queryItemValue("code") != "LE-CODE"
                || q.queryItemValue("code_verifier").isEmpty() || q.queryItemValue("client_secret") != "secret")
                return {400, {}, "{\"error\":\"invalid_grant\"}"};
            return {200, {{"Content-Type", "application/json"}},
                    "{\"access_token\":\"AT1\",\"expires_in\":3599,\"refresh_token\":\"RT1\"}"};
        }
        if (r.path.startsWith("/youtube/v3/channels") && r.headers.value("authorization") == "Bearer AT1")
            return {200, {}, "{\"items\":[{\"snippet\":{\"title\":\"Ma chaîne\"}}]}"};
        return {404, {}, {}};
    };

    auto *account = youtube::Account::instance();
    account->setCredentials("cid", "secret");
    QVERIFY(account->hasCredentials());
    QVERIFY(!account->isSignedIn());
    QUrl opened;
    account->openBrowser = [&opened](const QUrl &u) { opened = u; };
    QSignalSpy ok(account, &youtube::Account::signedIn);
    account->signIn();
    QVERIFY(account->isBusy());
    QVERIFY(opened.isValid());
    const QUrlQuery q(opened);
    const QUrl redirect(q.queryItemValue("redirect_uri", QUrl::FullyDecoded));
    QCOMPARE(redirect.host(), QStringLiteral("127.0.0.1"));

    // Le navigateur revient sur le serveur local avec le code.
    QTcpSocket browser;
    browser.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
    QVERIFY(browser.waitForConnected(3000));
    browser.write("GET /?code=LE-CODE&state=" + q.queryItemValue("state").toUtf8() + " HTTP/1.1\r\nHost: x\r\n\r\n");
    QTRY_VERIFY_WITH_TIMEOUT(browser.bytesAvailable() > 0 || browser.state() != QAbstractSocket::ConnectedState, 3000);
    QVERIFY(browser.readAll().contains("200 OK"));
    QTRY_VERIFY_WITH_TIMEOUT(ok.count() > 0, 5000);
    QVERIFY(account->isSignedIn());
    QTRY_COMPARE_WITH_TIMEOUT(account->channelTitle(), QStringLiteral("Ma chaîne"), 3000);
    // Jeton de renouvellement gardé chiffré sur le disque (DPAPI sous Windows).
    QCOMPARE(secrets::read(QStringLiteral("youtube/refreshToken")), QStringLiteral("RT1"));
    if (secrets::available())
        QVERIFY(!QSettings().value("youtube/refreshToken").toString().contains(QStringLiteral("RT1")));

    // Le jeton d'accès en mémoire est réutilisé.
    QString token;
    account->withAccessToken(this, [&token](const QString &t, const QString &) { token = t; });
    QCOMPARE(token, QStringLiteral("AT1"));
    e = saved;
}

void TstMedia::resumableUpload()
{
    FakeHttp google;
    youtube::Endpoints &e = youtube::endpoints();
    const youtube::Endpoints saved = e;
    e.token = QUrl(google.base() + "/token");
    e.upload = QUrl(google.base() + "/upload/youtube/v3");

    auto *account = youtube::Account::instance();
    account->setCredentials("cid2", "secret2"); // nouveau projet : jetons oubliés
    QVERIFY(!account->isSignedIn());
    QSettings().setValue("youtube/refreshToken", "RT-upload");
    QVERIFY(account->isSignedIn());

    QTemporaryDir dir;
    const QByteArray video = QByteArray("0123456789") + QByteArray(5000, 'v');
    touch(dir.filePath("clip.mp4"), video);
    QByteArray received;
    int puts = 0;
    QJsonObject metadata;
    const QString session = "/upload/session-1";
    google.handler = [&](const FakeHttp::Request &r) -> FakeHttp::Response {
        if (r.path == "/token") {
            const QUrlQuery q(QString::fromUtf8(r.body));
            if (q.queryItemValue("grant_type") != "refresh_token" || q.queryItemValue("refresh_token") != "RT-upload")
                return {400, {}, "{\"error\":\"invalid_grant\"}"};
            return {200, {}, "{\"access_token\":\"AT-up\",\"expires_in\":3600}"};
        }
        if (r.method == "POST" && r.path.startsWith("/upload/youtube/v3/videos")) {
            if (r.headers.value("authorization") != "Bearer AT-up" || !r.path.contains("uploadType=resumable")
                || r.headers.value("x-upload-content-length") != QByteArray::number(video.size()))
                return {401, {}, {}};
            metadata = QJsonDocument::fromJson(r.body).object();
            return {200, {{"Location", (google.base() + session).toUtf8()}}, {}};
        }
        if (r.method == "PUT" && r.path == session.toUtf8()) {
            ++puts;
            const QByteArray range = r.headers.value("content-range");
            if (puts == 1) {
                // Première tentative : on ne garde que 10 octets puis « erreur serveur ».
                received = r.body.left(10);
                return {503, {}, {}};
            }
            if (range.startsWith("bytes */"))
                return {308, {{"Range", "bytes=0-" + QByteArray::number(received.size() - 1)}}, {}};
            if (!range.startsWith("bytes " + QByteArray::number(received.size()) + "-"))
                return {400, {}, "{\"error\":{\"message\":\"mauvais décalage\"}}"};
            received += r.body;
            return {200, {}, "{\"id\":\"VID42\",\"kind\":\"youtube#video\"}"};
        }
        return {404, {}, {}};
    };

    youtube::Uploader up;
    QSignalSpy done(&up, &youtube::Uploader::finished);
    QSignalSpy failed(&up, &youtube::Uploader::failed);
    youtube::Metadata m;
    m.title = "Essai";
    m.privacy = "private";
    up.start(dir.filePath("clip.mp4"), m);
    QTRY_VERIFY_WITH_TIMEOUT(done.count() > 0 || failed.count() > 0, 15000);
    QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.first().first().toString()));
    QCOMPARE(done.first().first().toString(), QStringLiteral("VID42"));
    QCOMPARE(received, video);
    QCOMPARE(metadata["snippet"].toObject()["title"].toString(), QStringLiteral("Essai"));
    QVERIFY(!up.isRunning());

    // Erreur définitive (quota) : message lisible, pas de nouvelle tentative.
    google.handler = [&](const FakeHttp::Request &r) -> FakeHttp::Response {
        if (r.method == "POST" && r.path.startsWith("/upload/youtube/v3/videos"))
            return {403, {}, "{\"error\":{\"code\":403,\"errors\":[{\"reason\":\"quotaExceeded\"}]}}"};
        return {404, {}, {}};
    };
    up.start(dir.filePath("clip.mp4"), m);
    QVERIFY(failed.wait(5000));
    QVERIFY(failed.last().first().toString().contains("Quota"));
    e = saved;
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

void TstMedia::toolsRegistered()
{
    ToolRegistry::registerBuiltinTools();
    QVERIFY(ToolRegistry::instance().find("fillkey"));
    QVERIFY(ToolRegistry::instance().find("resizer"));
    QCOMPARE(ToolRegistry::instance().find("library")->name(), QStringLiteral("Dépôt de médias"));
}

void TstMedia::pagesBuild()
{
    QTemporaryDir dir;
    QImage img(64, 32, QImage::Format_ARGB32);
    img.fill(QColor(255, 0, 0, 128));
    QVERIFY(img.save(dir.filePath("logo.png")));

    FillKeyPage fk;
    fk.openFiles({dir.filePath("logo.png"), dir.filePath("absent.txt")});
    QCOMPARE(fk.files().size(), 1);
    QCOMPARE(int(fk.settings().fillMode), int(fillkey::FillMode::Premultiplied));

    // Traitement réel : deux fichiers (fill + key) dans le dossier de sortie.
    QSettings().setValue("fillkey/outputDir", dir.filePath("sortie"));
    QSettings().setValue("fillkey/sameFolder", false);
    FillKeyPage fk2;
    fk2.openFiles({dir.filePath("logo.png")});
    QSignalSpy fkDone(&fk2, &ImageBatchPage::batchFinished);
    fk2.start();
    QVERIFY(fkDone.wait(10000));
    QCOMPARE(fkDone.first().first().toStringList().size(), 2);
    const QImage key(dir.filePath("sortie/logo_key.png"));
    QCOMPARE(key.pixel(10, 10), qRgb(128, 128, 128));
    QVERIFY(QFileInfo::exists(dir.filePath("sortie/logo_fill.png")));

    QSettings().setValue("resizer/outputDir", dir.filePath("sortie"));
    QSettings().setValue("resizer/spec", QJsonDocument(resize::Spec().toJson()).toJson()); // 50 %
    ResizerPage rs;
    rs.openFiles({dir.filePath("logo.png")});
    QCOMPARE(rs.files().size(), 1);
    QVERIFY(rs.spec().size.isValid());
    QSignalSpy rsDone(&rs, &ImageBatchPage::batchFinished);
    rs.start();
    QVERIFY(rsDone.wait(10000));
    QCOMPARE(QImage(dir.filePath("sortie/logo_32x16.png")).size(), QSize(32, 16));

    QSettings().setValue("library/vaultDir", dir.filePath("depot"));
    LibraryPage lib;
    lib.resize(1200, 800);
}

QTEST_MAIN(TstMedia)
#include "tst_media.moc"
