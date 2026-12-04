// Tests de l'outil « Plan de feu et régie » : bibliothèque, câblage, fichiers, adressage DMX,
// géométrie des câbles, scène (annuler / copier-coller) et exports PNG / SVG / PDF.

#include "tools/schema/Document.h"
#include "tools/schema/Export.h"
#include "tools/schema/Illustrations.h"
#include "tools/schema/Library.h"
#include "tools/schema/Painter.h"
#include "tools/schema/Panels.h"
#include "tools/schema/Scene.h"
#include "tools/schema/SchemaPage.h"

#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QPainter>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace mt::schema;

class TestSchema : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void libraryHasRequestedEquipment()
    {
        // Matériel demandé explicitement.
        const QStringList ids = {QStringLiteral("bmd_hyperdeck_mini"), QStringLiteral("ross_carbonite"),
                                 QStringLiteral("ross_graphite"), QStringLiteral("ross_opengear"),
                                 QStringLiteral("ross_xpression"), QStringLiteral("vmix"),
                                 QStringLiteral("sony_rcp1500"), QStringLiteral("sony_xvs6000"),
                                 QStringLiteral("evs_xtvia"), QStringLiteral("evs_lsm_remote"),
                                 QStringLiteral("evs_ipdirector"), QStringLiteral("lawo_vsm_server"),
                                 QStringLiteral("lawo_vsm_panel"), QStringLiteral("pana_ue150"),
                                 QStringLiteral("pana_rp150"), QStringLiteral("tek_spg8000a"),
                                 QStringLiteral("frame_sync"), QStringLiteral("bmd_videohub_40"),
                                 QStringLiteral("patch_video"), QStringLiteral("mixer_12fx")};
        for (const auto &id : ids)
            QVERIFY2(Library::find(id), qPrintable(id));
        QVERIFY(Library::all().size() >= 100);
        QVERIFY(Library::categories(Mode::Video).size() >= 12);
        QVERIFY(Library::categories(Mode::Lighting).size() >= 5);
    }

    void libraryIsConsistent()
    {
        QSet<QString> ids;
        for (const auto &t : Library::all()) {
            QVERIFY2(!ids.contains(t.id), qPrintable(t.id));
            ids.insert(t.id);
            QVERIFY(!t.name.isEmpty());
            QVERIFY(t.color.isValid());
            if (t.kind == Kind::Fixture) {
                QVERIFY(t.symbol != Symbol::None);
                QVERIFY(t.power > 0);
            }
            // Identifiants de ports uniques, même au maximum de ports.
            QHash<QString, int> maxCounts;
            for (const auto &g : t.ports) {
                QVERIFY(g.maxCount >= g.count);
                maxCounts.insert(g.key, g.maxCount);
            }
            QSet<QString> portIds;
            for (const auto &p : expandPorts(t, maxCounts)) {
                QVERIFY2(!portIds.contains(p.id), qPrintable(t.id + QStringLiteral(" / ") + p.id));
                portIds.insert(p.id);
            }
        }
    }

    void routerHasFortyByForty()
    {
        const Template *t = Library::find(QStringLiteral("bmd_videohub_40"));
        int in = 0, out = 0;
        for (const auto &p : expandPorts(*t)) {
            if (p.signal == Signal::SDI && p.dir == Dir::In)
                ++in;
            if (p.signal == Signal::SDI && p.dir == Dir::Out)
                ++out;
        }
        QCOMPARE(in, 40);
        QCOMPARE(out, 40);
    }

    void connectRules()
    {
        Document d;
        const QString cam = d.addElement(QStringLiteral("pana_ue150"), {0, 0}).uid;
        const QString hd = d.addElement(QStringLiteral("bmd_hyperdeck_mini"), {300, 0}).uid;
        const QString hd2 = d.addElement(QStringLiteral("bmd_hyperdeck_mini"), {300, 300}).uid;
        QCOMPARE(d.element(cam)->label, QStringLiteral("PTZ 1"));
        QCOMPARE(d.element(hd2)->label, QStringLiteral("HYPERDECK 2"));

        QString why;
        QVERIFY(!d.canConnect(hd, QStringLiteral("sdi"), hd2, QStringLiteral("sdi"), &why)); // deux entrées
        QVERIFY(!why.isEmpty());
        QVERIFY(!d.canConnect(cam, QStringLiteral("hdmi"), hd, QStringLiteral("sdi"))); // HDMI → SDI
        QVERIFY(!d.canConnect(hd, QStringLiteral("sdi"), hd, QStringLiteral("out1")));  // lui-même

        // Ordre inversé : le câble part quand même de la sortie.
        const QString c = d.connect(hd, QStringLiteral("sdi"), cam, QStringLiteral("sdi12"));
        QVERIFY(!c.isEmpty());
        QCOMPARE(d.cable(c)->fromEl, cam);
        QCOMPARE(d.cable(c)->toPort, QStringLiteral("sdi"));
        QCOMPARE(d.cableSignal(*d.cable(c)), Signal::SDI);
        // Un port ne prend qu'un câble.
        QVERIFY(!d.canConnect(cam, QStringLiteral("sdi12"), hd2, QStringLiteral("sdi")));
        // Le réseau se branche sur l'Ethernet (NDI → switch).
        const QString sw = d.addElement(QStringLiteral("switch24"), {600, 0}).uid;
        QVERIFY(!d.connect(cam, QStringLiteral("ip"), sw, QStringLiteral("a1")).isEmpty());

        // Supprimer un appareil supprime ses câbles.
        d.removeElement(cam);
        QCOMPARE(d.cables.size(), 0);
    }

    void pruneAfterReducingPorts()
    {
        Document d;
        const QString xvs = d.addElement(QStringLiteral("sony_xvs6000"), {0, 0}).uid;
        const QString hub = d.addElement(QStringLiteral("bmd_videohub_40"), {400, 0}).uid;
        d.element(xvs)->detailed = true; // boîtier avec ports : sa hauteur suit le nombre de ports
        QVERIFY(!d.connect(hub, QStringLiteral("out20"), xvs, QStringLiteral("in20")).isEmpty());
        QVERIFY(!d.connect(hub, QStringLiteral("out2"), xvs, QStringLiteral("in2")).isEmpty());
        d.element(xvs)->portCounts.insert(QStringLiteral("in"), 10);
        QCOMPARE(d.pruneCables(), 1);
        QCOMPARE(d.cables.size(), 1);
        // Plus de ports : la boîte grandit.
        const double h10 = geom::deviceSize(*d.element(xvs)).height();
        d.element(xvs)->portCounts.insert(QStringLiteral("in"), 40);
        QVERIFY(geom::deviceSize(*d.element(xvs)).height() > h10);
    }

    void jsonRoundTrip_data()
    {
        QTest::addColumn<int>("mode");
        QTest::newRow("régie") << int(Mode::Video);
        QTest::newRow("plan de feu") << int(Mode::Lighting);
    }

    void jsonRoundTrip()
    {
        QFETCH(int, mode);
        const Document d = Document::example(Mode(mode));
        QVERIFY(d.elements.size() > 10);
        if (Mode(mode) == Mode::Video)
            QVERIFY(d.cables.size() > 20);
        const QJsonObject j = d.toJson();
        const Document back = Document::fromJson(j);
        QCOMPARE(back.toJson(), j);

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("test.mtschema"));
        QVERIFY(d.save(path));
        const auto loaded = Document::load(path);
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->toJson(), j);

        // Un fichier qui n'est pas un schéma est refusé.
        QFile f(dir.filePath(QStringLiteral("bad.mtschema")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"format\": \"autre\"}");
        f.close();
        QString err;
        QVERIFY(!Document::load(f.fileName(), &err).has_value());
        QVERIFY(!err.isEmpty());
    }

    void exampleRegieIsClean()
    {
        const Document d = Document::example(Mode::Video);
        QCOMPARE(d.cables.size(), 41); // tous les câbles de l'exemple sont valides
        QVERIFY2(d.checks().isEmpty(), qPrintable(d.checks().join('\n')));
        const auto legend = d.legend();
        QVERIFY(legend.size() >= 5); // SDI, fibre, synchro, Ethernet, audio, contrôle…
    }

    void lightingNumberingAndAddressing()
    {
        Document d = Document::example(Mode::Lighting);
        QVERIFY(d.fixtureCount() >= 30);
        QVERIFY2(d.checks().isEmpty(), qPrintable(d.checks().join('\n')));
        // Les circuits commencent à la face, à jardin.
        const Element *first = nullptr;
        for (const auto &e : d.elements)
            if (e.channel == 1)
                first = &e;
        QVERIFY(first);
        QCOMPARE(first->templateId, QStringLiteral("decoupe_614"));
        QVERIFY(first->pos.x() < 0);
        QVERIFY(d.totalPower() > 20000);

        // Beaucoup de lyres : on passe à l'univers suivant sans chevauchement.
        Document big;
        for (int i = 0; i < 20; ++i)
            big.addElement(QStringLiteral("lyre_spot"), QPointF(i * 60, 0));
        big.autoNumberChannels();
        big.autoAddress();
        QVERIFY(big.checks().isEmpty());
        int maxUniverse = 0;
        for (const auto &e : big.elements) {
            QVERIFY(e.address >= 1);
            QVERIFY(e.address + 39 - 1 <= 512);
            maxUniverse = qMax(maxUniverse, e.universe);
        }
        QCOMPARE(maxUniverse, 2); // 13 lyres de 39 canaux par univers
        // Chevauchement détecté.
        big.elements[1].address = big.elements[0].address + 1;
        big.elements[1].universe = big.elements[0].universe;
        QVERIFY(!big.checks().isEmpty());
    }

    void cableRouting()
    {
        // Cas normal : trois segments orthogonaux.
        auto pts = geom::orthogonalRoute({0, 0}, 1, {200, 100}, -1, 0);
        QCOMPARE(pts.size(), 4);
        QCOMPARE(pts.first(), QPointF(0, 0));
        QCOMPARE(pts.last(), QPointF(200, 100));
        for (int i = 1; i < pts.size(); ++i)
            QVERIFY(qFuzzyCompare(pts[i].x() + 1, pts[i - 1].x() + 1) || qFuzzyCompare(pts[i].y() + 1, pts[i - 1].y() + 1));
        // Le décalage déplace le tronçon vertical.
        auto bent = geom::orthogonalRoute({0, 0}, 1, {200, 100}, -1, 30);
        QCOMPARE(bent[1].x(), pts[1].x() + 30);
        // Retour en arrière : on contourne.
        auto back = geom::orthogonalRoute({300, 0}, 1, {0, 200}, -1, 0);
        QCOMPARE(back.size(), 6);
        QVERIFY(!geom::bendIsHorizontalDrag({300, 0}, 1, {0, 200}, -1));
        const QPainterPath p = geom::cablePath({0, 0}, 1, {200, 100}, -1, 0, CableStyle::Orthogonal);
        QCOMPARE(p.pointAtPercent(0), QPointF(0, 0));
        QVERIFY(QLineF(p.pointAtPercent(1), QPointF(200, 100)).length() < 0.5);
    }

    void sceneEditing()
    {
        Scene scene;
        scene.setDocument(Document::blank(Mode::Video));
        const int before = scene.doc().elements.size();
        const QString uid = scene.addFromTemplate(QStringLiteral("evs_xtvia"), {100, 100});
        QVERIFY(!uid.isEmpty());
        QCOMPARE(scene.doc().elements.size(), before + 1);
        QCOMPARE(scene.selectedElements(), QStringList{uid});
        QVERIFY(scene.isModified());

        scene.duplicateSelection();
        QCOMPARE(scene.doc().elements.size(), before + 2);
        QCOMPARE(scene.doc().elements.last().label, QStringLiteral("EVS 2"));

        scene.undo();
        QCOMPARE(scene.doc().elements.size(), before + 1);
        scene.redo();
        QCOMPARE(scene.doc().elements.size(), before + 2);

        scene.selectUids({uid});
        scene.copySelection();
        const QPointF at(1000, 1000);
        scene.paste(&at);
        QCOMPARE(scene.doc().elements.size(), before + 3);

        scene.selectUids({uid});
        scene.deleteSelection();
        QCOMPARE(scene.doc().elements.size(), before + 2);
        QVERIFY(!scene.doc().element(uid));

        // Câble posé puis retiré avec la réduction des ports.
        const QString a = scene.addFromTemplate(QStringLiteral("bmd_videohub_20"), {0, 600});
        const QString b = scene.addFromTemplate(QStringLiteral("bmd_multiview16"), {500, 600});
        QVERIFY(!scene.doc().connect(a, QStringLiteral("out5"), b, QStringLiteral("in16")).isEmpty());
        scene.refreshAll();
        scene.commit();
        QCOMPARE(scene.doc().cables.size(), 1);
        scene.undo();
        QCOMPARE(scene.doc().cables.size(), 0);
    }

    void alignAndRotate()
    {
        Scene scene;
        scene.setDocument(Document::blank(Mode::Lighting));
        const QString a = scene.addFromTemplate(QStringLiteral("pc_1k"), {0, 0});
        const QString b = scene.addFromTemplate(QStringLiteral("pc_1k"), {100, 70});
        const QString c = scene.addFromTemplate(QStringLiteral("pc_1k"), {300, 30});
        scene.selectUids({a, b, c});
        scene.align(Align::Top);
        QCOMPARE(scene.doc().element(a)->pos.y(), scene.doc().element(b)->pos.y());
        QCOMPARE(scene.doc().element(c)->pos.y(), scene.doc().element(b)->pos.y());
        scene.distribute(Qt::Horizontal);
        const double gap1 = scene.doc().element(b)->pos.x() - scene.doc().element(a)->pos.x();
        const double gap2 = scene.doc().element(c)->pos.x() - scene.doc().element(b)->pos.x();
        QVERIFY(std::abs(gap1 - gap2) < 0.01);
        scene.rotateSelection(-90);
        QCOMPARE(scene.doc().element(a)->rotation, -90.0);
        scene.rotateSelection(-120);
        QCOMPARE(scene.doc().element(a)->rotation, 150.0);
    }

    void painterDrawsEverything()
    {
        const Style dark = Style::darkStyle();
        for (const auto &t : Library::all()) {
            const QPixmap pm = templatePreview(t, 36, dark);
            QVERIFY(!pm.isNull());
        }
        // Rendu d'un appareil : l'en-tête prend la couleur de la rubrique.
        Element e;
        e.templateId = QStringLiteral("sony_xvs6000");
        e.label = QStringLiteral("XVS");
        e.detailed = true;
        const QSizeF s = geom::deviceSize(e);
        QImage img(s.toSize() + QSize(2, 2), QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        QPainter p(&img);
        drawDevice(p, e, dark, {});
        p.end();
        const QColor head = img.pixelColor(int(s.width()) - 20, 6);
        QVERIFY(head.alpha() > 200);
        QVERIFY(head.blue() > head.green()); // violet des mélangeurs
    }

    void simpleColoredLines()
    {
        Document d;
        QVERIFY(!d.detailedView);
        const QString cam = d.addElement(QStringLiteral("pana_ue150"), {0, 0}).uid;
        const QString sw = d.addElement(QStringLiteral("bmd_mini_extreme"), {400, 200}).uid;
        QVERIFY(!d.element(cam)->detailed);
        QCOMPARE(geom::deviceSize(*d.element(cam)), QSizeF(geom::kPictureW, geom::kPictureH));

        // Trait entre deux appareils, sans ports.
        const QString red = d.addLine(cam, {}, sw, {}, QColor(Qt::red), 4);
        QVERIFY(!red.isEmpty());
        QVERIFY(d.cable(red)->isSimple());
        // Trait vers un point libre, et trait entièrement libre.
        const QString free1 = d.addLine(sw, {}, QString(), QPointF(900, 50), QColor(Qt::blue));
        const QString free2 = d.addLine(QString(), QPointF(0, 500), QString(), QPointF(300, 500), QColor(Qt::red));
        QVERIFY(!free1.isEmpty());
        QVERIFY(!free2.isEmpty());
        // Refusés : un appareil vers lui-même, un point de longueur nulle.
        QVERIFY(d.addLine(cam, {}, cam, {}, QColor(Qt::red)).isEmpty());
        QVERIFY(d.addLine(QString(), QPointF(5, 5), QString(), QPointF(6, 6), QColor(Qt::red)).isEmpty());

        // Extrémités : bords des appareils, du côté de l'autre appareil ; elles suivent les déplacements.
        QPointF a, b;
        int da = 0, db = 0;
        QVERIFY(geom::cableEnds(d, *d.cable(red), &a, &da, &b, &db));
        QCOMPARE(a.x(), geom::kPictureW);
        QCOMPARE(da, 1);
        QCOMPARE(b.x(), 400.0);
        QCOMPARE(db, -1);
        d.element(sw)->pos = QPointF(-600, 0);
        QVERIFY(geom::cableEnds(d, *d.cable(red), &a, &da, &b, &db));
        QCOMPARE(a.x(), 0.0);
        QCOMPARE(da, -1);
        QVERIFY(geom::cableEnds(d, *d.cable(free1), &a, &da, &b, &db));
        QCOMPARE(b, QPointF(900, 50));

        // Les ports restent utilisables sur un appareil en photo.
        const QString hd = d.addElement(QStringLiteral("bmd_hyperdeck_mini"), {0, 400}).uid;
        const QString sdi = d.connect(hd, QStringLiteral("sdi"), cam, QStringLiteral("sdi12"));
        QVERIFY(!sdi.isEmpty());
        QVERIFY(geom::cableEnds(d, *d.cable(sdi), &a, &da, &b, &db));

        // Légende : une ligne par couleur, plus les signaux des câbles à ports.
        d.cable(red)->label = QStringLiteral("Vidéo");
        const auto legend = d.legend();
        int colorRows = 0;
        for (const auto &r : legend)
            if (r.color.isValid()) {
                ++colorRows;
                if (r.color == QColor(Qt::red)) {
                    QCOMPARE(r.count, 2);
                    QCOMPARE(r.label, QStringLiteral("Vidéo"));
                }
            }
        QCOMPARE(colorRows, 2);
        QVERIFY(std::any_of(legend.begin(), legend.end(),
                            [](const LegendRow &r) { return !r.color.isValid() && r.signal == Signal::SDI; }));

        // Fichier : tout est conservé.
        d.cable(free1)->dash = 2;
        const QJsonObject j = d.toJson();
        Document back = Document::fromJson(j);
        QCOMPARE(back.toJson(), j);
        QCOMPARE(back.cable(free1)->freeB, QPointF(900, 50));
        QCOMPARE(back.cable(free1)->dash, 2);
        QCOMPARE(back.cable(red)->width, 4.0);
        QCOMPARE(back.cable(red)->color, QColor(Qt::red));
        QVERIFY(!back.element(cam)->detailed);

        // Pas de nettoyage des traits valides ; supprimer un appareil retire ses traits.
        QCOMPARE(d.pruneCables(), 0);
        d.removeElement(sw);
        QVERIFY(!d.cable(red));
        QVERIFY(!d.cable(free1));
        QVERIFY(d.cable(free2));

        // Vue détaillée : tous les appareils repassent en boîtiers à ports.
        d.setDetailedView(true);
        QVERIFY(d.element(cam)->detailed);
        QVERIFY(geom::deviceSize(*d.element(cam)).height() != geom::kPictureH);
    }

    void oldFilesStayDetailed()
    {
        Document d = Document::example(Mode::Video);
        QJsonObject j = d.toJson();
        j.remove(QStringLiteral("detailedView"));
        const Document old = Document::fromJson(j);
        QVERIFY(old.detailedView);
        for (const auto &e : old.elements)
            QVERIFY(e.detailed);
        QCOMPARE(old.cables.size(), d.cables.size());
    }

    void illustrationsForEveryDevice()
    {
        // Chaque appareil a une illustration qui dessine réellement quelque chose.
        for (const auto &t : Library::all()) {
            if (t.kind != Kind::Device)
                continue;
            QImage img(120, 90, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter p(&img);
            drawIllustration(p, t, QRectF(0, 0, 120, 90));
            p.end();
            int opaque = 0;
            for (int y = 0; y < img.height(); y += 3)
                for (int x = 0; x < img.width(); x += 3)
                    if (img.pixelColor(x, y).alpha() > 128)
                        ++opaque;
            QVERIFY2(opaque > 40, qPrintable(t.id));
        }
        // Familles reconnues.
        QCOMPARE(illustrationFor(*Library::find(QStringLiteral("pana_ue150"))).look, Look::PtzCamera);
        QCOMPARE(illustrationFor(*Library::find(QStringLiteral("bmd_hyperdeck_mini"))).look, Look::Rack);
        QCOMPARE(illustrationFor(*Library::find(QStringLiteral("sony_rcp1500"))).look, Look::Rcp);

        // Carte « photo » d'un appareil : l'illustration occupe la zone d'image.
        Element e;
        e.templateId = QStringLiteral("pana_ue150");
        e.label = QStringLiteral("PTZ 1");
        QImage card(geom::deviceSize(e).toSize(), QImage::Format_ARGB32_Premultiplied);
        card.fill(Qt::transparent);
        QPainter p(&card);
        drawDevice(p, e, Style::darkStyle(), {});
        p.end();
        QVERIFY(card.pixelColor(int(geom::kPictureW / 2), int(geom::kPictureImageH / 2)).alpha() > 200);
    }

    void customPhotos()
    {
        QImage src(1600, 1200, QImage::Format_RGB32);
        src.fill(QColor(200, 40, 40));
        const QByteArray data = encodePhoto(src);
        QVERIFY(!data.isEmpty());
        QVERIFY(data.size() < 400 * 1024);
        const QImage back = photoImage(data);
        QVERIFY(!back.isNull());
        QVERIFY(std::max(back.width(), back.height()) <= 640);
        QVERIFY(photoImage(QByteArray("pas une image")).isNull());

        // Photo d'un modèle mémorisée et reprise pour le prochain appareil du même modèle.
        setLibraryPhoto(QStringLiteral("pana_ue150"), data);
        QCOMPARE(libraryPhoto(QStringLiteral("pana_ue150")), data);
        Scene scene;
        scene.setDocument(Document::blank(Mode::Video));
        const QString uid = scene.addFromTemplate(QStringLiteral("pana_ue150"), {0, 0});
        QCOMPARE(scene.doc().element(uid)->photo, data);
        // La photo est enregistrée dans le fichier.
        const Document d2 = Document::fromJson(scene.doc().toJson());
        QCOMPARE(d2.element(uid)->photo, data);
        setLibraryPhoto(QStringLiteral("pana_ue150"), {});
        QVERIFY(libraryPhoto(QStringLiteral("pana_ue150")).isEmpty());
    }

    void sceneDrawsLines()
    {
        Scene scene;
        scene.setDocument(Document::blank(Mode::Video));
        const QString a = scene.addFromTemplate(QStringLiteral("pana_ue150"), {100, 100});
        const QString b = scene.addFromTemplate(QStringLiteral("bmd_mini_extreme"), {600, 100});
        const Element *ea = scene.doc().element(a);
        const Element *eb = scene.doc().element(b);
        QCOMPARE(scene.elementAt(geom::elementCenter(*ea)), a);
        QVERIFY(scene.elementAt(QPointF(-5000, -5000)).isEmpty());

        scene.setLineTool(true);
        scene.setLineColor(QColor(0x22, 0xC5, 0x5E));
        scene.setLineWidth(5);
        const int before = scene.doc().cables.size();
        scene.beginLine(a, geom::elementCenter(*ea));
        QVERIFY(scene.drawingLine());
        scene.updateLine(geom::elementCenter(*eb));
        QCOMPARE(scene.lineTarget(), b);
        scene.endLine(geom::elementCenter(*eb));
        QVERIFY(!scene.drawingLine());
        QCOMPARE(scene.doc().cables.size(), before + 1);
        const Cable &c = scene.doc().cables.last();
        QCOMPARE(c.fromEl, a);
        QCOMPARE(c.toEl, b);
        QCOMPARE(c.color, QColor(0x22, 0xC5, 0x5E));
        QCOMPARE(c.width, 5.0);
        QCOMPARE(scene.selectedCables(), QStringList{c.uid});

        // Vers le vide : point libre.
        scene.beginLine(b, geom::elementCenter(*eb));
        scene.endLine(QPointF(1200, 400));
        QCOMPARE(scene.doc().cables.size(), before + 2);
        QVERIFY(scene.doc().cables.last().toEl.isEmpty());
        // Simple clic : rien.
        scene.beginLine(a, geom::elementCenter(*ea));
        scene.endLine(geom::elementCenter(*ea));
        QCOMPARE(scene.doc().cables.size(), before + 2);

        scene.undo();
        QCOMPARE(scene.doc().cables.size(), before + 1);
        scene.setLineTool(false);

        // Copier-coller des deux appareils : le trait suit.
        scene.selectUids({a, b});
        scene.duplicateSelection();
        QCOMPARE(scene.doc().cables.size(), before + 2);

        // Passage en vue détaillée puis retour : les traits restent.
        scene.setDetailedView(true);
        QVERIFY(scene.doc().element(a)->detailed);
        QCOMPARE(scene.doc().cables.size(), before + 2);
        scene.setDetailedView(false);

        // Export avec photos et traits.
        const QImage img = renderImage(&scene);
        QVERIFY(img.width() > 500);
    }

    void exports()
    {
        Scene scene;
        scene.setDocument(Document::example(Mode::Video));
        QTemporaryDir dir;
        const QImage img = renderImage(&scene);
        QVERIFY(img.width() > 1000);
        QCOMPARE(img.pixelColor(2, 2), QColor(Qt::white)); // fond clair d'impression

        for (const QString ext : {QStringLiteral("png"), QStringLiteral("svg"), QStringLiteral("pdf")}) {
            const QString path = dir.filePath(QStringLiteral("schema.") + ext);
            QString err;
            QVERIFY2(exportTo(&scene, path, {}, &err), qPrintable(err));
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray head = f.read(4096);
            if (ext == QLatin1String("png"))
                QVERIFY(head.startsWith("\x89PNG"));
            else if (ext == QLatin1String("svg"))
                QVERIFY(head.contains("<svg"));
            else
                QVERIFY(head.startsWith("%PDF"));
        }
        // Le style de l'écran est rétabli après l'export.
        QVERIFY(scene.style().dark);
    }

    void pageOpensAndSaves()
    {
        SchemaPage page;
        page.resize(1400, 900);
        QVERIFY(!page.scene()->doc().elements.isEmpty());
        page.newDocument(Mode::Video, true);
        QVERIFY(page.scene()->doc().elements.size() > 10);
        QVERIFY(page.library()->visibleCount() > 50);
        page.library()->setFilterText(QStringLiteral("hyperdeck"));
        QVERIFY(page.library()->visibleCount() >= 3);
        page.library()->setFilterText(QString());

        page.newDocument(Mode::Lighting, true);
        QCOMPARE(page.scene()->doc().mode, Mode::Lighting);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("plan.mtschema"));
        QVERIFY(page.saveTo(path));
        QVERIFY(!page.scene()->isModified());
        page.newDocument(Mode::Video);
        QVERIFY(page.openFile(path));
        QCOMPARE(page.scene()->doc().mode, Mode::Lighting);
        QCOMPARE(page.currentPath(), path);
    }
};

QTEST_MAIN(TestSchema)
#include "tst_schema.moc"
