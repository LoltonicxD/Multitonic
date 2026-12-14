#include "tools/regie/ScheduleImport.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTemporaryFile>

#ifdef MULTITONIC_HAS_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif

#include <algorithm>
#include <optional>

namespace mt::regie {

// ---------------------------------------------------------------------------
// Lecture du fichier
// ---------------------------------------------------------------------------
bool pdfSupported()
{
#ifdef MULTITONIC_HAS_PDF
    return true;
#else
    return false;
#endif
}

namespace {

QString decodeText(const QByteArray &bytes)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString s = utf8(bytes);
    if (utf8.hasError())
        s = QString::fromLatin1(bytes);  // ancien fichier Windows (ANSI)
    if (s.startsWith(QChar(0xFEFF)))
        s.remove(0, 1);
    return s;
}

} // namespace

bool readScheduleFile(const QString &path, ScheduleText *out, QString *error)
{
    auto fail = [error](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    // QFile lit aussi les « content:// » renvoyés par le sélecteur de fichiers d'Android.
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail(QObject::tr("Impossible d'ouvrir le fichier : %1").arg(f.errorString()));
    const QByteArray bytes = f.readAll();
    f.close();
    if (bytes.isEmpty())
        return fail(QObject::tr("Le fichier est vide."));

    *out = ScheduleText();
    const bool isPdf = bytes.left(1024).contains("%PDF");
    if (!isPdf) {
        out->text = decodeText(bytes);
        return true;
    }

#ifdef MULTITONIC_HAS_PDF
    // Copie locale : le fichier choisi peut être une URI Android, que Qt PDF ne sait pas ouvrir.
    QTemporaryFile tmp(QDir::temp().filePath(QStringLiteral("regie-import-XXXXXX.pdf")));
    if (!tmp.open() || tmp.write(bytes) != bytes.size())
        return fail(QObject::tr("Impossible de préparer la lecture du PDF."));
    tmp.close();
    QPdfDocument doc;
    const QPdfDocument::Error err = doc.load(tmp.fileName());
    switch (err) {
    case QPdfDocument::Error::None:
        break;
    case QPdfDocument::Error::IncorrectPassword:
        return fail(QObject::tr("Ce PDF est protégé par un mot de passe."));
    case QPdfDocument::Error::UnsupportedSecurityScheme:
        return fail(QObject::tr("Ce PDF est protégé (chiffrement non pris en charge)."));
    default:
        return fail(QObject::tr("Ce fichier PDF est illisible ou abîmé."));
    }
    out->pages = doc.pageCount();
    QStringList pages;
    for (int i = 0; i < out->pages; ++i) {
        QString t = doc.getAllText(i).text();
        t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        pages.append(t);
    }
    doc.close();
    out->text = pages.join(QLatin1Char('\n'));
    out->scanned = out->pages > 0 && out->text.trimmed().isEmpty();
    return true;
#else
    return fail(QObject::tr("Cette version ne sait pas lire les PDF (module Qt PDF absent, c'est le cas sur "
                            "téléphone) : importez le PDF depuis l'ordinateur, ou copiez le texte de l'emploi du "
                            "temps dans la zone ci-dessous puis « Relire ce texte »."));
#endif
}

// ---------------------------------------------------------------------------
// Analyse du texte
// ---------------------------------------------------------------------------
namespace {

// Jours de la semaine et mois, en minuscules sans accents (texte « plié »).
const QString kWeekday = QStringLiteral(
    "(?:lundi|mardi|mercredi|jeudi|vendredi|samedi|dimanche|lun|mar|mer|jeu|ven|sam|dim)\\b\\.?");
const QString kMonth = QStringLiteral(
    "(janvier|janv|jan|fevrier|fevr|fev|mars|avril|avr|mai|juin|juillet|juil|aout|septembre|sept|sep|"
    "octobre|oct|novembre|nov|decembre|dec)\\b\\.?");
const QString kDay = QStringLiteral("(\\d{1,2})(?:er|e)?");
const QString kSep = QStringLiteral("\\s*(au|a|et|[-\\x{2013}\\x{2014}])\\s*");

int monthNumber(const QString &folded)
{
    const QString m = folded.left(4);
    if (m.startsWith(QLatin1String("jan")))
        return 1;
    if (m.startsWith(QLatin1String("fev")))
        return 2;
    if (m.startsWith(QLatin1String("mar")))
        return 3;
    if (m.startsWith(QLatin1String("avr")))
        return 4;
    if (m.startsWith(QLatin1String("mai")))
        return 5;
    if (m == QLatin1String("juin"))
        return 6;
    if (m.startsWith(QLatin1String("juil")))
        return 7;
    if (m.startsWith(QLatin1String("aou")))
        return 8;
    if (m.startsWith(QLatin1String("sep")))
        return 9;
    if (m.startsWith(QLatin1String("oct")))
        return 10;
    if (m.startsWith(QLatin1String("nov")))
        return 11;
    if (m.startsWith(QLatin1String("dec")))
        return 12;
    return 0;
}

int fullYear(const QString &y)
{
    if (y.isEmpty())
        return 0;
    const int n = y.toInt();
    return y.size() <= 2 ? 2000 + n : n;
}

QRegularExpression rx(const QString &pattern)
{
    return QRegularExpression(pattern, QRegularExpression::UseUnicodePropertiesOption);
}

// Date trouvée dans une ligne : un jour ou une période (début → fin), années parfois absentes.
struct Found
{
    qsizetype start = 0;
    qsizetype end = 0;
    int d1 = 0, m1 = 0, y1 = 0;
    int d2 = 0, m2 = 0, y2 = 0;  // période (d2 = 0 : un seul jour)
    bool pair = false;           // « 12 et 13 » : deux jours, pas la période entière
};

} // namespace

ScheduleParser::ScheduleParser(const Database &db)
    : m_db(db)
{
}

QString ScheduleParser::fold(const QString &s)
{
    QString out;
    out.reserve(s.size());
    for (const QChar c : s) {
        if (c.unicode() < 0x80) {
            out.append(c.toLower());
            continue;
        }
        QChar r = c;
        switch (c.unicode()) {
        case 0x0153: case 0x0152: r = QLatin1Char('o'); break;  // œ
        case 0x00E6: case 0x00C6: r = QLatin1Char('a'); break;  // æ
        case 0x2019: case 0x2018: r = QLatin1Char('\''); break;
        case 0x00A0: case 0x202F: r = QLatin1Char(' '); break;  // espaces insécables
        default: {
            const QString d = QString(c).normalized(QString::NormalizationForm_D);
            r = d.isEmpty() ? c : d.at(0);
        }
        }
        out.append(r.toLower());
    }
    return out;
}

bool ScheduleParser::sameTitle(const QString &a, const QString &b)
{
    auto key = [](const QString &s) {
        QString k;
        QString full = s;
        full.replace(QChar(0x0153), QStringLiteral("oe")).replace(QChar(0x0152), QStringLiteral("OE"));
        full.replace(QChar(0x00E6), QStringLiteral("ae")).replace(QChar(0x00C6), QStringLiteral("AE"));
        for (const QChar c : fold(full))
            if (c.isLetterOrNumber())
                k.append(c);
        return k;
    };
    const QString ka = key(a), kb = key(b);
    return !ka.isEmpty() && ka == kb;
}

QString ScheduleParser::cleanTitle(const QString &raw)
{
    QString t = raw;
    // Heures : « 20h30 », « 14 h », « 9:00 », « de 14h à 18h ».
    static const QRegularExpression time(
        QStringLiteral("(?:\\b(?:de|à|a|jusqu'à)\\s+)?\\b\\d{1,2}\\s*(?:h|H|:)\\s*(?:\\d{2})?\\b"),
        QRegularExpression::UseUnicodePropertiesOption);
    t.remove(time);
    static const QRegularExpression weekday(
        QStringLiteral("^\\s*(?:lundi|mardi|mercredi|jeudi|vendredi|samedi|dimanche)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    t.remove(weekday);
    t = t.simplified();
    static const QString edge = QStringLiteral(" -:|,;/()[]*.>");
    auto isEdge = [](QChar c) {
        return edge.contains(c) || c == QChar(0x2013) || c == QChar(0x2014) || c == QChar(0x2022)
               || c == QChar(0x00B7);
    };
    while (!t.isEmpty() && isEdge(t.front()))
        t.remove(0, 1);
    while (!t.isEmpty() && isEdge(t.back()) && t.back() != QLatin1Char(')'))
        t.chop(1);
    // Mots de liaison laissés en tête par une date enlevée (« au », « et », « le »…).
    static const QRegularExpression lead(QStringLiteral("^(?:au|et|à|a|le|du)\\s+(?=\\S)"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (t.size() > 3 && fold(t).startsWith(QLatin1String("au ")))
        t.remove(lead);
    else if (t.startsWith(QLatin1String("et "), Qt::CaseInsensitive) || t.startsWith(QStringLiteral("à "))
             || t.startsWith(QLatin1String("a ")))
        t.remove(lead);
    t = t.simplified();
    if (!std::any_of(t.begin(), t.end(), [](QChar c) { return c.isLetter(); }))
        return {};
    return t;
}

QString ScheduleParser::guessType(const QString &title, const QString &line) const
{
    auto exists = [this](const QString &id) { return !m_db.type(id).id.isEmpty(); };
    // Un titre déjà au planning garde son type (« Gay Lussac » : location).
    if (!title.isEmpty()) {
        for (auto it = m_db.events.crbegin(); it != m_db.events.crend(); ++it)
            if (sameTitle(it->title, title) && exists(it->type))
                return it->type;
    }
    const QString f = fold(title + QLatin1Char(' ') + line);
    struct Rule
    {
        const char *type;
        const char *pattern;
    };
    static const Rule rules[] = {
        {"maintenance", "\\b(?:installation|install|instal|montage|demontage|pre-?montage|maintenance|entretien|"
                        "travaux|nettoyage|reglages?|verifications?|controles?|inventaire|implantation|depannage|"
                        "reparation|livraison|visite technique|technique)\\b"},
        {"residence", "\\b(?:residences?|creation|repetitions?|repet|filage)\\b"},
        {"scolaire", "\\b(?:scolaires?|ecoles?|maternelles?|primaires?|eleves|classes?|jeune public|"
                     "seances? scolaires?)\\b"},
        {"location", "\\b(?:location|loc|loue|louee|privatisation|privatise|mise a disposition|assemblee|ag|"
                     "congres|conference|reunion|seminaire|salon|gala|loto|mariage|association|college|lycee|"
                     "entreprise|ceremonie|remise des prix|voeux|kermesse)\\b"},
        {"spectacle", "\\b(?:spectacle|concert|theatre|danse|cirque|humour|representation|one man show|"
                      "festival|opera|comedie)\\b"},
    };
    for (const Rule &r : rules) {
        const QString id = QString::fromLatin1(r.type);
        if (!exists(id))
            continue;
        static QHash<QString, QRegularExpression> cache;
        auto it = cache.find(id);
        if (it == cache.end())
            it = cache.insert(id, QRegularExpression(QString::fromLatin1(r.pattern)));
        if (it->match(f).hasMatch())
            return id;
    }
    if (exists(QStringLiteral("spectacle")))
        return QStringLiteral("spectacle");
    return m_db.types.isEmpty() ? QString() : m_db.types.first().id;
}

int ScheduleParser::yearFor(int month, int seasonYear) const
{
    const int start = qBound(1, m_db.seasonMonth, 12);
    return month >= start ? seasonYear : seasonYear + 1;
}

QList<Candidate> ScheduleParser::parse(const QString &text) const
{
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = normalized.split(QLatin1Char('\n'));
    const QString foldedAll = fold(normalized);

    // Saison annoncée dans le document (« Saison 2026-2027 ») : année des dates sans année.
    int seasonYear = m_db.seasonYear;
    {
        static const QRegularExpression season(
            QStringLiteral("saison\\s*(\\d{4})\\s*[-/\\x{2013}\\x{2014}]\\s*(\\d{2,4})"),
            QRegularExpression::UseUnicodePropertiesOption);
        const auto m = season.match(foldedAll);
        if (m.hasMatch())
            seasonYear = m.captured(1).toInt();
    }

    static const QRegularExpression textRange = rx(
        QStringLiteral("\\b(?:du\\s+)?(?:%1\\s+)?%2(?:\\s+%3(?:\\s+(\\d{4}))?)?%4(?:%1\\s+)?%2\\s+%3(?:\\s+(\\d{4}))?")
            .arg(kWeekday, kDay, kMonth, kSep));
    static const QRegularExpression numRange = rx(
        QStringLiteral("\\b(?:du\\s+)?(?:%1\\s+)?(\\d{1,2})[/.](\\d{1,2})(?:[/.](\\d{4}|\\d{2}))?%2(?:%1\\s+)?"
                       "(\\d{1,2})[/.](\\d{1,2})(?:[/.](\\d{4}|\\d{2}))?(?![\\d/.])")
            .arg(kWeekday, kSep));
    static const QRegularExpression iso = rx(QStringLiteral("\\b(\\d{4})-(\\d{1,2})-(\\d{1,2})\\b"));
    static const QRegularExpression num = rx(
        QStringLiteral("(?<![\\d/.])(?:%1\\s+)?(\\d{1,2})[/.](\\d{1,2})(?:[/.](\\d{4}|\\d{2}))?(?![\\d/.])")
            .arg(kWeekday));
    static const QRegularExpression textDate = rx(
        QStringLiteral("\\b(?:%1\\s+)?%2\\s+%3(?:\\s+(\\d{4}))?").arg(kWeekday, kDay, kMonth));
    // Sans mois (il vient du titre de section « JANVIER 2026 ») : « du lundi 12 au mercredi 14 »,
    // « lundi 12 », ou un numéro de jour en début de ligne suivi d'un titre.
    static const QRegularExpression dayRange = rx(
        QStringLiteral("\\bdu\\s+(?:%1\\s+)?%2\\s+au\\s+(?:%1\\s+)?%2\\b(?!\\s*(?:h|:|/|\\.\\d))")
            .arg(kWeekday, kDay));
    static const QRegularExpression weekdayDay = rx(
        QStringLiteral("\\b%1\\s+%2\\b(?!\\s*(?:h\\b|h\\d|:|/|\\.\\d))").arg(kWeekday, kDay));
    static const QRegularExpression leadingDay = rx(QStringLiteral("^\\s*%1\\s+(?=[a-z])(?!h\\b|h\\d)").arg(kDay));
    static const QRegularExpression monthHeader = rx(QStringLiteral("^\\W*%1\\W*(\\d{4})?\\W*$").arg(kMonth));
    static const QRegularExpression monthYear = rx(QStringLiteral("\\b%1\\s+(\\d{4})\\b").arg(kMonth));

    int ctxMonth = 0, ctxYear = 0;  // mois / année du dernier titre de section ou de la dernière date

    auto resolveYear = [&](int month, int explicitYear, bool *guessed) {
        if (explicitYear) {
            *guessed = false;
            return explicitYear;
        }
        *guessed = true;
        if (ctxYear) {
            // L'année la plus proche du contexte (un document de décembre à janvier change d'année).
            int best = ctxYear;
            int bestGap = 99;
            for (int y = ctxYear - 1; y <= ctxYear + 1; ++y) {
                const int gap = qAbs((y * 12 + month) - (ctxYear * 12 + qMax(1, ctxMonth)));
                if (gap < bestGap) {
                    bestGap = gap;
                    best = y;
                }
            }
            return best;
        }
        return yearFor(month, seasonYear);
    };

    QList<Candidate> out;
    QList<bool> used(lines.size(), false);

    auto titleLineAt = [&](int i) -> QString {
        // Ligne suivante sans date ni titre de section : c'est le titre (tableaux lus cellule par cellule).
        for (int j = i + 1; j < lines.size() && j <= i + 2; ++j) {
            const QString f = fold(lines.at(j)).trimmed();
            if (f.isEmpty())
                continue;
            if (monthHeader.match(f).hasMatch() || textDate.match(f).hasMatch() || num.match(f).hasMatch()
                || iso.match(f).hasMatch() || (ctxMonth && weekdayDay.match(f).hasMatch()))
                return {};
            const QString t = cleanTitle(lines.at(j));
            if (t.isEmpty())
                continue;
            used[j] = true;
            return t;
        }
        return {};
    };

    for (int i = 0; i < lines.size(); ++i) {
        if (used.at(i))
            continue;
        const QString line = lines.at(i);
        const QString f = fold(line);
        if (f.trimmed().isEmpty())
            continue;

        // Titre de section « JANVIER 2026 » ou « Janvier ».
        if (const auto h = monthHeader.match(f); h.hasMatch()) {
            ctxMonth = monthNumber(h.captured(1));
            if (!h.captured(2).isEmpty())
                ctxYear = h.captured(2).toInt();
            else {
                bool guessed = false;
                ctxYear = resolveYear(ctxMonth, 0, &guessed);
            }
            continue;
        }

        QList<Found> found;
        QList<std::pair<qsizetype, qsizetype>> taken;
        auto isFree = [&](qsizetype s, qsizetype e) {
            for (const auto &t : taken)
                if (s < t.second && e > t.first)
                    return false;
            return true;
        };
        auto collect = [&](const QRegularExpression &re, auto &&make) {
            auto it = re.globalMatch(f);
            while (it.hasNext()) {
                const auto m = it.next();
                if (!isFree(m.capturedStart(), m.capturedEnd()))
                    continue;
                std::optional<Found> fd = make(m);
                if (!fd)
                    continue;
                fd->start = m.capturedStart();
                fd->end = m.capturedEnd();
                taken.append({fd->start, fd->end});
                found.append(*fd);
            }
        };

        collect(textRange, [](const QRegularExpressionMatch &m) -> std::optional<Found> {
            Found fd;
            fd.d1 = m.captured(1).toInt();
            fd.m1 = monthNumber(m.captured(2));
            fd.y1 = fullYear(m.captured(3));
            fd.pair = m.captured(4) == QLatin1String("et");
            fd.d2 = m.captured(5).toInt();
            fd.m2 = monthNumber(m.captured(6));
            fd.y2 = fullYear(m.captured(7));
            if (!fd.m1)
                fd.m1 = fd.m2;
            if (!fd.y1 && fd.y2)
                fd.y1 = fd.m1 <= fd.m2 ? fd.y2 : fd.y2 - 1;
            return fd;
        });
        collect(numRange, [](const QRegularExpressionMatch &m) -> std::optional<Found> {
            Found fd;
            fd.d1 = m.captured(1).toInt();
            fd.m1 = m.captured(2).toInt();
            fd.y1 = fullYear(m.captured(3));
            fd.pair = m.captured(4) == QLatin1String("et");
            fd.d2 = m.captured(5).toInt();
            fd.m2 = m.captured(6).toInt();
            fd.y2 = fullYear(m.captured(7));
            if (!fd.y1 && fd.y2)
                fd.y1 = fd.m1 <= fd.m2 ? fd.y2 : fd.y2 - 1;
            return fd;
        });
        collect(iso, [](const QRegularExpressionMatch &m) -> std::optional<Found> {
            Found fd;
            fd.y1 = m.captured(1).toInt();
            fd.m1 = m.captured(2).toInt();
            fd.d1 = m.captured(3).toInt();
            return fd;
        });
        collect(textDate, [](const QRegularExpressionMatch &m) -> std::optional<Found> {
            Found fd;
            fd.d1 = m.captured(1).toInt();
            fd.m1 = monthNumber(m.captured(2));
            fd.y1 = fullYear(m.captured(3));
            return fd;
        });
        collect(num, [](const QRegularExpressionMatch &m) -> std::optional<Found> {
            Found fd;
            fd.d1 = m.captured(1).toInt();
            fd.m1 = m.captured(2).toInt();
            fd.y1 = fullYear(m.captured(3));
            if (fd.m1 < 1 || fd.m1 > 12)
                return std::nullopt;  // « 20.30 » : une heure, pas une date
            return fd;
        });
        if (ctxMonth) {
            collect(dayRange, [&](const QRegularExpressionMatch &m) -> std::optional<Found> {
                Found fd;
                fd.d1 = m.captured(1).toInt();
                fd.d2 = m.captured(2).toInt();
                fd.m1 = ctxMonth;
                fd.m2 = fd.d2 < fd.d1 ? ctxMonth % 12 + 1 : ctxMonth;
                return fd;
            });
            collect(weekdayDay, [&](const QRegularExpressionMatch &m) -> std::optional<Found> {
                Found fd;
                fd.d1 = m.captured(1).toInt();
                fd.m1 = ctxMonth;
                return fd;
            });
            if (found.isEmpty())
                collect(leadingDay, [&](const QRegularExpressionMatch &m) -> std::optional<Found> {
                    Found fd;
                    fd.d1 = m.captured(1).toInt();
                    fd.m1 = ctxMonth;
                    return fd;
                });
        }

        if (found.isEmpty()) {
            // « Planning de janvier 2026 » : donne le mois et l'année des lignes suivantes.
            if (const auto my = monthYear.match(f); my.hasMatch()) {
                ctxMonth = monthNumber(my.captured(1));
                ctxYear = my.captured(2).toInt();
            }
            continue;
        }
        std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.start < b.start; });

        // Titre de chaque date : le texte qui la suit jusqu'à la date suivante ; sinon le texte
        // avant la première date, sinon la ligne suivante.
        QStringList titles;
        for (int k = 0; k < found.size(); ++k) {
            const qsizetype s = found.at(k).end;
            const qsizetype e = k + 1 < found.size() ? found.at(k + 1).start : line.size();
            titles.append(cleanTitle(line.mid(s, e - s)));
        }
        const QString prefix = cleanTitle(line.left(found.first().start));
        for (int k = int(titles.size()) - 2; k >= 0; --k)
            if (titles.at(k).isEmpty())
                titles[k] = titles.at(k + 1);  // « 12/01, 13/01 : Le Loup et moi »
        QString fallback = prefix;
        for (int k = 0; k < titles.size(); ++k) {
            if (!titles.at(k).isEmpty())
                continue;
            if (fallback.isEmpty())
                fallback = titleLineAt(i);
            titles[k] = fallback;
        }

        for (int k = 0; k < found.size(); ++k) {
            const Found &fd = found.at(k);
            if (fd.m1 < 1 || fd.m1 > 12 || fd.d1 < 1)
                continue;
            bool guessed = false;
            const int y1 = resolveYear(fd.m1, fd.y1, &guessed);
            const QDate start(y1, fd.m1, fd.d1);
            if (!start.isValid())
                continue;
            QList<QDate> days{start};
            if (fd.d2 > 0 && fd.m2 >= 1 && fd.m2 <= 12) {
                int y2 = fd.y2 ? fd.y2 : y1;
                QDate end(y2, fd.m2, fd.d2);
                if (end.isValid() && end < start && !fd.y2)
                    end = end.addYears(1);  // « du 28 décembre au 3 janvier »
                if (end.isValid() && end > start && start.daysTo(end) <= 62) {
                    if (fd.pair)
                        days.append(end);
                    else
                        for (QDate d = start.addDays(1); d <= end; d = d.addDays(1))
                            days.append(d);
                }
            }
            ctxMonth = days.last().month();
            ctxYear = days.last().year();
            const QString title = titles.at(k);
            const QString type = guessType(title, line);
            for (const QDate &d : days) {
                Candidate c;
                c.date = d;
                c.title = title;
                c.type = type;
                c.source = line.simplified();
                c.fromRange = days.size() > 1;
                c.guessedYear = guessed;
                out.append(c);
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Candidate &a, const Candidate &b) { return a.date < b.date; });
    return out;
}

// ---------------------------------------------------------------------------
// Événements importés (fichier de l'utilisateur)
// ---------------------------------------------------------------------------
UserEvents::UserEvents()
{
    load();
}

QString UserEvents::filePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(QStringLiteral("regie-chauny/evenements-importes.json"));
}

QString UserEvents::add(QList<Event> events)
{
    QString batch = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    // Deux imports dans la même milliseconde (tests) : numéros distincts.
    while (batchSize(batch) > 0)
        batch += QLatin1Char('+');
    for (Event &e : events)
        e.batch = batch;
    m_events.append(events);
    save();
    return batch;
}

QString UserEvents::lastBatch() const
{
    QString last;
    for (const Event &e : m_events)
        if (e.batch > last)
            last = e.batch;
    return last;
}

int UserEvents::batchSize(const QString &batch) const
{
    return int(std::count_if(m_events.begin(), m_events.end(), [&](const Event &e) { return e.batch == batch; }));
}

int UserEvents::removeBatch(const QString &batch)
{
    const qsizetype n = m_events.removeIf([&](const Event &e) { return e.batch == batch; });
    if (n)
        save();
    return int(n);
}

bool UserEvents::remove(const Event &event)
{
    for (qsizetype i = 0; i < m_events.size(); ++i) {
        const Event &e = m_events.at(i);
        if (e.date == event.date && e.title == event.title && e.type == event.type && e.batch == event.batch) {
            m_events.removeAt(i);
            save();
            return true;
        }
    }
    return false;
}

void UserEvents::clear()
{
    m_events.clear();
    save();
}

QString UserEvents::exportDataJs() const
{
    QList<Event> sorted = m_events;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Event &a, const Event &b) { return a.date < b.date; });
    auto str = [](const QString &s) {
        const QByteArray j = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(j.mid(1, j.size() - 2));
    };
    QStringList lines;
    for (const Event &e : sorted)
        lines.append(QStringLiteral("    {\"date\": %1, \"title\": %2, \"type\": %3},")
                         .arg(str(e.date.toString(Qt::ISODate)), str(e.title), str(e.type)));
    return lines.join(QLatin1Char('\n'));
}

bool UserEvents::load()
{
    m_events.clear();
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("evenements")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        Event e{QDate::fromString(o.value(QStringLiteral("date")).toString(), Qt::ISODate),
                o.value(QStringLiteral("title")).toString(), o.value(QStringLiteral("type")).toString(),
                o.value(QStringLiteral("import")).toString()};
        if (e.batch.isEmpty())
            e.batch = QStringLiteral("0");
        if (e.date.isValid() && !e.title.isEmpty())
            m_events.append(e);
    }
    return true;
}

bool UserEvents::save() const
{
    const QString path = filePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonArray arr;
    for (const Event &e : m_events)
        arr.append(QJsonObject{{QStringLiteral("date"), e.date.toString(Qt::ISODate)},
                               {QStringLiteral("title"), e.title},
                               {QStringLiteral("type"), e.type},
                               {QStringLiteral("import"), e.batch}});
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("evenements"), arr}})
                .toJson(QJsonDocument::Indented));
    return f.commit();
}

} // namespace mt::regie
