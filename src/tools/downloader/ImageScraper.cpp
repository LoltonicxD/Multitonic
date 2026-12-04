#include "tools/downloader/ImageScraper.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace mt::images {

namespace {

const QRegularExpression &tagRe()
{
    static const QRegularExpression re(QStringLiteral("<(img|source|meta|link|a|base|image|div|section|span|figure|video)\\b([^>]*)>"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re;
}

QHash<QString, QString> attributes(const QString &attrText)
{
    static const QRegularExpression re(
        QStringLiteral("([a-zA-Z_:][-a-zA-Z0-9_:.]*)\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s\"'>]+))"));
    QHash<QString, QString> out;
    auto it = re.globalMatch(attrText);
    while (it.hasNext()) {
        const auto m = it.next();
        QString v = m.captured(2);
        if (v.isNull())
            v = m.captured(3);
        if (v.isNull())
            v = m.captured(4);
        const QString key = m.captured(1).toLower();
        if (!out.contains(key))
            out.insert(key, decodeEntities(v.trimmed()));
    }
    return out;
}

QStringList cssUrls(const QString &css)
{
    static const QRegularExpression re(QStringLiteral("url\\(\\s*(?:\"([^\"]+)\"|'([^']+)'|([^)\\s]+))\\s*\\)"),
                                       QRegularExpression::CaseInsensitiveOption);
    QStringList out;
    auto it = re.globalMatch(css);
    while (it.hasNext()) {
        const auto m = it.next();
        QString v = m.captured(1);
        if (v.isEmpty())
            v = m.captured(2);
        if (v.isEmpty())
            v = m.captured(3);
        out << decodeEntities(v);
    }
    return out;
}

} // namespace

QString decodeEntities(const QString &s)
{
    if (!s.contains('&'))
        return s;
    QString out = s;
    static const QRegularExpression num(QStringLiteral("&#(x?)([0-9a-fA-F]+);"));
    QRegularExpressionMatch m;
    int from = 0;
    while ((m = num.match(out, from)).hasMatch()) {
        bool ok = false;
        const uint code = m.captured(2).toUInt(&ok, m.captured(1).isEmpty() ? 10 : 16);
        const QString rep = ok ? QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1) : QString();
        out.replace(m.capturedStart(), m.capturedLength(), rep);
        from = m.capturedStart() + rep.size();
    }
    out.replace(QLatin1String("&quot;"), QLatin1String("\""));
    out.replace(QLatin1String("&apos;"), QLatin1String("'"));
    out.replace(QLatin1String("&lt;"), QLatin1String("<"));
    out.replace(QLatin1String("&gt;"), QLatin1String(">"));
    out.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    out.replace(QLatin1String("&amp;"), QLatin1String("&"));
    return out;
}

bool looksLikeImagePath(const QString &path)
{
    static const QRegularExpression re(QStringLiteral("\\.(jpe?g|png|gif|webp|avif|bmp|svg|tiff?|ico|jfif)$"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(path).hasMatch();
}

QString bestFromSrcset(const QString &srcset)
{
    // Les adresses peuvent contenir des virgules : on découpe sur « , » suivi d'un espace
    // ou après un descripteur.
    static const QRegularExpression item(QStringLiteral("\\s*([^\\s,][^\\s]*)(?:\\s+([0-9.]+)([wx]))?\\s*(?:,|$)"));
    QString best;
    double bestScore = -1;
    auto it = item.globalMatch(srcset);
    while (it.hasNext()) {
        const auto m = it.next();
        QString url = m.captured(1);
        if (url.endsWith(','))
            url.chop(1);
        if (url.isEmpty())
            continue;
        double score = 1;
        if (!m.captured(2).isEmpty())
            score = m.captured(2).toDouble() * (m.captured(3) == QLatin1String("x") ? 1000 : 1);
        if (score > bestScore) {
            bestScore = score;
            best = url;
        }
    }
    return best;
}

QVector<Candidate> extractImageUrls(const QString &html, const QUrl &pageUrl)
{
    QVector<Candidate> out;
    QSet<QString> seen;
    QUrl base = pageUrl;

    auto add = [&](const QString &raw, const QString &origin) {
        const QString v = raw.trimmed();
        if (v.isEmpty() || v.startsWith(QLatin1String("data:"), Qt::CaseInsensitive)
            || v.startsWith(QLatin1String("javascript:"), Qt::CaseInsensitive) || v.startsWith('#'))
            return;
        QUrl u = base.resolved(QUrl(v));
        if (!u.isValid() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https")))
            return;
        u.setFragment({});
        const QString key = u.toString(QUrl::FullyEncoded);
        if (seen.contains(key))
            return;
        seen.insert(key);
        out.push_back({u, origin});
    };

    auto it = tagRe().globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString tag = m.captured(1).toLower();
        const QHash<QString, QString> a = attributes(m.captured(2));
        if (tag == QLatin1String("base")) {
            if (a.contains(QStringLiteral("href")))
                base = pageUrl.resolved(QUrl(a.value(QStringLiteral("href"))));
            continue;
        }
        if (tag == QLatin1String("img") || tag == QLatin1String("source") || tag == QLatin1String("image")
            || tag == QLatin1String("video")) {
            // Les images « paresseuses » mettent la vraie adresse dans data-*.
            for (const char *key : {"data-srcset", "srcset"}) {
                const QString best = bestFromSrcset(a.value(QLatin1String(key)));
                if (!best.isEmpty())
                    add(best, QStringLiteral("srcset"));
            }
            for (const char *key : {"data-src", "data-original", "data-lazy-src", "data-full", "data-large",
                                    "data-hi-res-src", "src", "href", "xlink:href", "poster"}) {
                const QString v = a.value(QLatin1String(key));
                if (v.isEmpty())
                    continue;
                if (tag == QLatin1String("source") && !a.contains(QStringLiteral("srcset")) && key == QLatin1String("src")
                    && !looksLikeImagePath(QUrl(v).path()))
                    continue; // <source src> d'une vidéo
                if (tag == QLatin1String("video") && key != QLatin1String("poster"))
                    continue;
                add(v, tag == QLatin1String("video") ? QStringLiteral("affiche") : QStringLiteral("img"));
            }
        } else if (tag == QLatin1String("meta")) {
            const QString prop = (a.value(QStringLiteral("property")) + a.value(QStringLiteral("name"))).toLower();
            if (prop == QLatin1String("og:image") || prop == QLatin1String("og:image:url")
                || prop == QLatin1String("og:image:secure_url") || prop == QLatin1String("twitter:image")
                || prop == QLatin1String("twitter:image:src"))
                add(a.value(QStringLiteral("content")), QStringLiteral("aperçu"));
        } else if (tag == QLatin1String("link")) {
            const QString rel = a.value(QStringLiteral("rel")).toLower();
            if (rel.contains(QLatin1String("image_src")) || rel.contains(QLatin1String("apple-touch-icon")))
                add(a.value(QStringLiteral("href")), QStringLiteral("icône"));
        } else if (tag == QLatin1String("a")) {
            const QString href = a.value(QStringLiteral("href"));
            if (looksLikeImagePath(QUrl(href).path()))
                add(href, QStringLiteral("lien"));
        }
        if (a.contains(QStringLiteral("style")))
            for (const QString &u : cssUrls(a.value(QStringLiteral("style"))))
                add(u, QStringLiteral("css"));
    }
    // Feuilles de style intégrées.
    static const QRegularExpression styleRe(QStringLiteral("<style[^>]*>(.*?)</style>"),
                                            QRegularExpression::CaseInsensitiveOption
                                                | QRegularExpression::DotMatchesEverythingOption);
    auto sit = styleRe.globalMatch(html);
    while (sit.hasNext())
        for (const QString &u : cssUrls(sit.next().captured(1)))
            if (looksLikeImagePath(QUrl(u).path()))
                add(u, QStringLiteral("css"));
    return out;
}

QString detectExtension(const QByteArray &data, const QByteArray &mimeType)
{
    if (data.startsWith("\xFF\xD8\xFF"))
        return QStringLiteral("jpg");
    if (data.startsWith("\x89PNG"))
        return QStringLiteral("png");
    if (data.startsWith("GIF8"))
        return QStringLiteral("gif");
    if (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP")
        return QStringLiteral("webp");
    if (data.mid(4, 8) == "ftypavif" || data.mid(4, 8) == "ftypavis")
        return QStringLiteral("avif");
    if (data.startsWith("BM"))
        return QStringLiteral("bmp");
    if (data.startsWith("II*\0") || data.startsWith("MM\0*"))
        return QStringLiteral("tif");
    if (data.startsWith(QByteArray("\0\0\1\0", 4)))
        return QStringLiteral("ico");
    const QByteArray head = data.left(512).trimmed().toLower();
    if (head.startsWith("<svg") || (head.startsWith("<?xml") && data.left(2048).toLower().contains("<svg")))
        return QStringLiteral("svg");
    const QByteArray mime = mimeType.toLower();
    static const QHash<QByteArray, QString> map = {
        {"image/jpeg", QStringLiteral("jpg")}, {"image/png", QStringLiteral("png")},
        {"image/gif", QStringLiteral("gif")},  {"image/webp", QStringLiteral("webp")},
        {"image/avif", QStringLiteral("avif")}, {"image/svg+xml", QStringLiteral("svg")},
        {"image/bmp", QStringLiteral("bmp")},  {"image/x-icon", QStringLiteral("ico")},
        {"image/tiff", QStringLiteral("tif")}};
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        if (mime.startsWith(it.key()))
            return it.value();
    return {};
}

QString fileNameFor(const QUrl &url, const QByteArray &mimeType, const QByteArray &data)
{
    QString name = QFileInfo(url.path()).fileName();
    name = QUrl::fromPercentEncoding(name.toUtf8());
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1F]"));
    name.replace(bad, QStringLiteral("_"));
    name = name.trimmed();
    while (name.startsWith('.'))
        name.remove(0, 1);
    if (name.size() > 120)
        name = name.left(80) + name.right(20);
    const QString ext = detectExtension(data, mimeType);
    QString stem = QFileInfo(name).completeBaseName();
    QString current = QFileInfo(name).suffix().toLower();
    if (stem.isEmpty()) {
        stem = url.host().isEmpty() ? QStringLiteral("image") : QStringLiteral("image-") + url.host();
        current.clear();
    }
    if (!ext.isEmpty() && current != ext && !(ext == QLatin1String("jpg") && (current == QLatin1String("jpeg") || current == QLatin1String("jfif"))))
        return stem + '.' + ext;
    if (current.isEmpty())
        return stem + '.' + (ext.isEmpty() ? QStringLiteral("img") : ext);
    return stem + '.' + current;
}

QString uniqueName(const QString &dir, const QString &name, const QStringList &reserved)
{
    const QFileInfo fi(name);
    const QString stem = fi.completeBaseName();
    const QString suffix = fi.suffix().isEmpty() ? QString() : '.' + fi.suffix();
    QString candidate = name;
    int n = 2;
    while (QFileInfo::exists(QDir(dir).filePath(candidate)) || reserved.contains(candidate, Qt::CaseInsensitive))
        candidate = QStringLiteral("%1 (%2)%3").arg(stem).arg(n++).arg(suffix);
    return candidate;
}

} // namespace mt::images
