#include "tools/editor/Subtitles.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace mt::editor::subtitles {

QString srtTime(double seconds)
{
    const qint64 ms = std::max<qint64>(0, qRound64(seconds * 1000));
    return QStringLiteral("%1:%2:%3,%4")
        .arg(ms / 3600000, 2, 10, QChar('0'))
        .arg(ms / 60000 % 60, 2, 10, QChar('0'))
        .arg(ms / 1000 % 60, 2, 10, QChar('0'))
        .arg(ms % 1000, 3, 10, QChar('0'));
}

QString toSrt(const QVector<TextClip> &cues)
{
    QVector<TextClip> sorted = cues;
    std::stable_sort(sorted.begin(), sorted.end(), [](const TextClip &a, const TextClip &b) { return a.start < b.start; });
    QString out;
    int n = 0;
    for (const TextClip &c : sorted) {
        const QString text = c.text.trimmed();
        if (text.isEmpty())
            continue;
        out += QStringLiteral("%1\n%2 --> %3\n%4\n\n").arg(++n).arg(srtTime(c.start), srtTime(c.end()), text);
    }
    return out;
}

namespace {

double parseTime(const QString &s, bool *ok)
{
    // 00:01:02,345 · 00:01:02.345 · 01:02.345 (WebVTT)
    static const QRegularExpression re(QStringLiteral("^(?:(\\d+):)?(\\d{1,2}):(\\d{1,2})[,.](\\d{1,3})$"));
    const QRegularExpressionMatch m = re.match(s.trimmed());
    *ok = m.hasMatch();
    if (!*ok)
        return 0;
    const QString msText = m.captured(4).leftJustified(3, '0');
    return m.captured(1).toInt() * 3600.0 + m.captured(2).toInt() * 60.0 + m.captured(3).toInt()
         + msText.toInt() / 1000.0;
}

bool isNoise(const QString &text)
{
    // Annotations produites par la reconnaissance : [Musique], (applaudissements), [BLANK_AUDIO]…
    static const QRegularExpression re(QStringLiteral("^[\\[\\(♪*].*[\\]\\)♪*]$"));
    return re.match(text).hasMatch();
}

} // namespace

QVector<TextClip> fromSrt(const QString &content, QString *error)
{
    QVector<TextClip> cues;
    QString text = content;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace('\r', '\n');
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    const QStringList blocks = text.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")), Qt::SkipEmptyParts);
    static const QRegularExpression arrow(QStringLiteral("^\\s*(\\S+)\\s*-->\\s*(\\S+)"));
    static const QRegularExpression tags(QStringLiteral("<[^>]*>|\\{\\\\[^}]*\\}"));
    for (const QString &block : blocks) {
        const QStringList lines = block.split('\n');
        int i = 0;
        while (i < lines.size() && !lines.at(i).contains(QStringLiteral("-->")))
            ++i;
        if (i >= lines.size())
            continue;
        const QRegularExpressionMatch m = arrow.match(lines.at(i));
        bool ok1 = false, ok2 = false;
        const double start = m.hasMatch() ? parseTime(m.captured(1), &ok1) : 0;
        const double end = m.hasMatch() ? parseTime(m.captured(2), &ok2) : 0;
        if (!ok1 || !ok2 || end <= start)
            continue;
        QStringList body = lines.mid(i + 1);
        for (QString &l : body)
            l = l.remove(tags).trimmed();
        body.removeAll(QString());
        if (body.isEmpty())
            continue;
        TextClip c;
        c.id = EditProject::newId();
        c.text = body.join('\n');
        c.start = start;
        c.duration = end - start;
        cues.append(c);
    }
    if (cues.isEmpty() && error)
        *error = QObject::tr("Aucun sous-titre lisible dans ce fichier.");
    std::stable_sort(cues.begin(), cues.end(), [](const TextClip &a, const TextClip &b) { return a.start < b.start; });
    return cues;
}

QString wrapLines(const QString &input, int lineChars)
{
    const QString text = input.simplified();
    if (text.size() <= lineChars)
        return text;
    // Espace le plus proche du milieu.
    const int mid = int(text.size()) / 2;
    int best = -1;
    for (int d = 0; d <= mid; ++d) {
        if (mid - d > 0 && text.at(mid - d) == ' ') {
            best = mid - d;
            break;
        }
        if (mid + d < text.size() && text.at(mid + d) == ' ') {
            best = mid + d;
            break;
        }
    }
    if (best < 0)
        return text;
    return text.left(best) + '\n' + text.mid(best + 1);
}

QVector<TextClip> cuesFromSegments(const QVector<Segment> &segments, const CueOptions &opt)
{
    struct Piece
    {
        double start, end;
        QString text;
    };
    QVector<Piece> pieces;
    const int maxChars = std::max(8, opt.maxChars);
    for (const Segment &s : segments) {
        const QString text = s.text.simplified();
        if (text.isEmpty() || isNoise(text) || s.end <= s.start)
            continue;
        // Découpe en morceaux d'au plus maxChars caractères, à des frontières de mots.
        const QStringList words = text.split(' ', Qt::SkipEmptyParts);
        QStringList chunks;
        QString cur;
        for (const QString &w : words) {
            if (!cur.isEmpty() && cur.size() + 1 + w.size() > maxChars) {
                chunks << cur;
                cur.clear();
            }
            cur += (cur.isEmpty() ? QString() : QStringLiteral(" ")) + w;
        }
        if (!cur.isEmpty())
            chunks << cur;
        // Évite un dernier morceau d'un seul petit mot : il rejoint le précédent s'il reste lisible.
        if (chunks.size() >= 2 && chunks.last().size() <= 4 && chunks.at(chunks.size() - 2).size() + 1 + chunks.last().size() <= maxChars + 6) {
            chunks[chunks.size() - 2] += ' ' + chunks.last();
            chunks.removeLast();
        }
        int totalChars = 0;
        for (const QString &c : chunks)
            totalChars += int(c.size());
        double t = s.start;
        for (const QString &c : chunks) {
            const double d = (s.end - s.start) * c.size() / std::max(1, totalChars);
            pieces.append({t, t + d, c});
            t += d;
        }
    }
    std::stable_sort(pieces.begin(), pieces.end(), [](const Piece &a, const Piece &b) { return a.start < b.start; });

    QVector<TextClip> cues;
    for (int i = 0; i < pieces.size(); ++i) {
        Piece p = pieces.at(i);
        const double next = i + 1 < pieces.size() ? pieces.at(i + 1).start : 1e12;
        if (p.end - p.start < opt.minDuration)
            p.end = std::min(p.start + opt.minDuration, std::max(p.end, next));
        if (next - p.end > 0 && next - p.end < opt.maxGapFill)
            p.end = next;
        p.end = std::min(p.end, next);
        if (p.end - p.start < EditProject::kMinClip)
            continue;
        TextClip c;
        c.id = EditProject::newId();
        c.text = wrapLines(p.text, opt.lineChars);
        c.start = p.start;
        c.duration = p.end - p.start;
        cues.append(c);
    }
    return cues;
}

const QVector<Language> &languages()
{
    static const QVector<Language> list{
        {QString(), QObject::tr("Détection automatique")},
        {QStringLiteral("fr"), QObject::tr("Français")},
        {QStringLiteral("en"), QObject::tr("Anglais")},
        {QStringLiteral("es"), QObject::tr("Espagnol")},
        {QStringLiteral("de"), QObject::tr("Allemand")},
        {QStringLiteral("it"), QObject::tr("Italien")},
        {QStringLiteral("pt"), QObject::tr("Portugais")},
        {QStringLiteral("nl"), QObject::tr("Néerlandais")},
        {QStringLiteral("ar"), QObject::tr("Arabe")},
        {QStringLiteral("tr"), QObject::tr("Turc")},
        {QStringLiteral("pl"), QObject::tr("Polonais")},
        {QStringLiteral("ru"), QObject::tr("Russe")},
        {QStringLiteral("uk"), QObject::tr("Ukrainien")},
        {QStringLiteral("ro"), QObject::tr("Roumain")},
        {QStringLiteral("ja"), QObject::tr("Japonais")},
        {QStringLiteral("zh"), QObject::tr("Chinois")},
        {QStringLiteral("ko"), QObject::tr("Coréen")},
        {QStringLiteral("hi"), QObject::tr("Hindi")},
    };
    return list;
}

QString Model::url() const
{
    return QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/") + file;
}

const QVector<Model> &models()
{
    static const QVector<Model> list{
        {QStringLiteral("base"), QStringLiteral("ggml-base.bin"), QObject::tr("Rapide"),
         QObject::tr("Petit modèle : transcription rapide, quelques erreurs sur les mots rares."), 142},
        {QStringLiteral("small"), QStringLiteral("ggml-small.bin"), QObject::tr("Équilibré (conseillé)"),
         QObject::tr("Bon compromis entre précision et vitesse, très correct en français."), 466},
        {QStringLiteral("turbo"), QStringLiteral("ggml-large-v3-turbo-q5_0.bin"), QObject::tr("Précis"),
         QObject::tr("Le plus précis (large-v3-turbo) : plus lent, idéal pour les vidéos importantes."), 547},
    };
    return list;
}

const Model *model(const QString &id)
{
    for (const Model &m : models())
        if (m.id == id)
            return &m;
    return nullptr;
}

QString modelsDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("whisper"));
}

QString modelPath(const Model &m)
{
    return QDir(modelsDirectory()).filePath(m.file);
}

bool isModelInstalled(const Model &m)
{
    const QFileInfo fi(modelPath(m));
    return fi.isFile() && fi.size() > 1024 * 1024;
}

const QVector<Style> &styles()
{
    static const QVector<Style> list = [] {
        QVector<Style> out;
        auto base = [] { return EditProject::defaultSubtitleStyle(); };

        out.append({QObject::tr("Classique"), base()});

        TextClip box = base();
        box.outline = 0;
        box.shadow = false;
        box.background = true;
        box.backgroundColor = QColor(0, 0, 0, 175);
        box.bold = false;
        out.append({QObject::tr("Boîte noire"), box});

        TextClip yellow = base();
        yellow.color = QColor(255, 221, 0);
        yellow.outline = 11;
        out.append({QObject::tr("Jaune"), yellow});

        TextClip social = base();
        social.size = 7.5;
        social.outline = 16;
        social.position = QPointF(0.5, 0.72);
        social.animationIn = TextAnimation::Pop;
        social.animationDuration = 0.15;
        out.append({QObject::tr("Réseaux (gros, animé)"), social});

        TextClip neon = base();
        neon.outline = 0;
        neon.shadow = false;
        neon.glow = true;
        neon.glowColor = QColor(0, 200, 255);
        neon.glowSize = 45;
        out.append({QObject::tr("Néon"), neon});

        TextClip discreet = base();
        discreet.size = 4.2;
        discreet.bold = false;
        discreet.outline = 0;
        discreet.shadowDistance = 4;
        discreet.shadowBlur = 40;
        discreet.position = QPointF(0.5, 0.9);
        out.append({QObject::tr("Discret"), discreet});
        return out;
    }();
    return list;
}

} // namespace mt::editor::subtitles
