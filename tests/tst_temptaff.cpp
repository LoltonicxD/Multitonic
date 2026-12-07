// Tests de l'outil TempTaff : calculs identiques au site, conversion Firestore,
// comptes et données contre un faux serveur Firestore local, mode hors ligne.
#include <QtTest>

#include "core/ToolRegistry.h"
#include "tools/temptaff/Firestore.h"
#include "tools/temptaff/Store.h"
#include "tools/temptaff/TempTaffTool.h"
#include "tools/temptaff/TimeCalc.h"

#include <QJsonDocument>
#include <QLabel>
#include <QSettings>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>

using namespace mt;
using namespace mt::temptaff;

namespace {

// Faux Firestore : documents en mémoire, API REST minimale (GET document/collection, PATCH).
class FakeFirestore : public QObject
{
public:
    QMap<QString, QJsonObject> docs; // "users/x" -> champs typés Firestore
    int requests = 0;
    bool deny = false;

    FakeFirestore()
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1/v1").arg(m_server.serverPort()); }
    QJsonObject plain(const QString &path) const { return fromFirestoreFields(docs.value(path)); }

private:
    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_buffers[s];
        buf += s->readAll();
        const int headerEnd = buf.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const QList<QByteArray> lines = buf.left(headerEnd).split('\n');
        int length = 0;
        for (const QByteArray &l : lines)
            if (l.toLower().startsWith("content-length:"))
                length = l.mid(15).trimmed().toInt();
        if (buf.size() < headerEnd + 4 + length)
            return;
        const QByteArray body = buf.mid(headerEnd + 4, length);
        const QList<QByteArray> req = lines.first().trimmed().split(' ');
        buf.clear();
        ++requests;
        handle(s, req.value(0), QUrl(QString::fromUtf8(req.value(1))), body);
    }

    void reply(QTcpSocket *s, int code, const QJsonObject &obj)
    {
        const QByteArray body = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\nContent-Type: application/json\r\nContent-Length: "
                 + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        s->disconnectFromHost();
    }

    static QJsonObject error(int code, const char *status)
    {
        return {{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code},
                                                       {QStringLiteral("status"), QString::fromLatin1(status)},
                                                       {QStringLiteral("message"), QString::fromLatin1(status)}}}};
    }

    void handle(QTcpSocket *s, const QByteArray &verb, const QUrl &url, const QByteArray &body)
    {
        const QString marker = QStringLiteral("/documents/");
        const QString full = url.path(QUrl::FullyDecoded);
        const QString path = full.mid(full.indexOf(marker) + marker.size());
        const QUrlQuery q(url);
        if (q.queryItemValue(QStringLiteral("key")).isEmpty()) {
            reply(s, 403, error(403, "PERMISSION_DENIED"));
            return;
        }
        if (deny && verb != "GET") {
            reply(s, 403, error(403, "PERMISSION_DENIED"));
            return;
        }
        const bool isCollection = path.split(QLatin1Char('/')).size() % 2 == 1;
        if (verb == "GET" && isCollection) {
            QJsonArray list;
            for (auto it = docs.begin(); it != docs.end(); ++it) {
                if (it.key().section(QLatin1Char('/'), 0, -2) == path)
                    list.append(QJsonObject{{QStringLiteral("name"), QStringLiteral("projects/p/databases/(default)/documents/") + it.key()},
                                            {QStringLiteral("fields"), it.value()}});
            }
            reply(s, 200, list.isEmpty() ? QJsonObject{} : QJsonObject{{QStringLiteral("documents"), list}});
        } else if (verb == "GET") {
            if (!docs.contains(path))
                reply(s, 404, error(404, "NOT_FOUND"));
            else
                reply(s, 200, {{QStringLiteral("name"), path}, {QStringLiteral("fields"), docs.value(path)}});
        } else if (verb == "PATCH") {
            if (q.queryItemValue(QStringLiteral("currentDocument.exists")) == QLatin1String("false") && docs.contains(path)) {
                reply(s, 409, error(409, "ALREADY_EXISTS"));
                return;
            }
            docs.insert(path, QJsonDocument::fromJson(body).object().value(QLatin1String("fields")).toObject());
            reply(s, 200, {{QStringLiteral("name"), path}, {QStringLiteral("fields"), docs.value(path)}});
        } else {
            reply(s, 400, error(400, "INVALID_ARGUMENT"));
        }
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

template<typename F>
bool runSync(F start)
{
    bool finished = false, result = false;
    start([&](bool ok, const QString &) {
        result = ok;
        finished = true;
    });
    for (int i = 0; i < 500 && !finished; ++i)
        QTest::qWait(10);
    return finished && result;
}

QJsonObject shift(const QString &id, const QString &date, const QString &start, const QString &end, int pause,
                  const QString &type = kWork, bool night = true, const QString &show = QString())
{
    return makeShift(id, QDate::fromString(date, Qt::ISODate), type, night, start, end, pause,
                     QStringLiteral("Concert"), QStringLiteral("Lumière"), show, QString());
}

} // namespace

class TestTempTaff : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("MultitonicTests"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_temptaff"));
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }

    void dayShift()
    {
        const ShiftCalc c = calculateShift(QStringLiteral("09:00"), QStringLiteral("17:00"), 60, kWork, true);
        QCOMPARE(c.dayMins, 420);
        QCOMPARE(c.nightMins, 0);
        QCOMPARE(c.realMins, 420);
        QCOMPARE(c.countedMins, 420);
    }

    void nightShiftAcrossMidnight()
    {
        // 18h -> 02h, 30 min de pause : 4h de jour - 30 = 210 min, 4h de nuit (22h-2h) x2.
        const ShiftCalc c = calculateShift(QStringLiteral("18:00"), QStringLiteral("02:00"), 30, kWork, true);
        QCOMPARE(c.dayMins, 210);
        QCOMPARE(c.nightMins, 240);
        QCOMPARE(c.realMins, 450);
        QCOMPARE(c.countedMins, 210 + 480);
        const ShiftCalc noMult = calculateShift(QStringLiteral("18:00"), QStringLiteral("02:00"), 30, kWork, false);
        QCOMPARE(noMult.countedMins, 450);
    }

    void breakEatsNightWhenNoDay()
    {
        // 23h -> 05h (tout de nuit), pause 60 : retirée de la nuit.
        const ShiftCalc c = calculateShift(QStringLiteral("23:00"), QStringLiteral("05:00"), 60, kWork, true);
        QCOMPARE(c.dayMins, 0);
        QCOMPARE(c.nightMins, 300);
        QCOMPARE(c.countedMins, 600);
    }

    void recovery()
    {
        const ShiftCalc c = calculateShift(QStringLiteral("10:00"), QStringLiteral("12:00"), 15, kRecovery, true);
        QCOMPARE(c.realMins, 0);
        QCOMPARE(c.nightMins, 0);
        QCOMPARE(c.countedMins, 105);
        // Même heure de début et de fin = 24h (comme le site).
        QCOMPARE(calculateShift(QStringLiteral("08:00"), QStringLiteral("08:00"), 0, kWork, true).realMins, 1440);
    }

    void formatting()
    {
        QCOMPARE(formatMinutes(0), QStringLiteral("0h00"));
        QCOMPARE(formatMinutes(425), QStringLiteral("7h05"));
        QCOMPARE(formatMinutes(-2100), QStringLiteral("-35h00"));
        QCOMPARE(formatMinutes(59.5), QStringLiteral("1h00"));
    }

    void isoWeeks()
    {
        QCOMPARE(isoWeekKey(QDate(2026, 12, 7)), QStringLiteral("2026-W50"));
        QCOMPARE(isoWeekKey(QDate(2026, 12, 31)), QStringLiteral("2026-W53"));
        QCOMPARE(isoWeekKey(QDate(2027, 1, 3)), QStringLiteral("2026-W53"));
        QCOMPARE(isoWeekKey(QDate(2027, 1, 4)), QStringLiteral("2027-W01"));
        QCOMPARE(isoWeekKey(QDate(2024, 12, 30)), QStringLiteral("2025-W01"));
        QCOMPARE(mondayOfWeek(QStringLiteral("2026-W50")), QDate(2026, 12, 7));
        QCOMPARE(mondayOfWeek(QStringLiteral("2025-W01")), QDate(2024, 12, 30));
        QVERIFY(!mondayOfWeek(QStringLiteral("nope")).isValid());
    }

    void overtimeRules()
    {
        Weeks w;
        // 5 x 8h (480) = 2400 : +60/jour au-delà de 7h, et dépassement des 35h le 5e jour.
        for (int d = 0; d < 5; ++d)
            upsertShift(w, shift(QString::number(d), QDate(2026, 12, 7).addDays(d).toString(Qt::ISODate),
                                 QStringLiteral("09:00"), QStringLiteral("17:00"), 0));
        QList<Entry> e = enrich(w);
        QCOMPARE(e.size(), 5);
        QCOMPARE(e[0].overtimeMins, 60);
        QCOMPARE(e[0].normalMins, 420);
        // Jour 5 : running 2400, prev 1920 -> 2400 - 2100 = 300.
        QCOMPARE(e[4].overtimeMins, 300);
        QCOMPARE(globalBalance(w), 2400 - 2100);
        const WeekTotals t = weekTotals(w, QStringLiteral("2026-W50"));
        QCOMPARE(t.countedMins, 2400);
        QCOMPARE(t.balanceMins, 300);

        // Nuit majorée : les heures de nuit comptent en supp.
        Weeks n;
        upsertShift(n, shift(QStringLiteral("n"), QStringLiteral("2026-12-08"), QStringLiteral("20:00"),
                             QStringLiteral("00:00"), 0));
        QCOMPARE(enrich(n).first().overtimeMins, 120);
        // Sans majoration : rien.
        Weeks n1;
        upsertShift(n1, shift(QStringLiteral("n"), QStringLiteral("2026-12-08"), QStringLiteral("20:00"),
                              QStringLiteral("00:00"), 0, kWork, false));
        QCOMPARE(enrich(n1).first().overtimeMins, 0);
        // Récupération : jamais d'heures supp.
        Weeks r;
        upsertShift(r, shift(QStringLiteral("r"), QStringLiteral("2026-12-08"), QStringLiteral("08:00"),
                             QStringLiteral("20:00"), 0, kRecovery));
        QCOMPARE(enrich(r).first().overtimeMins, 0);
        QCOMPARE(enrich(r).first().countedMins, 720);
    }

    void legacyEntriesWithoutNightMult()
    {
        // Ancienne entrée du site sans champ nightMult (ni role/category connus).
        QJsonObject legacy{{"id", "1"}, {"date", "2026-11-02"}, {"type", "Travail"}, {"start", "21:00"},
                           {"end", "23:00"}, {"breakMins", 0}, {"dayMins", 60}, {"nightMins", 60},
                           {"realMins", 120}, {"countedMins", 180}, {"note", "Ancien"}, {"category", "Bizarre"}};
        Weeks w;
        w.insert(QStringLiteral("2026-W45"), QJsonArray{legacy});
        const Entry e = enrich(w).first();
        QVERIFY(e.nightMult);
        QCOMPARE(e.category, QStringLiteral("Autres"));
        QCOMPARE(e.role, QStringLiteral("Non défini"));
        QCOMPARE(e.showName, QStringLiteral("Ancien"));
        QCOMPARE(e.overtimeMins, 60);
        QVERIFY(csvExport({e}).contains(QStringLiteral(";1h00 (x2);3h00;3,00;1,00;")));
    }

    void periodsAndRanking()
    {
        Weeks w;
        upsertShift(w, shift(QStringLiteral("a"), QStringLiteral("2026-12-07"), QStringLiteral("09:00"),
                             QStringLiteral("18:00"), 0, kWork, true, QStringLiteral("Tribute")));
        upsertShift(w, shift(QStringLiteral("b"), QStringLiteral("2026-12-09"), QStringLiteral("09:00"),
                             QStringLiteral("12:00"), 0, kWork, true, QStringLiteral("tribute")));
        upsertShift(w, shift(QStringLiteral("c"), QStringLiteral("2026-11-20"), QStringLiteral("09:00"),
                             QStringLiteral("10:00"), 0, kWork, true, QStringLiteral("Autre")));
        const Series week = periodSeries(w, Period::Week, QDate(2026, 12, 10));
        QCOMPARE(week.labels.size(), 7);
        QCOMPARE(week.labels.first(), QStringLiteral("Lun 07"));
        QCOMPARE(week.entries.size(), 2);
        QCOMPARE(week.overtimeHours[0], 2.0);
        QCOMPARE(week.normalHours[0], 7.0);
        const Series month = periodSeries(w, Period::Month, QDate(2026, 12, 10));
        QCOMPARE(month.labels.size(), 31);
        QCOMPARE(month.entries.size(), 2);
        QCOMPARE(periodSeries(w, Period::Year, QDate(2026, 12, 10)).entries.size(), 3);
        QCOMPARE(periodSeries(w, Period::All, QDate(2026, 12, 10)).labels.size(), 5);
        const QList<ShowRank> rank = showRanking(week.entries, false);
        QCOMPARE(rank.size(), 1);
        QCOMPARE(rank.first().count, 2);
        QCOMPARE(rank.first().countedMins, 540 + 180);
        QCOMPARE(overtimeByCategory(week.entries).first().first, QStringLiteral("Concert"));
        QVERIFY(reportHtml(QStringLiteral("<x>"), QStringLiteral("Mois"), week.entries).contains(QStringLiteral("&lt;x&gt;")));
        QCOMPARE(radarStatus(w, QDate(2026, 12, 7)), QStringLiteral("Sur : Tribute"));
        QCOMPARE(radarStatus(w, QDate(2026, 12, 8)), QStringLiteral("En attente / Off"));
    }

    void upsertMovesWeeks()
    {
        Weeks w;
        upsertShift(w, shift(QStringLiteral("x"), QStringLiteral("2026-12-07"), QStringLiteral("09:00"),
                             QStringLiteral("10:00"), 0));
        QString prev;
        upsertShift(w, shift(QStringLiteral("x"), QStringLiteral("2026-12-15"), QStringLiteral("09:00"),
                             QStringLiteral("11:00"), 0), &prev);
        QCOMPARE(prev, QStringLiteral("2026-W50"));
        QVERIFY(w.value(QStringLiteral("2026-W50")).isEmpty());
        QCOMPARE(w.value(QStringLiteral("2026-W51")).size(), 1);
        QVERIFY(removeShift(w, QStringLiteral("2026-W51"), QStringLiteral("x")));
        QVERIFY(!removeShift(w, QStringLiteral("2026-W51"), QStringLiteral("x")));
    }

    void exportImport()
    {
        Weeks w;
        upsertShift(w, shift(QStringLiteral("1"), QStringLiteral("2026-12-07"), QStringLiteral("09:00"),
                             QStringLiteral("10:00"), 0));
        const QJsonObject root = exportJson(QStringLiteral("bob"), w);
        QVERIFY(!QJsonDocument(root).toJson().contains("pin"));
        Weeks back;
        QString user;
        QVERIFY(parseExport(root, back, &user));
        QCOMPARE(user, QStringLiteral("bob"));
        QCOMPARE(back, w);
        int added = -1;
        QVERIFY(mergeWeeks(back, w, &added).isEmpty());
        QCOMPARE(added, 0);
        Weeks more;
        upsertShift(more, shift(QStringLiteral("2"), QStringLiteral("2026-12-20"), QStringLiteral("09:00"),
                                QStringLiteral("10:00"), 0));
        QCOMPARE(mergeWeeks(back, more, &added), QStringList{QStringLiteral("2026-W51")});
        QCOMPARE(added, 1);
        QVERIFY(!parseExport(QJsonObject{}, back));
    }

    void pins()
    {
        QVERIFY(checkPin(QJsonObject{{"pin", "1234"}}, QStringLiteral("a"), QStringLiteral("1234")));
        QVERIFY(!checkPin(QJsonObject{{"pin", "1234"}}, QStringLiteral("a"), QStringLiteral("0000")));
        QVERIFY(checkPin(QJsonObject{{"pin", 1234}}, QStringLiteral("a"), QStringLiteral("1234")));
        const QString h = pinHash(QStringLiteral("a"), QStringLiteral("1234"));
        QCOMPARE(h.size(), 64);
        QVERIFY(checkPin(QJsonObject{{"pinHash", h}}, QStringLiteral("a"), QStringLiteral("1234")));
        QVERIFY(!checkPin(QJsonObject{{"pinHash", h}}, QStringLiteral("b"), QStringLiteral("1234")));
        QVERIFY(!checkPin(QJsonObject{}, QStringLiteral("a"), QStringLiteral("1234")));
        QCOMPARE(normalizeUser(QStringLiteral("  Theandre ")), QStringLiteral("theandre"));
        QVERIFY(!isValidUser(QStringLiteral("a/b")));
        QVERIFY(!isValidUser(QString()));
    }

    void firestoreValues()
    {
        const QJsonObject data{{"s", "été"}, {"i", 1793388034977.0}, {"d", 1.5}, {"b", true},
                               {"n", QJsonValue::Null}, {"a", QJsonArray{1, "x"}}, {"e", QJsonArray{}},
                               {"m", QJsonObject{{"k", 2}}}};
        const QJsonObject fields = toFirestoreFields(data);
        QCOMPARE(fields.value("i").toObject().value("integerValue").toString(), QStringLiteral("1793388034977"));
        QCOMPARE(fields.value("d").toObject().value("doubleValue").toDouble(), 1.5);
        QVERIFY(fields.value("e").toObject().contains("arrayValue"));
        QCOMPARE(fromFirestoreFields(fields), data);
    }

    void cloudStoreAgainstFakeFirestore()
    {
        FakeFirestore fake;
        FirebaseConfig cfg;
        cfg.baseUrl = fake.baseUrl();
        QTemporaryDir dir;
        Store store(Store::Mode::Cloud, cfg, dir.path());

        QVERIFY(!runSync([&](auto cb) { store.login(QStringLiteral("alice"), QStringLiteral("1111"), cb); }));
        QVERIFY(runSync([&](auto cb) { store.registerUser(QStringLiteral(" Alice "), QStringLiteral("1111"), cb); }));
        QCOMPARE(store.user(), QStringLiteral("alice"));
        // Même format que le site : { pin, createdAt }.
        QCOMPARE(fake.plain(QStringLiteral("users/alice")).value("pin").toString(), QStringLiteral("1111"));
        QVERIFY(fake.docs.value(QStringLiteral("users/alice")).value("createdAt").toObject().contains("integerValue"));
        QVERIFY(!runSync([&](auto cb) { store.registerUser(QStringLiteral("alice"), QStringLiteral("2222"), cb); }));
        QCOMPARE(fake.plain(QStringLiteral("users/alice")).value("pin").toString(), QStringLiteral("1111"));

        store.logout();
        QVERIFY(!runSync([&](auto cb) { store.login(QStringLiteral("alice"), QStringLiteral("9999"), cb); }));
        QVERIFY(runSync([&](auto cb) { store.login(QStringLiteral("ALICE"), QStringLiteral("1111"), cb); }));

        // Une entrée saisie entre-temps « sur le site » n'est pas écrasée.
        const QJsonObject fromWeb = shift(QStringLiteral("web"), QStringLiteral("2026-12-08"), QStringLiteral("09:00"),
                                          QStringLiteral("12:00"), 0);
        fake.docs.insert(QStringLiteral("users/alice/weeks/2026-W50"),
                         toFirestoreFields(QJsonObject{{"shifts", QJsonArray{fromWeb}}}));
        QVERIFY(runSync([&](auto cb) {
            store.saveShift(shift(QStringLiteral("app"), QStringLiteral("2026-12-07"), QStringLiteral("18:00"),
                                  QStringLiteral("02:00"), 30), cb);
        }));
        QJsonArray stored = fake.plain(QStringLiteral("users/alice/weeks/2026-W50")).value("shifts").toArray();
        QCOMPARE(stored.size(), 2);
        QCOMPARE(fake.docs.value(QStringLiteral("users/alice/weeks/2026-W50")).value("shifts").toObject()
                     .value("arrayValue").toObject().value("values").toArray().at(1).toObject().value("mapValue")
                     .toObject().value("fields").toObject().value("countedMins").toObject().value("integerValue")
                     .toString(),
                 QStringLiteral("690"));
        // Radar publié après l'écriture.
        QTRY_VERIFY(fake.docs.contains(QStringLiteral("radar/alice")));
        QTRY_COMPARE(store.radar().size(), 1);

        // Modification qui change de semaine.
        QVERIFY(runSync([&](auto cb) {
            store.saveShift(shift(QStringLiteral("app"), QStringLiteral("2026-12-15"), QStringLiteral("18:00"),
                                  QStringLiteral("02:00"), 30), cb);
        }));
        QCOMPARE(fake.plain(QStringLiteral("users/alice/weeks/2026-W50")).value("shifts").toArray().size(), 1);
        QCOMPARE(fake.plain(QStringLiteral("users/alice/weeks/2026-W51")).value("shifts").toArray().size(), 1);

        QVERIFY(runSync([&](auto cb) { store.deleteShift(QStringLiteral("2026-W50"), QStringLiteral("web"), cb); }));
        QCOMPARE(fake.plain(QStringLiteral("users/alice/weeks/2026-W50")).value("shifts").toArray().size(), 0);
        QCOMPARE(globalBalance(store.weeks()), 690 - 2100);

        // Import sans doublon.
        Weeks incoming = store.weeks();
        upsertShift(incoming, shift(QStringLiteral("imp"), QStringLiteral("2026-12-21"), QStringLiteral("09:00"),
                                    QStringLiteral("10:00"), 0));
        int added = -1;
        bool done = false;
        store.importWeeks(incoming, [&](bool ok, const QString &, int n) {
            QVERIFY(ok);
            added = n;
            done = true;
        });
        QTRY_VERIFY(done);
        QCOMPARE(added, 1);
        QCOMPARE(fake.plain(QStringLiteral("users/alice/weeks/2026-W52")).value("shifts").toArray().size(), 1);

        // Règles Firestore qui refusent l'écriture : message clair.
        fake.deny = true;
        QString error;
        bool finished = false;
        store.deleteShift(QStringLiteral("2026-W52"), QStringLiteral("imp"), [&](bool ok, const QString &e) {
            QVERIFY(!ok);
            error = e;
            finished = true;
        });
        QTRY_VERIFY(finished);
        QVERIFY2(error.contains(QStringLiteral("règles")), qPrintable(error));
    }

    void localStore()
    {
        QTemporaryDir dir;
        Store store(Store::Mode::Local, FirebaseConfig{}, dir.path());
        QVERIFY(runSync([&](auto cb) { store.registerUser(QStringLiteral("bob"), QStringLiteral("42"), cb); }));
        QVERIFY(runSync([&](auto cb) {
            store.saveShift(shift(QStringLiteral("1"), QStringLiteral("2026-12-07"), QStringLiteral("09:00"),
                                  QStringLiteral("17:00"), 60), cb);
        }));
        QFile f(store.localFile(QStringLiteral("bob")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray content = f.readAll();
        QVERIFY(content.contains("pinHash"));
        QVERIFY(!content.contains("\"pin\""));
        store.logout();
        QVERIFY(!runSync([&](auto cb) { store.login(QStringLiteral("bob"), QStringLiteral("1"), cb); }));
        QVERIFY(runSync([&](auto cb) { store.login(QStringLiteral("bob"), QStringLiteral("42"), cb); }));
        QCOMPARE(weekTotals(store.weeks(), QStringLiteral("2026-W50")).countedMins, 420);
    }

    void pageEndToEnd()
    {
        FakeFirestore fake;
        FirebaseConfig cfg;
        cfg.baseUrl = fake.baseUrl();
        TempTaffPage page;
        page.setFirebaseConfig(cfg);
        QVERIFY(!page.showingApp());
        page.fillLogin(QStringLiteral("carla"), QStringLiteral("0000"), false);
        page.submitLogin(false);
        QTRY_VERIFY(page.loginError()->isVisibleTo(&page));
        QCOMPARE(page.loginError()->text(), QStringLiteral("Incorrect."));
        page.submitLogin(true);
        QTRY_VERIFY(page.showingApp());
        page.fillShift(QDate::currentDate(), kWork, true, QStringLiteral("09:00"), QStringLiteral("17:00"), 60,
                       QStringLiteral("Théâtre"), QStringLiteral("Son"), QStringLiteral("Le Show"), QStringLiteral("patch"));
        page.submitShift();
        QTRY_COMPARE(page.statCounted()->text(), QStringLiteral("7h00"));
        QCOMPARE(page.statBalance()->text(), QStringLiteral("-28h00"));
        QCOMPARE(page.shiftTable()->rowCount(), 1);
        QCOMPARE(page.currentWeek(), isoWeekKey(QDate::currentDate()));
        const QJsonObject stored = fake.plain(QStringLiteral("users/carla/weeks/") + isoWeekKey(QDate::currentDate()))
                                       .value("shifts").toArray().first().toObject();
        QCOMPARE(stored.value("showName").toString(), QStringLiteral("Le Show"));
        QCOMPARE(stored.value("note").toString(), QStringLiteral("Le Show"));
        QCOMPARE(stored.value("role").toString(), QStringLiteral("Son"));
        QCOMPARE(stored.value("nightMult").toBool(), true);
        QTRY_VERIFY(fake.plain(QStringLiteral("radar/carla")).value("status").toString().contains(QStringLiteral("Le Show")));
    }

    void registered()
    {
        ToolRegistry::registerBuiltinTools();
        Tool *t = ToolRegistry::instance().find(QStringLiteral("temptaff"));
        QVERIFY(t);
        QVERIFY(QFile::exists(QStringLiteral(":/icons/temptaff/clock.svg")));
        QFile web(QStringLiteral(":/web/temptaff/index.html"));
        QVERIFY(web.open(QIODevice::ReadOnly));
        const QByteArray html = web.readAll();
        QVERIFY(html.contains("heuretaf"));
        QVERIFY(html.contains("users"));
    }
};

QTEST_MAIN(TestTempTaff)
#include "tst_temptaff.moc"
