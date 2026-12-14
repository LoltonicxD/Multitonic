// Tests de l'outil « Régie Chauny » : base de données partagée avec le site (data.js),
// stock (avec modifications locales), planning de saison et page de l'outil.
#include <QtTest>

#include "core/ToolRegistry.h"
#include "tools/regie/RegieData.h"
#include "tools/regie/RegieTool.h"

#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSettings>
#include <QTabWidget>

using namespace mt;
using namespace mt::regie;

class TestRegie : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_regie"));
        QSettings().remove(QStringLiteral("regie"));
    }

    void cleanupTestCase()
    {
        QSettings().remove(QStringLiteral("regie"));
    }

    // La base compilée dans l'application est exactement le fichier data.js du site.
    void resourceIsTheSiteFile()
    {
        QFile res(Database::resourcePath());
        QFile src(QStringLiteral(REGIE_DATA_FILE));
        QVERIFY(res.open(QIODevice::ReadOnly));
        QVERIFY(src.open(QIODevice::ReadOnly));
        QCOMPARE(res.readAll(), src.readAll());
    }

    void siteDatabase()
    {
        QString error;
        const Database db = Database::load(QStringLiteral(REGIE_DATA_FILE), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(db.isValid());
        QCOMPARE(db.seasonYear, 2025);
        QCOMPARE(db.seasonStart(), QDate(2025, 9, 1));
        QCOMPARE(db.seasonEnd(), QDate(2026, 8, 31));
        QCOMPARE(db.seasonLabel(), QStringLiteral("2025 / 2026"));
        QVERIFY2(db.warnings.isEmpty(), qPrintable(db.warnings.join(QLatin1Char('\n'))));
        QVERIFY(db.gels.size() >= 260);
        QCOMPARE(db.types.size(), 5);

        // Chaque référence en stock existe dans le catalogue, sans doublon.
        QSet<int> refs;
        for (const Gel &g : db.gels) {
            QVERIFY2(!refs.contains(Database::refNumber(g.ref)), qPrintable(g.ref));
            refs.insert(Database::refNumber(g.ref));
            QVERIFY2(g.color.isValid(), qPrintable(g.ref));
        }
        for (const QString &s : db.stock)
            QVERIFY2(db.indexOfGel(s) >= 0, qPrintable(s));

        // Tous les événements ont une date valide, dans la saison, et un type connu (minuscules).
        for (const Event &e : db.events) {
            QVERIFY2(db.inSeason(e.date), qPrintable(e.title));
            QVERIFY2(!db.type(e.type).id.isEmpty(), qPrintable(e.title + QLatin1Char(' ') + e.type));
            QCOMPARE(e.title, e.title.trimmed());
        }
        // Coquilles corrigées du planning d'origine.
        QCOMPARE(db.eventsOn(QDate(2026, 2, 3)).value(0).title, QStringLiteral("Cornebidouille"));
        QCOMPARE(db.eventsOn(QDate(2026, 6, 13)).value(0).type, QStringLiteral("spectacle"));
        QCOMPARE(db.eventsOn(QDate(2026, 6, 14)).size(), 1);
        QCOMPARE(db.eventsInMonth(2026, 1).size(), 4);
        QCOMPARE(db.upcoming(QDate(2026, 6, 26)).size(), 2);
        QVERIFY(db.upcoming(QDate(2026, 12, 14)).isEmpty());
    }

    void parsing()
    {
        // Commentaires + « window.REGIE_DATA = {…}; », ref « 7 » = « 007 », dates invalides signalées.
        const QByteArray js = "// commentaire { avec accolade }\n"
                              "window.REGIE_DATA = {\n"
                              "  \"saison\": {\"anneeDebut\": 2030, \"moisDebut\": 9},\n"
                              "  \"types\": [{\"id\": \"spectacle\", \"nom\": \"Spectacle\", \"couleur\": \"#e67e22\"}],\n"
                              "  \"stock\": [\"7\", 201],\n"
                              "  \"gelatines\": [{\"ref\": \"007\", \"nom\": \"Pale Yellow\", \"hex\": \"#FFFDD0\"},\n"
                              "                {\"ref\": \"201\", \"nom\": \"Full CT Blue\", \"hex\": \"#80B0FF\"},\n"
                              "                {\"ref\": \"202\", \"nom\": \"Half CT Blue\", \"hex\": \"#A0C4FF\"}],\n"
                              "  \"evenements\": [{\"date\": \"2030-10-02\", \"title\": \" B \", \"type\": \"Spectacle\"},\n"
                              "                  {\"date\": \"2030-06-\", \"title\": \"Sans jour\", \"type\": \"spectacle\"},\n"
                              "                  {\"date\": \"2030-09-20\", \"title\": \"A\", \"type\": \"concert\"}]\n"
                              "};\n";
        QString error;
        const Database db = Database::parse(js, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(db.seasonYear, 2030);
        QVERIFY(db.inBaseStock(QStringLiteral("007")));
        QVERIFY(db.inBaseStock(QStringLiteral("7")));
        QVERIFY(db.inBaseStock(QStringLiteral("201")));
        QVERIFY(!db.inBaseStock(QStringLiteral("202")));
        QCOMPARE(db.events.size(), 2);                       // date incomplète ignorée
        QCOMPARE(db.events.first().title, QStringLiteral("A")); // trié par date
        QCOMPARE(db.events.last().title, QStringLiteral("B"));   // espaces retirés
        QCOMPARE(db.events.last().type, QStringLiteral("spectacle"));
        QCOMPARE(db.warnings.size(), 2);                      // date invalide + type inconnu

        // Virgule en trop : message avec le numéro de ligne.
        const Database bad = Database::parse("window.REGIE_DATA = {\n \"stock\": [\"1\",],\n};", &error);
        QVERIFY(!bad.isValid());
        QVERIFY(error.contains(QStringLiteral("ligne 2")));
    }

    void localStock()
    {
        QSettings().remove(QStringLiteral("regie"));
        const Database db = Database::parse("{\"stock\": [\"7\"], \"gelatines\": ["
                                            "{\"ref\": \"007\", \"nom\": \"A\", \"hex\": \"#FFFFFF\"},"
                                            "{\"ref\": \"010\", \"nom\": \"B\", \"hex\": \"#FFD700\"}]}");
        {
            Stock s(&db);
            QCOMPARE(s.count(), 1);
            s.setInStock(QStringLiteral("010"), true);
            s.setInStock(QStringLiteral("7"), false);
            QVERIFY(s.hasLocalChanges());
            QVERIFY(s.inStock(QStringLiteral("10")));
            QVERIFY(!s.inStock(QStringLiteral("007")));
            QCOMPARE(s.exportList(), QStringLiteral("\"010\""));
        }
        {
            // Enregistré dans les réglages, puis retour à la base.
            Stock s(&db);
            QVERIFY(s.inStock(QStringLiteral("010")));
            QVERIFY(s.isModified(QStringLiteral("007")));
            s.setInStock(QStringLiteral("007"), true); // remis comme dans la base : plus « modifié »
            QVERIFY(!s.isModified(QStringLiteral("007")));
            s.resetLocalChanges();
            QVERIFY(!s.hasLocalChanges());
            QCOMPARE(s.exportList(), QStringLiteral("\"007\""));
        }
    }

    void defaultMonth()
    {
        const Database db = Database::load(QStringLiteral(REGIE_DATA_FILE));
        QCOMPARE(RegiePage::defaultMonth(db, QDate(2026, 3, 10)), QDate(2026, 3, 1));  // pendant la saison
        QCOMPARE(RegiePage::defaultMonth(db, QDate(2025, 6, 1)), QDate(2026, 1, 1));   // avant : 1er mois avec événements
        QCOMPARE(RegiePage::defaultMonth(db, QDate(2026, 12, 14)), QDate(2026, 1, 1)); // après la saison
    }

    void toolAndPage()
    {
        QSettings().remove(QStringLiteral("regie"));
        ToolRegistry::registerBuiltinTools();
        Tool *tool = ToolRegistry::instance().find(QStringLiteral("regie"));
        QVERIFY(tool);
        QVERIFY(tool->availableOnMobile());
        QCOMPARE(ToolRegistry::categoryOf(tool->id()), QStringLiteral("live"));
        QVERIFY(ToolRegistry::matches(*tool, QStringLiteral("gelatines")));
        QVERIFY(ToolRegistry::matches(*tool, QStringLiteral("chauny")));

        RegiePage page;
        QCOMPARE(page.tabs()->count(), 3);
        const int total = int(page.database().gels.size());
        QCOMPARE(page.gelFilter()->rowCount(), total);
        QCOMPARE(page.countLabel()->text(), QStringLiteral("%1 gélatine(s) trouvée(s)").arg(total));

        // Filtres du site : en stock uniquement, recherche par référence ou par nom.
        page.setStockOnly(true);
        QCOMPARE(page.gelFilter()->rowCount(), page.stock().count());
        page.setStockOnly(false);
        page.searchField()->setText(QStringLiteral("blue"));
        QVERIFY(page.gelFilter()->rowCount() > 10);
        for (int i = 0; i < page.gelFilter()->rowCount(); ++i)
            QVERIFY(page.gelFilter()->index(i, 0).data(GelModel::NameRole).toString().contains(
                QStringLiteral("blue"), Qt::CaseInsensitive));
        page.searchField()->setText(QStringLiteral("204"));
        QCOMPARE(page.gelFilter()->rowCount(), 1);

        // Changer l'état d'une gélatine en stock la fait sortir du filtre « en stock ».
        page.searchField()->clear();
        page.setStockOnly(true);
        const int before = page.gelFilter()->rowCount();
        page.toggleStock(QStringLiteral("204"));
        QCOMPARE(page.gelFilter()->rowCount(), before - 1);
        page.toggleStock(QStringLiteral("204"));
        QCOMPARE(page.gelFilter()->rowCount(), before);
        QVERIFY(!page.stock().hasLocalChanges());

        // Planning : janvier 2026 a 4 événements.
        page.showMonth(2026, 1);
        QCOMPARE(page.calendar()->month(), 1);
        QCOMPARE(page.monthEvents()->count(), 4);
        QCOMPARE(page.calendar()->dateAt(QPoint(-5, -5)), QDate());
    }

    void webSiteExtraction()
    {
        QString error;
        const QString index = RegiePage::extractWebSite(&error);
        QVERIFY2(!index.isEmpty(), qPrintable(error));
        const QDir dir = QFileInfo(index).dir();
        for (const char *f : {"index.html", "stock.html", "planning.html", "style.css", "chauny.png", "data.js"})
            QVERIFY2(dir.exists(QString::fromLatin1(f)), f);
        // Les pages lisent la base partagée.
        QFile stock(dir.filePath(QStringLiteral("stock.html")));
        QVERIFY(stock.open(QIODevice::ReadOnly));
        const QByteArray html = stock.readAll();
        QVERIFY(html.contains("src=\"data.js\""));
        QVERIFY(html.contains("REGIE_DATA.gelatines"));
    }
};

QTEST_MAIN(TestRegie)
#include "tst_regie.moc"
