#include "tools/photo/Adjustments.h"
#include "tools/photo/Compositor.h"
#include "tools/photo/Document.h"
#include "tools/photo/Editor.h"
#include "tools/photo/Filters.h"
#include "tools/photo/ImageOps.h"
#include "tools/photo/LayerStyles.h"
#include "tools/photo/PhotoPage.h"
#include "tools/photo/ProjectFile.h"
#include "tools/photo/Selection.h"

#include <QPainter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace mt::photo;

namespace {

bool near(int a, int b, int tol = 2)
{
    return std::abs(a - b) <= tol;
}

bool sameColor(QRgb a, const QColor &b, int tol = 2)
{
    return near(qRed(a), b.red(), tol) && near(qGreen(a), b.green(), tol) && near(qBlue(a), b.blue(), tol)
           && near(qAlpha(a), b.alpha(), tol);
}

QRgb pixel(const QImage &img, int x, int y)
{
    return img.convertToFormat(QImage::Format_ARGB32).pixel(x, y);
}

Layer solidLayer(const QString &name, const QSize &size, const QColor &c)
{
    return makePixelLayer(name, size, c);
}

Layer groupLayer(const QString &name)
{
    Layer g;
    g.id = newLayerId();
    g.name = name;
    g.type = LayerType::Group;
    g.blend = BlendMode::PassThrough;
    return g;
}

QImage fullMask(const QSize &size, int value)
{
    QImage m(size, QImage::Format_Grayscale8);
    m.fill(value);
    return m;
}

} // namespace

class TestPhoto : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    // --- Modes de fusion (formules W3C) ---
    void blendFormulas()
    {
        QCOMPARE(blendChannel(BlendMode::Normal, 0.2f, 0.7f), 0.7f);
        QVERIFY(qFuzzyCompare(blendChannel(BlendMode::Multiply, 0.5f, 0.5f), 0.25f));
        QVERIFY(qFuzzyCompare(blendChannel(BlendMode::Screen, 0.5f, 0.5f), 0.75f));
        QCOMPARE(blendChannel(BlendMode::Darken, 0.3f, 0.6f), 0.3f);
        QCOMPARE(blendChannel(BlendMode::Lighten, 0.3f, 0.6f), 0.6f);
        QVERIFY(qFuzzyCompare(blendChannel(BlendMode::Difference, 0.8f, 0.3f), 0.5f));
        // Superposition = lumière crue avec les couches inversées.
        QVERIFY(qFuzzyCompare(blendChannel(BlendMode::Overlay, 0.25f, 0.6f), blendChannel(BlendMode::HardLight, 0.6f, 0.25f)));
        // Densité couleur + avec un blanc en source ne change rien.
        QVERIFY(qFuzzyCompare(blendChannel(BlendMode::ColorBurn, 0.4f, 1.0f), 0.4f));
        // Mode Couleur : la luminance du fond est conservée.
        const float cb[3] = {0.2f, 0.4f, 0.6f}, cs[3] = {0.9f, 0.1f, 0.1f};
        float out[3];
        blendColor(BlendMode::Color, cb, cs, out);
        QVERIFY(std::abs(luminance(out[0], out[1], out[2]) - luminance(cb[0], cb[1], cb[2])) < 0.01f);
    }

    // --- Composition : opacité, masques, écrêtage, groupes, réglages ---
    void compositeOpacity()
    {
        Document d = makeDocument({4, 4}, Qt::white);
        Layer top = solidLayer("rouge", d.size, Qt::red);
        top.opacity = 0.5;
        d.layers << top;
        const QImage out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 1, 1), QColor(255, 128, 128), 2));
    }

    void compositeBlendMultiply()
    {
        Document d = makeDocument({4, 4}, QColor(200, 200, 200));
        Layer top = solidLayer("gris", d.size, QColor(128, 128, 128));
        top.blend = BlendMode::Multiply;
        d.layers << top;
        const QImage out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 0, 0), QColor(100, 100, 100), 2));
    }

    void compositeMask()
    {
        Document d = makeDocument({8, 4}, Qt::white);
        Layer top = solidLayer("bleu", d.size, Qt::blue);
        QImage m = fullMask(d.size, 0);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
                m.scanLine(y)[x] = 255;
        top.mask = m;
        d.layers << top;
        QImage out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 1, 1), Qt::blue));
        QVERIFY(sameColor(pixel(out, 6, 1), Qt::white));
        // Masque désactivé : tout est visible.
        d.layers[1].maskEnabled = false;
        out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 6, 1), Qt::blue));
    }

    void compositeClipping()
    {
        Document d = makeDocument({8, 4}, Qt::white);
        // Base : moitié gauche opaque seulement.
        Layer base = solidLayer("base", d.size, Qt::transparent);
        QPainter(&base.image).fillRect(QRect(0, 0, 4, 4), Qt::green);
        Layer clip = solidLayer("écrêté", d.size, Qt::red);
        clip.clipped = true;
        d.layers << base << clip;
        const QImage out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 1, 1), Qt::red));   // dans la base
        QVERIFY(sameColor(pixel(out, 6, 1), Qt::white)); // hors de la base
    }

    void compositeGroupAndAdjustment()
    {
        Document d = makeDocument({4, 4}, Qt::white);
        Layer g = groupLayer("groupe");
        g.children << solidLayer("noir", d.size, Qt::black);
        Layer inv;
        inv.id = newLayerId();
        inv.type = LayerType::Adjustment;
        inv.adjustment = makeAdjustment(QStringLiteral("invert"));
        g.children << inv;
        d.layers << g;
        QImage out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 0, 0), Qt::white)); // noir inversé
        // Groupe masqué : on retrouve le fond.
        d.layers[1].visible = false;
        out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 0, 0), Qt::white));
        // Opacité du groupe à 50 % (isolé) : gris moyen sur fond blanc… avec réglage → blanc.
        d.layers[1].visible = true;
        d.layers[1].children.removeLast();
        d.layers[1].opacity = 0.5;
        d.layers[1].blend = BlendMode::Normal;
        out = Compositor().render(d);
        QVERIFY(sameColor(pixel(out, 0, 0), QColor(128, 128, 128), 2));
    }

    void layerStyleStroke()
    {
        QImage content(40, 40, QImage::Format_ARGB32_Premultiplied);
        content.fill(Qt::transparent);
        QPainter(&content).fillRect(QRect(10, 10, 20, 20), Qt::red);
        LayerStyle style;
        enableEffect(style, Effect::Stroke);
        const QImage styled = renderStyled(content, style, 1.0);
        QVERIFY(!styled.isNull());
        // Le contour extérieur ajoute des pixels opaques autour du carré.
        const QRect before = ops::opaqueBounds(content), after = ops::opaqueBounds(styled);
        QVERIFY(after.width() > before.width());
    }

    // --- Réglages ---
    void levelsAndCurves()
    {
        const auto identity = levelsTable(defaultLevels());
        QVERIFY(std::abs(identity[128] - 128.0f / 255.0f) < 0.01f);
        const auto stretched = levelsTable({50, 200, 1.0, 0, 255});
        QVERIFY(stretched[50] < 0.01f);
        QVERIFY(stretched[200] > 0.99f);
        QVERIFY(std::abs(stretched[125] - 0.5f) < 0.02f);
        const auto curve = curveTable(defaultCurve());
        QVERIFY(std::abs(curve[64] - 64.0f / 255.0f) < 0.01f);
        // Courbe en S : monotone, assombrit les ombres et éclaircit les hautes lumières.
        const auto s = curveTable({QVariantList{0, 0}, QVariantList{64, 40}, QVariantList{192, 215}, QVariantList{255, 255}});
        QVERIFY(s[64] < 64.0f / 255.0f);
        QVERIFY(s[192] > 192.0f / 255.0f);
        for (int i = 1; i < 256; ++i)
            QVERIFY(s[i] >= s[i - 1] - 1e-5f);
    }

    void adjustmentsApply()
    {
        QImage img(4, 4, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(255, 0, 0));
        QImage a = img;
        applyAdjustment(a, makeAdjustment(QStringLiteral("invert")));
        QVERIFY(sameColor(pixel(a, 0, 0), QColor(0, 255, 255)));
        QImage b = img;
        Adjustment bw = makeAdjustment(QStringLiteral("hueSaturation"));
        bw.params[QStringLiteral("saturation")] = -100;
        applyAdjustment(b, bw);
        const QRgb p = pixel(b, 0, 0);
        QVERIFY(near(qRed(p), qGreen(p), 1) && near(qGreen(p), qBlue(p), 1));
        // Chaque réglage par défaut doit produire une image valide.
        for (const auto &info : adjustmentKinds()) {
            QImage c = img;
            applyAdjustment(c, makeAdjustment(info.key));
            QVERIFY2(!c.isNull(), qPrintable(info.key));
        }
    }

    // --- Filtres ---
    void filtersRun()
    {
        QImage img(64, 48, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter(&img).fillRect(QRect(16, 12, 32, 24), QColor(30, 90, 200));
        for (const auto &f : filterKinds()) {
            const QImage out = applyFilter(f.key, img, defaultsOf(filterParams(f.key)));
            QVERIFY2(out.size() == img.size(), qPrintable(f.key));
        }
        // Un flou gaussien laisse une couleur unie inchangée.
        QImage flat(32, 32, QImage::Format_ARGB32_Premultiplied);
        flat.fill(QColor(40, 120, 220));
        QVariantMap p = defaultsOf(filterParams(QStringLiteral("gaussianBlur")));
        const QImage blurred = applyFilter(QStringLiteral("gaussianBlur"), flat, p);
        QVERIFY(sameColor(pixel(blurred, 16, 16), QColor(40, 120, 220), 2));
        QVERIFY(sameColor(pixel(blurred, 0, 0), QColor(40, 120, 220), 2));
        // Désaturation instantanée.
        const QImage gray = applyFilter(QStringLiteral("desaturate"), flat, {});
        const QRgb g = pixel(gray, 3, 3);
        QVERIFY(near(qRed(g), qBlue(g), 1));
    }

    // --- Sélections ---
    void magicWandAndSelectionOps()
    {
        QImage img(20, 10, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter(&img).fillRect(QRect(0, 0, 10, 10), Qt::black);
        const QImage m = sel::colorRange(img, QPoint(2, 2), 10, true, false);
        QCOMPARE(sel::bounds(m), QRect(0, 0, 10, 10));
        const QImage inv = sel::invert(m);
        QCOMPARE(sel::bounds(inv), QRect(10, 0, 10, 10));
        // Non contigu : deux carrés noirs séparés.
        QPainter(&img).fillRect(QRect(15, 0, 2, 2), Qt::black);
        const QImage all = sel::colorRange(img, QPoint(2, 2), 10, false, false);
        QCOMPARE(sel::bounds(all), QRect(0, 0, 17, 10));
        // Combinaisons.
        QPainterPath r1, r2;
        r1.addRect(0, 0, 10, 10);
        r2.addRect(5, 0, 10, 10);
        const QImage a = sel::fromPath({20, 10}, r1, false), b = sel::fromPath({20, 10}, r2, false);
        QCOMPARE(sel::bounds(sel::combine(a, b, sel::Mode::Add)), QRect(0, 0, 15, 10));
        QCOMPARE(sel::bounds(sel::combine(a, b, sel::Mode::Intersect)), QRect(5, 0, 5, 10));
        QCOMPARE(sel::bounds(sel::combine(a, b, sel::Mode::Subtract)), QRect(0, 0, 5, 10));
        // Dilatation.
        QPainterPath small;
        small.addRect(8, 3, 4, 4);
        const QImage grown = sel::expand(sel::fromPath({20, 10}, small, false), 2);
        QCOMPARE(sel::bounds(grown), QRect(6, 1, 8, 8));
    }

    // --- Fichiers ---
    void projectRoundTrip()
    {
        Document d = makeDocument({32, 24}, Qt::white);
        Layer px = solidLayer("pixels", d.size, QColor(10, 20, 30));
        px.opacity = 0.75;
        px.blend = BlendMode::Screen;
        px.mask = fullMask(d.size, 128);
        enableEffect(px.style, Effect::DropShadow);
        Layer g = groupLayer("groupe");
        Layer txt;
        txt.id = newLayerId();
        txt.name = "texte";
        txt.type = LayerType::Text;
        txt.text.text = QStringLiteral("Bonjour");
        g.children << txt;
        Layer adj;
        adj.id = newLayerId();
        adj.type = LayerType::Adjustment;
        adj.adjustment = makeAdjustment(QStringLiteral("curves"));
        d.layers << px << g << adj;
        d.dpi = 300;

        QTemporaryDir dir;
        const QString path = dir.filePath("test.mtphoto");
        QString err;
        QVERIFY2(io::saveProject(d, path, &err), qPrintable(err));
        Document back;
        QVERIFY2(io::loadProject(path, back, &err), qPrintable(err));
        QCOMPARE(back.size, d.size);
        QCOMPARE(back.dpi, 300.0);
        QCOMPARE(back.layers.size(), 4);
        QCOMPARE(back.layers[1].blend, BlendMode::Screen);
        QCOMPARE(back.layers[1].opacity, 0.75);
        QVERIFY(back.layers[1].hasMask());
        QVERIFY(back.layers[1].style.on[int(Effect::DropShadow)]);
        QCOMPARE(back.layers[2].type, LayerType::Group);
        QCOMPARE(back.layers[2].children.size(), 1);
        QCOMPARE(back.layers[2].children[0].text.text, QStringLiteral("Bonjour"));
        QCOMPARE(back.layers[3].adjustment.kind, QStringLiteral("curves"));
        // Le rendu est identique.
        QCOMPARE(flattenDocument(back), flattenDocument(d));
        QVERIFY(io::isProjectFile(path));
    }

    void exportFormats_data()
    {
        QTest::addColumn<QString>("format");
        QTest::newRow("png") << "png";
        QTest::newRow("jpg") << "jpg";
        QTest::newRow("webp") << "webp";
        QTest::newRow("bmp") << "bmp";
    }

    void exportFormats()
    {
        QFETCH(QString, format);
        QImage img(40, 30, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(200, 60, 20));
        QTemporaryDir dir;
        const QString path = dir.filePath("out." + format);
        io::ExportOptions opt;
        opt.format = format;
        opt.scale = 0.5;
        QString err;
        if (!io::writeImage(img, path, opt, &err)) {
            if (format == QLatin1String("webp"))
                QSKIP("WebP indisponible (ni Qt ni FFmpeg)");
            QFAIL(qPrintable(err));
        }
        const QImage back = io::readImage(path, &err);
        QVERIFY2(!back.isNull(), qPrintable(err));
        QCOMPARE(back.size(), QSize(20, 15));
        QVERIFY(sameColor(pixel(back, 10, 7), QColor(200, 60, 20), 12));
    }

    // --- Éditeur : peinture, historique, calques ---
    void editorBrushAndUndo()
    {
        Workspace ws;
        ws.setTool(ToolKind::Brush);
        ws.setForeground(Qt::red);
        ws.settings().size = 6;
        ws.settings().hardness = 100;
        ws.settings().opacity = 100;
        ws.settings().flow = 100;
        Editor ed(makeDocument({64, 64}, Qt::white), &ws);
        QCOMPARE(ed.history().size(), 1);
        ed.pointerPress(QPointF(10, 32), Qt::LeftButton, {}, 4);
        ed.pointerMove(QPointF(54, 32), Qt::LeftButton, {}, 4);
        ed.pointerRelease(QPointF(54, 32), Qt::LeftButton, {});
        QVERIFY(ed.canUndo());
        QVERIFY(ed.isModified());
        QVERIFY(sameColor(pixel(ed.mergedImage(), 32, 32), Qt::red, 4));
        QVERIFY(sameColor(pixel(ed.mergedImage(), 32, 10), Qt::white));
        ed.undo();
        QVERIFY(sameColor(pixel(ed.mergedImage(), 32, 32), Qt::white));
        ed.redo();
        QVERIFY(sameColor(pixel(ed.mergedImage(), 32, 32), Qt::red, 4));
    }

    void editorLayerOps()
    {
        Workspace ws;
        Editor ed(makeDocument({32, 32}, Qt::white), &ws);
        ed.newLayer();
        QCOMPARE(ed.doc().layerCount(), 2);
        ed.fillSelected(Qt::blue);
        ed.duplicateLayer();
        QCOMPARE(ed.doc().layerCount(), 3);
        ed.groupActive();
        QCOMPARE(ed.doc().layers.last().type, LayerType::Group);
        ed.ungroup();
        ed.mergeVisible();
        QVERIFY(sameColor(pixel(ed.mergedImage(), 5, 5), Qt::blue));
        ed.flattenImage();
        QCOMPARE(ed.doc().layerCount(), 1);
        // Sélection + effacement.
        QPainterPath p;
        p.addRect(0, 0, 16, 32);
        ed.setSelection(sel::fromPath(ed.doc().size, p, false), QStringLiteral("test"));
        ed.fillSelected(Qt::green);
        QVERIFY(sameColor(pixel(ed.mergedImage(), 4, 4), Qt::green));
        QVERIFY(sameColor(pixel(ed.mergedImage(), 24, 4), Qt::blue));
        // Taille de l'image.
        ed.deselect();
        ed.resizeImage({16, 16});
        QCOMPARE(ed.doc().size, QSize(16, 16));
        ed.rotateCanvas(90);
        QCOMPARE(ed.mergedImage().size(), QSize(16, 16));
        const int n = ed.history().size();
        ed.jumpTo(0);
        QCOMPARE(ed.doc().size, QSize(32, 32));
        QCOMPARE(ed.history().size(), n);
    }

    void editorAlign()
    {
        Workspace ws;
        Editor ed(makeDocument({100, 100}, Qt::white), &ws);
        QImage img(10, 10, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        ed.addImageLayer(img, QStringLiteral("carré"), QPoint(5, 5));
        ed.alignActive(2); // à droite
        ed.alignActive(4); // centre vertical
        const QRect b = ops::opaqueBounds(ed.active()->image).translated(ed.active()->offset);
        QCOMPARE(b.right(), 99);
        QCOMPARE(b.top(), 45);
    }

    // --- Interface : la page se construit et ouvre un document ---
    void pageSmoke()
    {
        PhotoPage page;
        page.resize(1400, 860);
        page.show();
        QCOMPARE(page.documentCount(), 0);
        Editor *e = page.addDocument(makeDocument({320, 200}, Qt::white), {}, QStringLiteral("Test"));
        QVERIFY(e);
        QCOMPARE(page.current(), e);
        e->newLayer();
        e->addTextLayer(QPointF(20, 60), QStringLiteral("Bonjour"));
        QCOMPARE(e->doc().layerCount(), 3);
        for (int i = 0; i < int(ToolKind::Count); ++i)
            page.workspace()->setTool(ToolKind(i)); // reconstruit la barre d'options pour chaque outil
        QCoreApplication::processEvents();
        e->markSaved();
        QVERIFY(page.closeAll());
        QCOMPARE(page.documentCount(), 0);
    }
};

QTEST_MAIN(TestPhoto)
#include "tst_photo.moc"
