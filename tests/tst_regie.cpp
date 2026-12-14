// Tests de l'outil « Régie Chauny » : base de données partagée avec le site (data.js),
// stock (avec modifications locales), planning de saison et page de l'outil.
#include <QtTest>

#include "core/ToolRegistry.h"
#include "tools/regie/RegieData.h"
#include "tools/regie/RegieTool.h"
#include "tools/regie/ImportDialog.h"
#include "tools/regie/ScheduleImport.h"

#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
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
        QFile::remove(UserEvents::filePath());
    }

    void cleanupTestCase()
    {
        QSettings().remove(QStringLiteral("regie"));
        QFile::remove(UserEvents::filePath());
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

    // --- Import d'un emploi du temps (0.18.0) -----------------------------------
    static Candidate only(const QList<Candidate> &list)
    {
        return list.size() == 1 ? list.first() : Candidate();
    }

    void scheduleDates()
    {
        const Database db = Database::load(QStringLiteral(REGIE_DATA_FILE));
        const ScheduleParser p(db);

        // Date en toutes lettres, avec ou sans jour ni année (année déduite de la saison 2025/2026).
        Candidate c = only(p.parse(QStringLiteral("Lundi 12 janvier 2026 : Le Loup et moi")));
        QCOMPARE(c.date, QDate(2026, 1, 12));
        QCOMPARE(c.title, QStringLiteral("Le Loup et moi"));
        QVERIFY(!c.guessedYear);
        c = only(p.parse(QStringLiteral("mardi 7 octobre - Concert de jazz 20h30")));
        QCOMPARE(c.date, QDate(2025, 10, 7));
        QCOMPARE(c.title, QStringLiteral("Concert de jazz"));
        QVERIFY(c.guessedYear);
        QCOMPARE(only(p.parse(QStringLiteral("1er février : Installation plateau"))).date, QDate(2026, 2, 1));
        QCOMPARE(only(p.parse(QStringLiteral("ven. 3 avr. Gala de danse"))).date, QDate(2026, 4, 3));
        QCOMPARE(only(p.parse(QStringLiteral("Mercredi 3 décembre — Théâtre"))).date, QDate(2025, 12, 3));

        // Dates en chiffres.
        QCOMPARE(only(p.parse(QStringLiteral("12/01/2026 Le Loup et moi"))).date, QDate(2026, 1, 12));
        QCOMPARE(only(p.parse(QStringLiteral("12.01.26 Le Loup et moi"))).date, QDate(2026, 1, 12));
        QCOMPARE(only(p.parse(QStringLiteral("2026-03-13 Coeur de scène"))).date, QDate(2026, 3, 13));
        c = only(p.parse(QStringLiteral("Le Loup et moi : 05/05")));
        QCOMPARE(c.date, QDate(2026, 5, 5));
        QCOMPARE(c.title, QStringLiteral("Le Loup et moi"));
        // Une heure n'est pas une date.
        QVERIFY(p.parse(QStringLiteral("Ouverture des portes 20.30")).isEmpty());
        QVERIFY(p.parse(QStringLiteral("Rien à signaler")).isEmpty());
        QVERIFY(p.parse(QStringLiteral("31/02/2026 Date impossible")).isEmpty());

        // Périodes : un événement par jour.
        QList<Candidate> list = p.parse(QStringLiteral("Du lundi 12 au vendredi 16 janvier 2026 : Résidence Cie Eole"));
        QCOMPARE(list.size(), 5);
        QCOMPARE(list.first().date, QDate(2026, 1, 12));
        QCOMPARE(list.last().date, QDate(2026, 1, 16));
        QCOMPARE(list.first().type, QStringLiteral("residence"));
        QVERIFY(list.first().fromRange);
        list = p.parse(QStringLiteral("28 décembre au 2 janvier : Fermeture"));
        QCOMPARE(list.size(), 6);
        QCOMPARE(list.last().date, QDate(2026, 1, 2));
        list = p.parse(QStringLiteral("12/01 - 13/01 Le Loup et moi"));
        QCOMPARE(list.size(), 2);
        list = p.parse(QStringLiteral("4 et 6 mai : Et la tortue dans tout ça"));
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(1).date, QDate(2026, 5, 6));

        // Plusieurs dates sur une ligne (colonnes d'un tableau).
        list = p.parse(QStringLiteral("12/01 Le Loup et moi   15/01 Concert"));
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0).title, QStringLiteral("Le Loup et moi"));
        QCOMPARE(list.at(1).title, QStringLiteral("Concert"));

        // « Saison 2026-2027 » dans le document : les dates sans année suivent cette saison.
        list = p.parse(QStringLiteral("Saison 2026-2027\n15 octobre Spectacle\n20 mars Concert"));
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0).date, QDate(2026, 10, 15));
        QCOMPARE(list.at(1).date, QDate(2027, 3, 20));
    }

    void scheduleSections()
    {
        const Database db = Database::load(QStringLiteral(REGIE_DATA_FILE));
        const ScheduleParser p(db);
        // Titre de mois puis jours seuls ; titre sur la ligne suivante (cellules de tableau).
        const QString text = QStringLiteral(
            "PLANNING DE LA SALLE\n"
            "JANVIER 2027\n"
            "Lun 4  Montage décor\n"
            "Mardi 5\n"
            "Séance scolaire : Pinocchio\n"
            "du mercredi 6 au jeudi 7 Résidence création\n"
            "FÉVRIER\n"
            "10 Assemblée générale\n"
            "14h à 18h Réunion\n");
        const QList<Candidate> list = p.parse(text);
        QCOMPARE(list.size(), 5);
        QCOMPARE(list.at(0).date, QDate(2027, 1, 4));
        QCOMPARE(list.at(0).type, QStringLiteral("maintenance"));
        QCOMPARE(list.at(1).date, QDate(2027, 1, 5));
        QCOMPARE(list.at(1).title, QStringLiteral("Séance scolaire : Pinocchio"));
        QCOMPARE(list.at(1).type, QStringLiteral("scolaire"));
        QCOMPARE(list.at(2).date, QDate(2027, 1, 6));
        QCOMPARE(list.at(3).date, QDate(2027, 1, 7));
        QCOMPARE(list.at(3).type, QStringLiteral("residence"));
        QCOMPARE(list.at(4).date, QDate(2027, 2, 10));
        QCOMPARE(list.at(4).title, QStringLiteral("Assemblée générale"));
        QCOMPARE(list.at(4).type, QStringLiteral("location"));
    }

    void scheduleTypes()
    {
        const Database db = Database::load(QStringLiteral(REGIE_DATA_FILE));
        const ScheduleParser p(db);
        QCOMPARE(p.guessType(QStringLiteral("Gay Lussac")), QStringLiteral("location"));  // déjà au planning
        QCOMPARE(p.guessType(QStringLiteral("LE LOUP ET MOI")), QStringLiteral("scolaire"));
        QCOMPARE(p.guessType(QStringLiteral("Installation lumière")), QStringLiteral("maintenance"));
        QCOMPARE(p.guessType(QStringLiteral("Démontage")), QStringLiteral("maintenance"));
        QCOMPARE(p.guessType(QStringLiteral("Location salle - mariage")), QStringLiteral("location"));
        QCOMPARE(p.guessType(QStringLiteral("Représentation scolaire")), QStringLiteral("scolaire"));
        QCOMPARE(p.guessType(QStringLiteral("Répétitions")), QStringLiteral("residence"));
        QCOMPARE(p.guessType(QStringLiteral("Les Fourberies")), QStringLiteral("spectacle"));
        QVERIFY(ScheduleParser::sameTitle(QStringLiteral("Coeur De Scene"), QStringLiteral("cœur de scène !")));
        QCOMPARE(ScheduleParser::cleanTitle(QStringLiteral(" - 20h30 : Concert (Salle) ")), QStringLiteral("Concert (Salle)"));
    }

    void pdfImport()
    {
        if (!pdfSupported())
            QSKIP("Qt PDF absent de cette compilation");
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("planning.pdf"));
        {
            QPdfWriter w(path);
            w.setResolution(300);
            QPainter p(&w);
            // Police embarquée : sous Windows, la plateforme « offscreen » des tests n'a aucune police
            // système, et un texte sans police n'est pas écrit dans le PDF.
            const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/editor-fonts/Montserrat-Variable.ttf"));
            QVERIFY(fontId >= 0);
            QFont f(QFontDatabase::applicationFontFamilies(fontId).value(0));
            f.setPointSize(12);
            p.setFont(f);
            const QStringList lines{QStringLiteral("Planning saison 2025-2026"),
                                    QStringLiteral("Lundi 12 janvier 2026 Le Loup Et Moi"),
                                    QStringLiteral("Mardi 20 janvier 2026 Installation Gradins"),
                                    QStringLiteral("Vendredi 6 février 2026 Concert de la chorale")};
            int y = 200;
            for (const QString &l : lines) {
                p.drawText(200, y, l);
                y += 120;
            }
            w.newPage();
            p.drawText(200, 200, QStringLiteral("Samedi 7 mars 2026 Loto des associations"));
        }
        ScheduleText doc;
        QString error;
        QVERIFY2(readScheduleFile(path, &doc, &error), qPrintable(error));
        QCOMPARE(doc.pages, 2);
        QVERIFY(!doc.scanned);
        QVERIFY2(doc.text.contains(QStringLiteral("Installation")), qPrintable(doc.text));

        RegiePage page;
        std::unique_ptr<ImportDialog> dlg(page.openImportDialog(path, false));
        QVERIFY(dlg);
        QCOMPARE(dlg->rowCount(), 4);
        // Le Loup Et Moi du 12 janvier est déjà dans data.js : décoché.
        QCOMPARE(dlg->statusAt(0), QStringLiteral("Déjà au planning"));
        QVERIFY(!dlg->isChecked(0));
        QCOMPARE(dlg->checkedCount(), 3);
        const QList<Event> events = dlg->selectedEvents();
        QCOMPARE(events.size(), 3);
        QCOMPARE(events.at(0).type, QStringLiteral("maintenance"));
        QCOMPARE(events.at(2).type, QStringLiteral("location"));

        // PDF sans texte (image) : signalé, rien de détecté, zone de texte proposée.
        const QString scan = dir.filePath(QStringLiteral("scan.pdf"));
        {
            QPdfWriter w(scan);
            QPainter p(&w);
            p.fillRect(QRect(100, 100, 2000, 1000), Qt::gray);
        }
        QVERIFY(readScheduleFile(scan, &doc, &error));
        QVERIFY(doc.scanned);
        std::unique_ptr<ImportDialog> scanDlg(page.openImportDialog(scan, false));
        QCOMPARE(scanDlg->rowCount(), 0);
        scanDlg->textEdit()->setPlainText(QStringLiteral("14/03/2026 Concert de printemps"));
        scanDlg->reanalyze();
        QCOMPARE(scanDlg->rowCount(), 1);
    }

    void importPersistAndUndo()
    {
        QFile::remove(UserEvents::filePath());
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("planning.txt"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QStringLiteral("Lundi 12 janvier 2026 : Le Loup Et Moi\n"
                                   "Jeudi 15 janvier 2026 : Visite technique\n"
                                   "Jeudi 15 janvier 2026 : Visite technique\n").toUtf8());
        }
        int janBefore = 0;
        {
            RegiePage page;
            page.showMonth(2026, 1);
            janBefore = page.monthEvents()->count();
            const int total = int(page.database().events.size());
            std::unique_ptr<ImportDialog> dlg(page.openImportDialog(path, false));
            QCOMPARE(dlg->rowCount(), 3);
            QCOMPARE(dlg->statusAt(2), QStringLiteral("En double"));
            QCOMPARE(dlg->checkedCount(), 1);
            page.addImportedEvents(dlg->selectedEvents());
            QCOMPARE(int(page.database().events.size()), total + 1);
            QCOMPARE(page.monthEvents()->count(), janBefore + 1);
            QVERIFY(page.userEvents().events().first().batch.size() > 0);
        }
        // Rechargé au démarrage suivant (fichier de l'utilisateur, data.js inchangé).
        QVERIFY(QFile::exists(UserEvents::filePath()));
        {
            RegiePage page;
            page.showMonth(2026, 1);
            QCOMPARE(page.monthEvents()->count(), janBefore + 1);
            QVERIFY(page.userEvents().exportDataJs().contains(
                QStringLiteral("{\"date\": \"2026-01-15\", \"title\": \"Visite technique\", \"type\": \"maintenance\"},")));
            // Second import puis annulation : seul le dernier import est retiré.
            page.addImportedEvents({Event{QDate(2026, 1, 20), QStringLiteral("Test"), QStringLiteral("spectacle"), {}}});
            QCOMPARE(page.monthEvents()->count(), janBefore + 2);
            QVERIFY(page.undoLastImport(false));
            QCOMPARE(page.monthEvents()->count(), janBefore + 1);
            QVERIFY(page.undoLastImport(false));
            QCOMPARE(page.monthEvents()->count(), janBefore);
            QVERIFY(!page.undoLastImport(false));
        }
        const Database base = Database::load(QStringLiteral(REGIE_DATA_FILE));
        QVERIFY(std::none_of(base.events.begin(), base.events.end(),
                             [](const Event &e) { return e.title == QStringLiteral("Visite technique"); }));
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
