#include "tools/document/DocumentImport.h"

#include "core/Zip.h"

#include <QAbstractTextDocumentLayout>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

#include <functional>
#include <optional>
#include <QSet>

namespace mt::docs {

namespace {

constexpr double kPxPerPt = kLayoutDpi / 72.0;

// ---------------------------------------------------------------------------
// Outils XML indépendants des préfixes d'espace de noms
// ---------------------------------------------------------------------------

QString localName(const QString &qualified)
{
    const int colon = qualified.lastIndexOf(':');
    return colon < 0 ? qualified : qualified.mid(colon + 1);
}

bool is(const QDomElement &e, const char *name)
{
    return localName(e.tagName()) == QLatin1String(name);
}

QString attr(const QDomElement &e, const char *name, const QString &fallback = {})
{
    const QDomNamedNodeMap attrs = e.attributes();
    for (int i = 0; i < attrs.count(); ++i) {
        const QDomAttr a = attrs.item(i).toAttr();
        if (localName(a.name()) == QLatin1String(name))
            return a.value();
    }
    return fallback;
}

// Attribut avec préfixe précis (pour distinguer fo:margin-left de style:…).
QString qattr(const QDomElement &e, const char *qualified, const QString &fallback = {})
{
    return e.hasAttribute(QLatin1String(qualified)) ? e.attribute(QLatin1String(qualified)) : fallback;
}

QDomElement child(const QDomElement &e, const char *name)
{
    for (QDomElement c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (is(c, name))
            return c;
    return {};
}

QDomElement descendant(const QDomElement &e, const char *name)
{
    for (QDomElement c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        if (is(c, name))
            return c;
        const QDomElement d = descendant(c, name);
        if (!d.isNull())
            return d;
    }
    return {};
}

bool parseXml(const QByteArray &data, QDomDocument *doc)
{
    if (data.isEmpty())
        return false;
    return bool(doc->setContent(data));
}

// ---------------------------------------------------------------------------
// Propriétés de texte et de paragraphe (communes à Word et OpenDocument)
// ---------------------------------------------------------------------------

struct RunProps
{
    std::optional<bool> bold, italic, underline, strike, caps, smallCaps;
    std::optional<double> sizePt;
    std::optional<QColor> color, background;
    std::optional<QString> font;
    std::optional<int> vertical; // 1 = exposant, -1 = indice, 0 = normal

    void merge(const RunProps &o)
    {
        if (o.bold) bold = o.bold;
        if (o.italic) italic = o.italic;
        if (o.underline) underline = o.underline;
        if (o.strike) strike = o.strike;
        if (o.caps) caps = o.caps;
        if (o.smallCaps) smallCaps = o.smallCaps;
        if (o.sizePt) sizePt = o.sizePt;
        if (o.color) color = o.color;
        if (o.background) background = o.background;
        if (o.font) font = o.font;
        if (o.vertical) vertical = o.vertical;
    }

    QTextCharFormat format() const
    {
        QTextCharFormat f;
        if (bold)
            f.setFontWeight(*bold ? QFont::Bold : QFont::Normal);
        if (italic)
            f.setFontItalic(*italic);
        if (underline)
            f.setFontUnderline(*underline);
        if (strike)
            f.setFontStrikeOut(*strike);
        if (caps && *caps)
            f.setFontCapitalization(QFont::AllUppercase);
        else if (smallCaps && *smallCaps)
            f.setFontCapitalization(QFont::SmallCaps);
        if (sizePt && *sizePt > 0)
            f.setFontPointSize(*sizePt);
        if (color && color->isValid())
            f.setForeground(*color);
        if (background && background->isValid())
            f.setBackground(*background);
        if (font && !font->isEmpty())
            f.setFontFamilies({*font});
        if (vertical)
            f.setVerticalAlignment(*vertical > 0 ? QTextCharFormat::AlignSuperScript
                                   : *vertical < 0 ? QTextCharFormat::AlignSubScript
                                                   : QTextCharFormat::AlignNormal);
        return f;
    }
};

struct ParaProps
{
    std::optional<Qt::Alignment> align;
    std::optional<double> before, after, left, right, firstLine; // points
    std::optional<double> lineFactor;     // interligne proportionnel (1 = simple)
    std::optional<double> lineExact;      // interligne fixe (points)
    std::optional<double> lineAtLeast;
    std::optional<bool> pageBreakBefore, keepNext;
    std::optional<QColor> background;
    std::optional<int> numId, level;
    std::optional<int> heading;
    RunProps run;

    void merge(const ParaProps &o)
    {
        if (o.align) align = o.align;
        if (o.before) before = o.before;
        if (o.after) after = o.after;
        if (o.left) left = o.left;
        if (o.right) right = o.right;
        if (o.firstLine) firstLine = o.firstLine;
        if (o.lineFactor) { lineFactor = o.lineFactor; lineExact.reset(); lineAtLeast.reset(); }
        if (o.lineExact) { lineExact = o.lineExact; lineFactor.reset(); lineAtLeast.reset(); }
        if (o.lineAtLeast) { lineAtLeast = o.lineAtLeast; lineFactor.reset(); lineExact.reset(); }
        if (o.pageBreakBefore) pageBreakBefore = o.pageBreakBefore;
        if (o.keepNext) keepNext = o.keepNext;
        if (o.background) background = o.background;
        if (o.numId) numId = o.numId;
        if (o.level) level = o.level;
        if (o.heading) heading = o.heading;
        run.merge(o.run);
    }

    QTextBlockFormat format() const
    {
        QTextBlockFormat f;
        f.setAlignment(align.value_or(Qt::AlignLeft | Qt::AlignAbsolute));
        f.setTopMargin(before.value_or(0) * kPxPerPt);
        f.setBottomMargin(after.value_or(0) * kPxPerPt);
        f.setLeftMargin(left.value_or(0) * kPxPerPt);
        f.setRightMargin(right.value_or(0) * kPxPerPt);
        f.setTextIndent(firstLine.value_or(0) * kPxPerPt);
        if (lineExact)
            f.setLineHeight(*lineExact * kPxPerPt, QTextBlockFormat::FixedHeight);
        else if (lineAtLeast)
            f.setLineHeight(*lineAtLeast * kPxPerPt, QTextBlockFormat::MinimumHeight);
        else if (lineFactor && std::abs(*lineFactor - 1.0) > 0.01)
            f.setLineHeight(*lineFactor * 100.0, QTextBlockFormat::ProportionalHeight);
        if (pageBreakBefore && *pageBreakBefore)
            f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (background && background->isValid())
            f.setBackground(*background);
        if (heading)
            f.setHeadingLevel(*heading);
        return f;
    }
};

QColor hexColor(const QString &v)
{
    if (v.isEmpty() || v == QLatin1String("auto") || v == QLatin1String("transparent"))
        return {};
    const QString s = v.startsWith('#') ? v : '#' + v;
    const QColor c(s);
    return c.isValid() ? c : QColor();
}

QColor highlightColor(const QString &name)
{
    static const QHash<QString, QColor> map = {
        {"yellow", QColor(255, 255, 0)},    {"green", QColor(0, 255, 0)},      {"cyan", QColor(0, 255, 255)},
        {"magenta", QColor(255, 0, 255)},   {"blue", QColor(0, 0, 255)},       {"red", QColor(255, 0, 0)},
        {"darkBlue", QColor(0, 0, 128)},    {"darkCyan", QColor(0, 128, 128)}, {"darkGreen", QColor(0, 128, 0)},
        {"darkMagenta", QColor(128, 0, 128)}, {"darkRed", QColor(128, 0, 0)}, {"darkYellow", QColor(128, 128, 0)},
        {"darkGray", QColor(128, 128, 128)}, {"lightGray", QColor(192, 192, 192)}, {"black", QColor(0, 0, 0)},
        {"white", QColor(255, 255, 255)}};
    return map.value(name);
}

// Longueur OpenDocument (« 2.5cm », « 12pt », « 0.5in »…) en points.
std::optional<double> odfLength(const QString &v)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(-?[0-9.]+)\\s*(cm|mm|in|pt|pc|px)?\\s*$"));
    const auto m = re.match(v);
    if (!m.hasMatch())
        return std::nullopt;
    const double n = m.captured(1).toDouble();
    const QString u = m.captured(2);
    if (u == QLatin1String("cm")) return n * 72.0 / 2.54;
    if (u == QLatin1String("mm")) return n * 72.0 / 25.4;
    if (u == QLatin1String("in")) return n * 72.0;
    if (u == QLatin1String("pc")) return n * 12.0;
    if (u == QLatin1String("px")) return n * 0.75;
    return n;
}

// ---------------------------------------------------------------------------
// Construction du QTextDocument
// ---------------------------------------------------------------------------

class Builder
{
public:
    explicit Builder(QTextDocument *doc) : m_doc(doc), m_cursor(doc) {}

    QTextCursor &cursor() { return m_cursor; }

    // listKey : identifiant de la liste à laquelle ce paragraphe appartient (vide = aucune).
    void beginParagraph(const ParaProps &p, const QString &listKey = {}, const QTextListFormat &listFormat = {})
    {
        QTextBlockFormat bf = p.format();
        if (m_pendingPageBreak) {
            bf.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            m_pendingPageBreak = false;
        }
        const QTextCharFormat cf = p.run.format();
        if (m_freshBlock) {
            m_cursor.setBlockFormat(bf);
            // Dans le premier bloc d'une cellule, le format de caractère du bloc porte aussi
            // celui de la cellule (fusion, fond…) : on le complète au lieu de le remplacer.
            if (m_cursor.currentTable()) {
                QTextCharFormat merged = m_cursor.blockCharFormat();
                QTextCharFormat runOnly = cf;
                runOnly.clearBackground();
                merged.merge(runOnly);
                m_cursor.setBlockCharFormat(merged);
            } else {
                m_cursor.setBlockCharFormat(cf);
            }
            m_freshBlock = false;
        } else {
            m_cursor.insertBlock(bf, cf);
        }
        if (!listKey.isEmpty()) {
            QTextList *list = m_lists.value(listKey);
            if (list)
                list->add(m_cursor.block());
            else
                m_lists.insert(listKey, m_cursor.createList(listFormat));
        }
        m_paragraphOpen = true;
    }

    void text(const QString &t, const QTextCharFormat &f)
    {
        ensureParagraph();
        if (!t.isEmpty())
            m_cursor.insertText(t, f);
    }

    void image(const QImage &img, double widthPt, double heightPt)
    {
        if (img.isNull())
            return;
        ensureParagraph();
        const QString name = QStringLiteral("mt-image-%1").arg(++m_imageCount);
        m_doc->addResource(QTextDocument::ImageResource, QUrl(name), img);
        if (widthPt <= 0 || heightPt <= 0) {
            widthPt = img.width() * 0.75;
            heightPt = img.height() * 0.75;
        }
        // Jamais plus large que la zone de texte.
        if (m_maxWidthPt > 0 && widthPt > m_maxWidthPt) {
            heightPt *= m_maxWidthPt / widthPt;
            widthPt = m_maxWidthPt;
        }
        QTextImageFormat f;
        f.setName(name);
        f.setWidth(widthPt * kPxPerPt);
        f.setHeight(heightPt * kPxPerPt);
        m_cursor.insertImage(f);
    }

    void lineBreak() { text(QString(QChar::LineSeparator), m_cursor.charFormat()); }
    void pageBreak() { m_pendingPageBreak = true; }

    // Les cellules et le corps commencent par un bloc vide à réutiliser.
    void enterContainer(const QTextCursor &c)
    {
        m_cursor = c;
        m_freshBlock = true;
        m_paragraphOpen = false;
    }

    void ensureParagraph()
    {
        if (!m_paragraphOpen && m_freshBlock) {
            m_freshBlock = false;
            m_paragraphOpen = true;
        }
    }

    void afterTable(QTextTable *table)
    {
        m_cursor = table->lastCursorPosition();
        m_cursor.movePosition(QTextCursor::NextBlock);
        m_freshBlock = true;
        m_paragraphOpen = false;
    }

    void setMaxWidth(double pt) { m_maxWidthPt = pt; }
    void warn(const QString &w)
    {
        if (!m_warnings.contains(w))
            m_warnings << w;
    }
    QStringList warnings() const { return m_warnings; }

private:
    QTextDocument *m_doc;
    QTextCursor m_cursor;
    bool m_freshBlock = true;
    bool m_paragraphOpen = false;
    bool m_pendingPageBreak = false;
    int m_imageCount = 0;
    double m_maxWidthPt = 0;
    QHash<QString, QTextList *> m_lists;
    QStringList m_warnings;
};

QTextListFormat::Style listStyle(const QString &kind, int level)
{
    if (kind == QLatin1String("decimal") || kind == QLatin1String("1") || kind == QLatin1String("decimalZero"))
        return QTextListFormat::ListDecimal;
    if (kind == QLatin1String("lowerLetter") || kind == QLatin1String("a"))
        return QTextListFormat::ListLowerAlpha;
    if (kind == QLatin1String("upperLetter") || kind == QLatin1String("A"))
        return QTextListFormat::ListUpperAlpha;
    if (kind == QLatin1String("lowerRoman") || kind == QLatin1String("i"))
        return QTextListFormat::ListLowerRoman;
    if (kind == QLatin1String("upperRoman") || kind == QLatin1String("I"))
        return QTextListFormat::ListUpperRoman;
    static const QTextListFormat::Style bullets[] = {QTextListFormat::ListDisc, QTextListFormat::ListCircle,
                                                     QTextListFormat::ListSquare};
    return bullets[level % 3];
}

// ===========================================================================
// DOCX
// ===========================================================================

class DocxReader
{
public:
    DocxReader(const zip::Reader &zip, QTextDocument *doc) : m_zip(zip), m_doc(doc), m_b(doc) {}

    bool read(PageSetup *page, QString *error)
    {
        QDomDocument main;
        if (!parseXml(m_zip.read(QStringLiteral("word/document.xml")), &main)) {
            *error = QObject::tr("Ce fichier n'est pas un document Word valide (word/document.xml manquant).");
            return false;
        }
        loadRelations();
        loadStyles();
        loadNumbering();
        const QDomElement body = child(main.documentElement(), "body");
        // Format de page (dernière section).
        const QDomElement sect = child(body, "sectPr");
        if (!sect.isNull())
            readSection(sect, page);
        m_b.setMaxWidth((page->sizeMm.width() - page->marginsMm.left() - page->marginsMm.right()) * 72.0 / 25.4);

        QFont base(m_defaults.run.font.value_or(QStringLiteral("Calibri")));
        base.setPointSizeF(m_defaults.run.sizePt.value_or(11.0));
        m_doc->setDefaultFont(base);

        QDomDocument core;
        if (parseXml(m_zip.read(QStringLiteral("docProps/core.xml")), &core)) {
            const QDomElement title = descendant(core.documentElement(), "title");
            page->title = title.text().trimmed();
        }
        if (m_zip.contains(QStringLiteral("word/header1.xml")) || m_zip.contains(QStringLiteral("word/footer1.xml")))
            m_b.warn(QObject::tr("En-têtes et pieds de page non reproduits"));
        if (m_zip.contains(QStringLiteral("word/footnotes.xml")))
            m_footnotes = true;
        blockContent(body);
        if (m_footnotes && m_footnoteSeen)
            m_b.warn(QObject::tr("Notes de bas de page non reproduites"));
        m_warnings = m_b.warnings();
        return true;
    }

    QStringList warnings() const { return m_warnings; }

private:
    // --- Parties annexes ---
    void loadRelations()
    {
        QDomDocument rels;
        if (!parseXml(m_zip.read(QStringLiteral("word/_rels/document.xml.rels")), &rels))
            return;
        for (QDomElement r = rels.documentElement().firstChildElement(); !r.isNull(); r = r.nextSiblingElement()) {
            const QString id = attr(r, "Id");
            const QString target = attr(r, "Target");
            const bool external = attr(r, "TargetMode") == QLatin1String("External");
            m_rels.insert(id, external ? target : resolvePart(target));
        }
    }

    static QString resolvePart(QString target)
    {
        if (target.startsWith('/'))
            return target.mid(1);
        QString path = QStringLiteral("word/") + target;
        // Normalise les « ../ ».
        QStringList parts;
        for (const QString &p : path.split('/')) {
            if (p == QLatin1String(".."))
                parts.removeLast();
            else if (p != QLatin1String("."))
                parts << p;
        }
        return parts.join('/');
    }

    static RunProps readRun(const QDomElement &rPr)
    {
        RunProps r;
        if (rPr.isNull())
            return r;
        auto flag = [](const QDomElement &e) -> std::optional<bool> {
            if (e.isNull())
                return std::nullopt;
            const QString v = attr(e, "val");
            return !(v == QLatin1String("0") || v == QLatin1String("false") || v == QLatin1String("off")
                     || v == QLatin1String("none"));
        };
        for (QDomElement e = rPr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("b")) r.bold = flag(e);
            else if (n == QLatin1String("i")) r.italic = flag(e);
            else if (n == QLatin1String("u")) r.underline = flag(e);
            else if (n == QLatin1String("strike") || n == QLatin1String("dstrike")) r.strike = flag(e);
            else if (n == QLatin1String("caps")) r.caps = flag(e);
            else if (n == QLatin1String("smallCaps")) r.smallCaps = flag(e);
            else if (n == QLatin1String("sz")) {
                bool ok = false;
                const double hp = attr(e, "val").toDouble(&ok);
                if (ok)
                    r.sizePt = hp / 2.0;
            } else if (n == QLatin1String("color")) {
                const QColor c = hexColor(attr(e, "val"));
                if (c.isValid())
                    r.color = c;
            } else if (n == QLatin1String("highlight")) {
                const QColor c = highlightColor(attr(e, "val"));
                if (c.isValid())
                    r.background = c;
            } else if (n == QLatin1String("shd")) {
                const QColor c = hexColor(attr(e, "fill"));
                if (c.isValid())
                    r.background = c;
            } else if (n == QLatin1String("rFonts")) {
                QString f = attr(e, "ascii");
                if (f.isEmpty())
                    f = attr(e, "hAnsi");
                if (!f.isEmpty())
                    r.font = f;
            } else if (n == QLatin1String("vertAlign")) {
                const QString v = attr(e, "val");
                r.vertical = v == QLatin1String("superscript") ? 1 : v == QLatin1String("subscript") ? -1 : 0;
            }
        }
        return r;
    }

    static ParaProps readPara(const QDomElement &pPr)
    {
        ParaProps p;
        if (pPr.isNull())
            return p;
        auto twips = [](const QString &v) -> std::optional<double> {
            bool ok = false;
            const double d = v.toDouble(&ok);
            return ok ? std::optional<double>(d / 20.0) : std::nullopt;
        };
        for (QDomElement e = pPr.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("jc")) {
                const QString v = attr(e, "val");
                if (v == QLatin1String("center")) p.align = Qt::AlignHCenter;
                else if (v == QLatin1String("right") || v == QLatin1String("end")) p.align = Qt::AlignRight | Qt::AlignAbsolute;
                else if (v == QLatin1String("both") || v == QLatin1String("distribute")) p.align = Qt::AlignJustify;
                else p.align = Qt::AlignLeft | Qt::AlignAbsolute;
            } else if (n == QLatin1String("spacing")) {
                if (auto b = twips(attr(e, "before"))) p.before = b;
                if (auto a = twips(attr(e, "after"))) p.after = a;
                bool ok = false;
                const double line = attr(e, "line").toDouble(&ok);
                if (ok && line > 0) {
                    const QString rule = attr(e, "lineRule", QStringLiteral("auto"));
                    if (rule == QLatin1String("exact")) p.lineExact = line / 20.0;
                    else if (rule == QLatin1String("atLeast")) p.lineAtLeast = line / 20.0;
                    else p.lineFactor = line / 240.0;
                }
            } else if (n == QLatin1String("ind")) {
                QString left = attr(e, "left");
                if (left.isEmpty())
                    left = attr(e, "start");
                QString right = attr(e, "right");
                if (right.isEmpty())
                    right = attr(e, "end");
                if (auto l = twips(left)) p.left = l;
                if (auto r = twips(right)) p.right = r;
                if (auto f = twips(attr(e, "firstLine"))) p.firstLine = f;
                if (auto h = twips(attr(e, "hanging"))) p.firstLine = -*h;
            } else if (n == QLatin1String("pageBreakBefore")) {
                p.pageBreakBefore = attr(e, "val") != QLatin1String("0") && attr(e, "val") != QLatin1String("false");
            } else if (n == QLatin1String("keepNext")) {
                p.keepNext = true;
            } else if (n == QLatin1String("shd")) {
                const QColor c = hexColor(attr(e, "fill"));
                if (c.isValid())
                    p.background = c;
            } else if (n == QLatin1String("numPr")) {
                bool ok = false;
                const int id = attr(child(e, "numId"), "val").toInt(&ok);
                if (ok)
                    p.numId = id;
                const QDomElement il = child(e, "ilvl");
                if (!il.isNull())
                    p.level = attr(il, "val").toInt();
            } else if (n == QLatin1String("outlineLvl")) {
                p.heading = attr(e, "val").toInt() + 1;
            } else if (n == QLatin1String("rPr")) {
                p.run = readRun(e);
            }
        }
        return p;
    }

    void loadStyles()
    {
        QDomDocument styles;
        if (!parseXml(m_zip.read(QStringLiteral("word/styles.xml")), &styles))
            return;
        const QDomElement root = styles.documentElement();
        const QDomElement defaults = child(root, "docDefaults");
        if (!defaults.isNull()) {
            m_defaults = readPara(child(child(defaults, "pPrDefault"), "pPr"));
            m_defaults.run.merge(readRun(child(child(defaults, "rPrDefault"), "rPr")));
        }
        for (QDomElement s = root.firstChildElement(); !s.isNull(); s = s.nextSiblingElement()) {
            if (!is(s, "style"))
                continue;
            Style st;
            st.type = attr(s, "type");
            st.basedOn = attr(child(s, "basedOn"), "val");
            st.para = readPara(child(s, "pPr"));
            st.para.run.merge(readRun(child(s, "rPr")));
            const QString name = attr(child(s, "name"), "val").toLower();
            static const QRegularExpression headingRe(QStringLiteral("^(heading|titre)\\s*([1-9])$"));
            const auto m = headingRe.match(name);
            if (m.hasMatch() && !st.para.heading)
                st.para.heading = m.captured(2).toInt();
            st.tableBorders = hasBorders(child(child(s, "tblPr"), "tblBorders"));
            const QString id = attr(s, "styleId");
            m_styles.insert(id, st);
            if (attr(s, "default") == QLatin1String("1") && st.type == QLatin1String("paragraph"))
                m_defaultParaStyle = id;
        }
    }

    void loadNumbering()
    {
        QDomDocument num;
        if (!parseXml(m_zip.read(QStringLiteral("word/numbering.xml")), &num))
            return;
        QHash<QString, QDomElement> abstracts;
        const QDomElement root = num.documentElement();
        for (QDomElement e = root.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            if (is(e, "abstractNum"))
                abstracts.insert(attr(e, "abstractNumId"), e);
        }
        for (QDomElement e = root.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            if (!is(e, "num"))
                continue;
            const int id = attr(e, "numId").toInt();
            const QDomElement abs = abstracts.value(attr(child(e, "abstractNumId"), "val"));
            for (QDomElement lvl = abs.firstChildElement(); !lvl.isNull(); lvl = lvl.nextSiblingElement()) {
                if (!is(lvl, "lvl"))
                    continue;
                const int ilvl = attr(lvl, "ilvl").toInt();
                m_numFormats.insert(QStringLiteral("%1/%2").arg(id).arg(ilvl), attr(child(lvl, "numFmt"), "val"));
            }
        }
    }

    ParaProps styleChain(const QString &id, int depth = 0) const
    {
        if (id.isEmpty() || depth > 20 || !m_styles.contains(id))
            return {};
        const Style &s = m_styles[id];
        ParaProps p = styleChain(s.basedOn, depth + 1);
        p.merge(s.para);
        return p;
    }

    bool styleHasBorders(const QString &id, int depth = 0) const
    {
        if (id.isEmpty() || depth > 20 || !m_styles.contains(id))
            return false;
        return m_styles[id].tableBorders || styleHasBorders(m_styles[id].basedOn, depth + 1);
    }

    static bool hasBorders(const QDomElement &borders)
    {
        if (borders.isNull())
            return false;
        for (QDomElement b = borders.firstChildElement(); !b.isNull(); b = b.nextSiblingElement()) {
            const QString v = attr(b, "val");
            if (!v.isEmpty() && v != QLatin1String("nil") && v != QLatin1String("none"))
                return true;
        }
        return false;
    }

    void readSection(const QDomElement &sect, PageSetup *page)
    {
        const QDomElement size = child(sect, "pgSz");
        bool okW = false, okH = false;
        const double w = attr(size, "w").toDouble(&okW);
        const double h = attr(size, "h").toDouble(&okH);
        if (okW && okH && w > 0 && h > 0)
            page->sizeMm = QSizeF(w / 1440.0 * 25.4, h / 1440.0 * 25.4);
        const QDomElement mar = child(sect, "pgMar");
        auto mm = [&](const char *name, double fallback) {
            bool ok = false;
            const double v = attr(mar, name).toDouble(&ok);
            return ok ? std::max(0.0, v / 1440.0 * 25.4) : fallback;
        };
        if (!mar.isNull())
            page->marginsMm = QMarginsF(mm("left", 25), mm("top", 25), mm("right", 25), mm("bottom", 25));
    }

    // --- Contenu ---
    void blockContent(const QDomElement &parent)
    {
        for (QDomElement e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("p"))
                paragraph(e);
            else if (n == QLatin1String("tbl"))
                table(e);
            else if (n == QLatin1String("sdt"))
                blockContent(child(e, "sdtContent"));
            else if (n == QLatin1String("customXml") || n == QLatin1String("ins") || n == QLatin1String("moveTo"))
                blockContent(e);
        }
    }

    void paragraph(const QDomElement &p)
    {
        const QDomElement pPr = child(p, "pPr");
        const ParaProps own = readPara(pPr);
        QString styleId = attr(child(pPr, "pStyle"), "val");
        if (styleId.isEmpty())
            styleId = m_defaultParaStyle;
        ParaProps props = m_defaults;
        props.merge(styleChain(styleId));
        props.merge(own);
        // Une section qui se termine dans ce paragraphe : saut de page après lui.
        const bool sectionBreak = !child(pPr, "sectPr").isNull();

        QString key;
        QTextListFormat lf;
        if (props.numId && *props.numId > 0) {
            const int level = props.level.value_or(0);
            key = QStringLiteral("%1/%2").arg(*props.numId).arg(level);
            lf.setStyle(listStyle(m_numFormats.value(key), level));
            lf.setIndent(level + 1);
            props.left.reset(); // l'indentation vient de la liste
            props.firstLine.reset();
        }
        m_b.beginParagraph(props, key, lf);
        m_paragraphRun = props.run;
        inlineContent(p, props.run, QString());
        if (sectionBreak)
            m_b.pageBreak();
    }

    void inlineContent(const QDomElement &parent, const RunProps &base, const QString &href)
    {
        for (QDomElement e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("r")) {
                run(e, base, href);
            } else if (n == QLatin1String("hyperlink")) {
                QString target = m_rels.value(attr(e, "id"));
                if (target.isEmpty() && !attr(e, "anchor").isEmpty())
                    target = '#' + attr(e, "anchor");
                inlineContent(e, base, target);
            } else if (n == QLatin1String("fldSimple") || n == QLatin1String("smartTag") || n == QLatin1String("ins")
                       || n == QLatin1String("moveTo") || n == QLatin1String("customXml") || n == QLatin1String("bdo")
                       || n == QLatin1String("dir")) {
                inlineContent(e, base, href);
            } else if (n == QLatin1String("sdt")) {
                inlineContent(child(e, "sdtContent"), base, href);
            } else if (n == QLatin1String("oMath") || n == QLatin1String("oMathPara")) {
                m_b.warn(QObject::tr("Équations non reproduites"));
            }
        }
    }

    void run(const QDomElement &r, const RunProps &base, const QString &href)
    {
        const QDomElement rPr = child(r, "rPr");
        RunProps props = base;
        const QString charStyle = attr(child(rPr, "rStyle"), "val");
        if (!charStyle.isEmpty())
            props.merge(styleChain(charStyle).run);
        props.merge(readRun(rPr));
        QTextCharFormat f = props.format();
        if (!href.isEmpty()) {
            f.setAnchor(true);
            f.setAnchorHref(href);
            if (!props.color)
                f.setForeground(QColor(0x05, 0x63, 0xC1));
            f.setFontUnderline(true);
        }
        for (QDomElement e = r.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("fldChar")) {
                const QString type = attr(e, "fldCharType");
                if (type == QLatin1String("begin"))
                    m_fieldDepth++, m_fieldInstruction = true;
                else if (type == QLatin1String("separate"))
                    m_fieldInstruction = false;
                else if (type == QLatin1String("end"))
                    m_fieldDepth = std::max(0, m_fieldDepth - 1), m_fieldInstruction = false;
                continue;
            }
            if (m_fieldInstruction)
                continue; // code du champ, seul son résultat s'affiche
            if (n == QLatin1String("t")) {
                m_b.text(e.text(), f);
            } else if (n == QLatin1String("tab") || n == QLatin1String("ptab")) {
                m_b.text(QStringLiteral("\t"), f);
            } else if (n == QLatin1String("br") || n == QLatin1String("cr")) {
                if (attr(e, "type") == QLatin1String("page")) {
                    m_b.pageBreak();
                    m_b.beginParagraph(ParaProps{});
                } else {
                    m_b.text(QString(QChar::LineSeparator), f);
                }
            } else if (n == QLatin1String("noBreakHyphen")) {
                m_b.text(QString(QChar(0x2011)), f);
            } else if (n == QLatin1String("softHyphen")) {
                m_b.text(QString(QChar(0x00AD)), f);
            } else if (n == QLatin1String("sym")) {
                bool ok = false;
                uint code = attr(e, "char").toUInt(&ok, 16);
                if (ok) {
                    if (code >= 0xF000)
                        code -= 0xF000; // police Symbol
                    m_b.text(QString(QChar(char16_t(code))), f);
                }
            } else if (n == QLatin1String("drawing")) {
                drawing(e);
            } else if (n == QLatin1String("pict") || n == QLatin1String("object")) {
                picture(e);
            } else if (n == QLatin1String("footnoteReference") || n == QLatin1String("endnoteReference")) {
                m_footnoteSeen = true;
            } else if (n == QLatin1String("AlternateContent")) {
                // Contenu de repli (anciennes versions de Word) : on prend « Fallback ».
                const QDomElement fb = child(e, "Fallback");
                for (QDomElement c = fb.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                    if (is(c, "pict"))
                        picture(c);
                    else if (is(c, "drawing"))
                        drawing(c);
                }
            }
        }
    }

    QImage loadImage(const QString &relId)
    {
        const QString part = m_rels.value(relId);
        if (part.isEmpty())
            return {};
        QImage img;
        if (!img.loadFromData(m_zip.read(part))) {
            m_b.warn(QObject::tr("Certaines images (format %1) n'ont pas pu être reproduites")
                         .arg(QFileInfo(part).suffix().toUpper()));
            return {};
        }
        return img;
    }

    void drawing(const QDomElement &d)
    {
        const QDomElement extent = descendant(d, "extent");
        const QDomElement blip = descendant(d, "blip");
        if (blip.isNull()) {
            if (!descendant(d, "txbxContent").isNull())
                textBox(descendant(d, "txbxContent"));
            else
                m_b.warn(QObject::tr("Formes et graphiques non reproduits"));
            return;
        }
        const QImage img = loadImage(attr(blip, "embed"));
        const double w = attr(extent, "cx").toDouble() / 12700.0; // EMU → points
        const double h = attr(extent, "cy").toDouble() / 12700.0;
        m_b.image(img, w, h);
    }

    void picture(const QDomElement &p)
    {
        const QDomElement data = descendant(p, "imagedata");
        if (data.isNull()) {
            if (!descendant(p, "txbxContent").isNull())
                textBox(descendant(p, "txbxContent"));
            return;
        }
        const QImage img = loadImage(attr(data, "id"));
        double w = 0, h = 0;
        const QDomElement shape = descendant(p, "shape");
        const QString style = attr(shape, "style");
        static const QRegularExpression wRe(QStringLiteral("width:\\s*([0-9.]+)pt")), hRe(QStringLiteral("height:\\s*([0-9.]+)pt"));
        const auto mw = wRe.match(style), mh = hRe.match(style);
        if (mw.hasMatch() && mh.hasMatch()) {
            w = mw.captured(1).toDouble();
            h = mh.captured(1).toDouble();
        }
        m_b.image(img, w, h);
    }

    void textBox(const QDomElement &content)
    {
        // Zone de texte : son contenu est placé à la suite, dans le flux.
        m_b.warn(QObject::tr("Zones de texte placées dans le flux du document"));
        blockContent(content);
    }

    void table(const QDomElement &tbl)
    {
        const QDomElement tblPr = child(tbl, "tblPr");
        QVector<double> widthsPt;
        for (QDomElement g = child(child(tbl, "tblGrid"), "gridCol"); !g.isNull(); g = g.nextSiblingElement())
            if (is(g, "gridCol"))
                widthsPt << attr(g, "w").toDouble() / 20.0;
        QVector<QDomElement> rows;
        for (QDomElement r = tbl.firstChildElement(); !r.isNull(); r = r.nextSiblingElement()) {
            if (is(r, "tr"))
                rows << r;
            else if (is(r, "sdt"))
                for (QDomElement rr = child(r, "sdtContent").firstChildElement(); !rr.isNull(); rr = rr.nextSiblingElement())
                    if (is(rr, "tr"))
                        rows << rr;
        }
        int columns = int(widthsPt.size());
        for (const QDomElement &r : rows) {
            int n = 0;
            for (QDomElement c = r.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
                if (is(c, "tc"))
                    n += std::max(1, attr(child(child(c, "tcPr"), "gridSpan"), "val", QStringLiteral("1")).toInt());
            columns = std::max(columns, n);
        }
        if (rows.isEmpty() || columns == 0)
            return;

        const bool borders = hasBorders(child(tblPr, "tblBorders")) || styleHasBorders(attr(child(tblPr, "tblStyle"), "val"));
        QTextTableFormat tf;
        tf.setCellPadding(3 * kPxPerPt);
        tf.setCellSpacing(0);
        tf.setBorderCollapse(true);
        tf.setBorder(borders ? 0.75 * kPxPerPt : 0);
        tf.setBorderBrush(QColor(0, 0, 0));
        tf.setBorderStyle(borders ? QTextFrameFormat::BorderStyle_Solid : QTextFrameFormat::BorderStyle_None);
        const QString jc = attr(child(tblPr, "jc"), "val");
        if (jc == QLatin1String("center"))
            tf.setAlignment(Qt::AlignHCenter);
        else if (jc == QLatin1String("right") || jc == QLatin1String("end"))
            tf.setAlignment(Qt::AlignRight);
        if (widthsPt.size() == columns) {
            QVector<QTextLength> constraints;
            for (double w : widthsPt)
                constraints << QTextLength(QTextLength::FixedLength, w * kPxPerPt);
            tf.setColumnWidthConstraints(constraints);
        } else {
            tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        }

        QTextTable *table = m_b.cursor().insertTable(int(rows.size()), columns, tf);
        QVector<int> vmergeStart(columns, -1); // ligne de départ d'une fusion verticale par colonne
        for (int r = 0; r < rows.size(); ++r) {
            int col = 0;
            for (QDomElement c = rows[r].firstChildElement(); !c.isNull() && col < columns; c = c.nextSiblingElement()) {
                if (!is(c, "tc"))
                    continue;
                const QDomElement tcPr = child(c, "tcPr");
                const int span = std::clamp(attr(child(tcPr, "gridSpan"), "val", QStringLiteral("1")).toInt(), 1, columns - col);
                const QDomElement vMerge = child(tcPr, "vMerge");
                const bool continues = !vMerge.isNull() && attr(vMerge, "val") != QLatin1String("restart");
                if (span > 1)
                    table->mergeCells(r, col, 1, span);
                QTextTableCell cell = table->cellAt(r, col);
                const QColor shade = hexColor(attr(child(tcPr, "shd"), "fill"));
                if (shade.isValid()) {
                    QTextTableCellFormat cf = cell.format().toTableCellFormat();
                    cf.setBackground(shade);
                    cell.setFormat(cf);
                }
                const QString valign = attr(child(tcPr, "vAlign"), "val");
                if (!valign.isEmpty()) {
                    QTextCharFormat cf = cell.format();
                    cf.setVerticalAlignment(valign == QLatin1String("center") ? QTextCharFormat::AlignMiddle
                                            : valign == QLatin1String("bottom") ? QTextCharFormat::AlignBottom
                                                                                : QTextCharFormat::AlignTop);
                    cell.setFormat(cf);
                }
                if (continues && vmergeStart[col] >= 0) {
                    table->mergeCells(vmergeStart[col], col, r - vmergeStart[col] + 1, span);
                } else {
                    vmergeStart[col] = vMerge.isNull() ? -1 : r;
                    m_b.enterContainer(cell.firstCursorPosition());
                    blockContent(c);
                }
                for (int k = 1; k < span && col + k < columns; ++k)
                    vmergeStart[col + k] = -1;
                col += span;
            }
        }
        m_b.afterTable(table);
    }

    struct Style
    {
        QString type;
        QString basedOn;
        ParaProps para;
        bool tableBorders = false;
    };

    const zip::Reader &m_zip;
    QTextDocument *m_doc;
    Builder m_b;
    QHash<QString, QString> m_rels;
    QHash<QString, Style> m_styles;
    QHash<QString, QString> m_numFormats;
    QString m_defaultParaStyle;
    ParaProps m_defaults;
    RunProps m_paragraphRun;
    int m_fieldDepth = 0;
    bool m_fieldInstruction = false;
    bool m_footnotes = false;
    bool m_footnoteSeen = false;
    QStringList m_warnings;
};

// ===========================================================================
// OpenDocument (.odt)
// ===========================================================================

class OdtReader
{
public:
    OdtReader(const zip::Reader &zip, QTextDocument *doc) : m_zip(zip), m_doc(doc), m_b(doc) {}

    bool read(PageSetup *page, QString *error)
    {
        QDomDocument content;
        if (!parseXml(m_zip.read(QStringLiteral("content.xml")), &content)) {
            *error = QObject::tr("Ce fichier n'est pas un document OpenDocument valide.");
            return false;
        }
        QDomDocument styles;
        if (parseXml(m_zip.read(QStringLiteral("styles.xml")), &styles)) {
            loadStyles(child(styles.documentElement(), "styles"));
            loadStyles(child(styles.documentElement(), "automatic-styles"));
            readPageLayout(child(styles.documentElement(), "automatic-styles"), page);
        }
        loadStyles(child(content.documentElement(), "automatic-styles"));
        QDomDocument meta;
        if (parseXml(m_zip.read(QStringLiteral("meta.xml")), &meta))
            page->title = descendant(meta.documentElement(), "title").text().trimmed();
        m_b.setMaxWidth((page->sizeMm.width() - page->marginsMm.left() - page->marginsMm.right()) * 72.0 / 25.4);

        const ParaProps def = m_defaultPara;
        QFont base(def.run.font.value_or(QStringLiteral("Liberation Serif")));
        base.setPointSizeF(def.run.sizePt.value_or(12.0));
        m_doc->setDefaultFont(base);

        const QDomElement text = child(child(content.documentElement(), "body"), "text");
        blockContent(text, 0);
        return true;
    }

    QStringList warnings() const { return m_b.warnings(); }

private:
    struct Style
    {
        QString parent;
        QString family;
        ParaProps para;
        QHash<int, QString> listLevels; // styles de liste : niveau → « bullet » ou format numérique
    };

    static RunProps readText(const QDomElement &tp)
    {
        RunProps r;
        if (tp.isNull())
            return r;
        const QString weight = qattr(tp, "fo:font-weight");
        if (!weight.isEmpty())
            r.bold = weight == QLatin1String("bold") || weight.toInt() >= 600;
        const QString style = qattr(tp, "fo:font-style");
        if (!style.isEmpty())
            r.italic = style == QLatin1String("italic") || style == QLatin1String("oblique");
        const QString underline = qattr(tp, "style:text-underline-style");
        if (!underline.isEmpty())
            r.underline = underline != QLatin1String("none");
        const QString strike = qattr(tp, "style:text-line-through-style");
        if (!strike.isEmpty())
            r.strike = strike != QLatin1String("none");
        if (auto size = odfLength(qattr(tp, "fo:font-size")))
            r.sizePt = size;
        const QColor color = hexColor(qattr(tp, "fo:color"));
        if (color.isValid())
            r.color = color;
        const QColor bg = hexColor(qattr(tp, "fo:background-color"));
        if (bg.isValid())
            r.background = bg;
        QString font = qattr(tp, "style:font-name");
        if (font.isEmpty())
            font = qattr(tp, "fo:font-family");
        if (!font.isEmpty())
            r.font = font.remove('\'');
        const QString pos = qattr(tp, "style:text-position");
        if (pos.startsWith(QLatin1String("super")) || pos.startsWith(QLatin1String("33%")))
            r.vertical = 1;
        else if (pos.startsWith(QLatin1String("sub")) || pos.startsWith(QLatin1String("-33%")))
            r.vertical = -1;
        const QString variant = qattr(tp, "fo:font-variant");
        if (variant == QLatin1String("small-caps"))
            r.smallCaps = true;
        if (qattr(tp, "fo:text-transform") == QLatin1String("uppercase"))
            r.caps = true;
        return r;
    }

    static ParaProps readParagraph(const QDomElement &pp)
    {
        ParaProps p;
        if (pp.isNull())
            return p;
        const QString align = qattr(pp, "fo:text-align");
        if (align == QLatin1String("center"))
            p.align = Qt::AlignHCenter;
        else if (align == QLatin1String("end") || align == QLatin1String("right"))
            p.align = Qt::AlignRight | Qt::AlignAbsolute;
        else if (align == QLatin1String("justify"))
            p.align = Qt::AlignJustify;
        else if (!align.isEmpty())
            p.align = Qt::AlignLeft | Qt::AlignAbsolute;
        if (auto v = odfLength(qattr(pp, "fo:margin-top"))) p.before = v;
        if (auto v = odfLength(qattr(pp, "fo:margin-bottom"))) p.after = v;
        if (auto v = odfLength(qattr(pp, "fo:margin-left"))) p.left = v;
        if (auto v = odfLength(qattr(pp, "fo:margin-right"))) p.right = v;
        if (auto v = odfLength(qattr(pp, "fo:text-indent"))) p.firstLine = v;
        const QString line = qattr(pp, "fo:line-height");
        if (line.endsWith('%'))
            p.lineFactor = line.chopped(1).toDouble() / 100.0;
        else if (auto v = odfLength(line))
            p.lineExact = v;
        if (qattr(pp, "fo:break-before") == QLatin1String("page"))
            p.pageBreakBefore = true;
        const QColor bg = hexColor(qattr(pp, "fo:background-color"));
        if (bg.isValid())
            p.background = bg;
        return p;
    }

    void loadStyles(const QDomElement &container)
    {
        for (QDomElement s = container.firstChildElement(); !s.isNull(); s = s.nextSiblingElement()) {
            if (is(s, "default-style") && qattr(s, "style:family") == QLatin1String("paragraph")) {
                m_defaultPara = readParagraph(child(s, "paragraph-properties"));
                m_defaultPara.run = readText(child(s, "text-properties"));
                continue;
            }
            if (is(s, "list-style")) {
                Style st;
                st.family = QStringLiteral("list");
                for (QDomElement l = s.firstChildElement(); !l.isNull(); l = l.nextSiblingElement()) {
                    const int level = qattr(l, "text:level", QStringLiteral("1")).toInt() - 1;
                    if (is(l, "list-level-style-number"))
                        st.listLevels.insert(level, qattr(l, "style:num-format", QStringLiteral("1")));
                    else
                        st.listLevels.insert(level, QStringLiteral("bullet"));
                }
                m_styles.insert(qattr(s, "style:name"), st);
                continue;
            }
            if (!is(s, "style"))
                continue;
            Style st;
            st.family = qattr(s, "style:family");
            st.parent = qattr(s, "style:parent-style-name");
            st.para = readParagraph(child(s, "paragraph-properties"));
            st.para.run = readText(child(s, "text-properties"));
            if (st.family == QLatin1String("table-cell")) {
                const QColor c = hexColor(qattr(child(s, "table-cell-properties"), "fo:background-color"));
                if (c.isValid())
                    st.para.background = c;
            }
            const QString border = qattr(child(s, "table-cell-properties"), "fo:border");
            if (!border.isEmpty() && border != QLatin1String("none"))
                m_borderedCells.insert(qattr(s, "style:name"));
            const QString name = qattr(s, "style:name");
            static const QRegularExpression headingRe(QStringLiteral("^Heading[ _]([1-9])$"));
            const auto m = headingRe.match(name);
            if (m.hasMatch())
                st.para.heading = m.captured(1).toInt();
            m_styles.insert(name, st);
        }
    }

    void readPageLayout(const QDomElement &autoStyles, PageSetup *page)
    {
        for (QDomElement s = autoStyles.firstChildElement(); !s.isNull(); s = s.nextSiblingElement()) {
            if (!is(s, "page-layout"))
                continue;
            const QDomElement p = child(s, "page-layout-properties");
            const auto w = odfLength(qattr(p, "fo:page-width"));
            const auto h = odfLength(qattr(p, "fo:page-height"));
            if (w && h && *w > 0 && *h > 0)
                page->sizeMm = QSizeF(*w * 25.4 / 72.0, *h * 25.4 / 72.0);
            auto mm = [&](const char *name, double fallback) {
                const auto v = odfLength(qattr(p, name));
                return v ? *v * 25.4 / 72.0 : fallback;
            };
            page->marginsMm = QMarginsF(mm("fo:margin-left", 20), mm("fo:margin-top", 20), mm("fo:margin-right", 20),
                                        mm("fo:margin-bottom", 20));
            return; // première mise en page = page standard
        }
    }

    ParaProps chain(const QString &name, int depth = 0) const
    {
        if (name.isEmpty() || depth > 20 || !m_styles.contains(name))
            return {};
        const Style &s = m_styles[name];
        ParaProps p = chain(s.parent, depth + 1);
        p.merge(s.para);
        return p;
    }

    void blockContent(const QDomElement &parent, int listLevel, const QString &listStyleName = {})
    {
        for (QDomElement e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const QString n = localName(e.tagName());
            if (n == QLatin1String("p") || n == QLatin1String("h"))
                paragraph(e, n == QLatin1String("h"));
            else if (n == QLatin1String("list"))
                list(e, listLevel, qattr(e, "text:style-name", listStyleName));
            else if (n == QLatin1String("table"))
                table(e);
            else if (n == QLatin1String("section") || n == QLatin1String("index-body")
                     || n == QLatin1String("table-of-content") || n == QLatin1String("illustration-index"))
                blockContent(e, listLevel, listStyleName);
            else if (n == QLatin1String("soft-page-break") || n == QLatin1String("sequence-decls")
                     || n == QLatin1String("tracked-changes"))
                continue;
        }
    }

    void list(const QDomElement &l, int level, const QString &styleName)
    {
        const QString kind = m_styles.value(styleName).listLevels.value(level, QStringLiteral("bullet"));
        QTextListFormat lf;
        lf.setStyle(listStyle(kind == QLatin1String("bullet") ? QString() : kind, level));
        lf.setIndent(level + 1);
        const QString key = QStringLiteral("%1/%2/%3").arg(styleName).arg(level).arg(++m_listCounter);
        for (QDomElement item = l.firstChildElement(); !item.isNull(); item = item.nextSiblingElement()) {
            if (!is(item, "list-item") && !is(item, "list-header"))
                continue;
            for (QDomElement c = item.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                if (is(c, "p") || is(c, "h"))
                    paragraph(c, is(c, "h"), key, lf);
                else if (is(c, "list"))
                    list(c, level + 1, qattr(c, "text:style-name", styleName));
                else if (is(c, "table"))
                    table(c);
            }
        }
    }

    void paragraph(const QDomElement &p, bool heading, const QString &listKey = {}, const QTextListFormat &lf = {})
    {
        ParaProps props = m_defaultPara;
        props.merge(chain(qattr(p, "text:style-name")));
        if (heading && !props.heading)
            props.heading = qattr(p, "text:outline-level", QStringLiteral("1")).toInt();
        if (!listKey.isEmpty()) {
            props.left.reset();
            props.firstLine.reset();
        }
        m_b.beginParagraph(props, listKey, lf);
        inlineContent(p, props.run, QString());
    }

    void inlineContent(const QDomNode &parent, const RunProps &base, const QString &href)
    {
        const QTextCharFormat baseFormat = [&] {
            QTextCharFormat f = base.format();
            if (!href.isEmpty()) {
                f.setAnchor(true);
                f.setAnchorHref(href);
                f.setForeground(QColor(0x05, 0x63, 0xC1));
                f.setFontUnderline(true);
            }
            return f;
        }();
        for (QDomNode node = parent.firstChild(); !node.isNull(); node = node.nextSibling()) {
            if (node.isText()) {
                // Les espaces multiples sont compactés en OpenDocument (text:s pour les garder).
                QString t = node.toText().data();
                static const QRegularExpression ws(QStringLiteral("[\\s]+"));
                t.replace(ws, QStringLiteral(" "));
                m_b.text(t, baseFormat);
                continue;
            }
            const QDomElement e = node.toElement();
            if (e.isNull())
                continue;
            const QString n = localName(e.tagName());
            if (n == QLatin1String("span")) {
                RunProps r = base;
                r.merge(chain(qattr(e, "text:style-name")).run);
                inlineContent(e, r, href);
            } else if (n == QLatin1String("a")) {
                inlineContent(e, base, attr(e, "href"));
            } else if (n == QLatin1String("s")) {
                m_b.text(QString(qMax(1, qattr(e, "text:c", QStringLiteral("1")).toInt()), ' '), baseFormat);
            } else if (n == QLatin1String("tab")) {
                m_b.text(QStringLiteral("\t"), baseFormat);
            } else if (n == QLatin1String("line-break")) {
                m_b.text(QString(QChar::LineSeparator), baseFormat);
            } else if (n == QLatin1String("frame")) {
                frame(e);
            } else if (n == QLatin1String("note")) {
                m_b.warn(QObject::tr("Notes de bas de page non reproduites"));
            } else if (n == QLatin1String("page-number")) {
                m_b.text(e.text(), baseFormat);
            } else if (n == QLatin1String("bookmark") || n == QLatin1String("bookmark-start")
                       || n == QLatin1String("bookmark-end") || n == QLatin1String("soft-page-break")
                       || n == QLatin1String("annotation")) {
                continue;
            } else {
                inlineContent(e, base, href); // champs (date, titre…) : leur texte affiché
            }
        }
    }

    void frame(const QDomElement &f)
    {
        const QDomElement img = child(f, "image");
        if (img.isNull()) {
            const QDomElement box = child(f, "text-box");
            if (!box.isNull()) {
                m_b.warn(QObject::tr("Zones de texte placées dans le flux du document"));
                blockContent(box, 0);
            }
            return;
        }
        QImage image;
        if (!image.loadFromData(m_zip.read(attr(img, "href")))) {
            m_b.warn(QObject::tr("Certaines images n'ont pas pu être reproduites"));
            return;
        }
        const double w = odfLength(qattr(f, "svg:width")).value_or(0);
        const double h = odfLength(qattr(f, "svg:height")).value_or(0);
        m_b.image(image, w, h);
    }

    void table(const QDomElement &t)
    {
        QVector<QDomElement> rows;
        std::function<void(const QDomElement &)> collect = [&](const QDomElement &parent) {
            for (QDomElement r = parent.firstChildElement(); !r.isNull(); r = r.nextSiblingElement()) {
                if (is(r, "table-row"))
                    rows << r;
                else if (is(r, "table-header-rows") || is(r, "table-rows") || is(r, "table-row-group"))
                    collect(r);
            }
        };
        collect(t);
        int columns = 0;
        bool bordered = false;
        for (const QDomElement &r : rows) {
            int n = 0;
            for (QDomElement c = r.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
                if (is(c, "table-cell") || is(c, "covered-table-cell"))
                    n += std::max(1, qattr(c, "table:number-columns-repeated", QStringLiteral("1")).toInt());
                if (m_borderedCells.contains(qattr(c, "table:style-name")))
                    bordered = true;
            }
            columns = std::max(columns, n);
        }
        if (rows.isEmpty() || columns == 0)
            return;
        columns = std::min(columns, 64);
        QTextTableFormat tf;
        tf.setCellPadding(3 * kPxPerPt);
        tf.setCellSpacing(0);
        tf.setBorderCollapse(true);
        tf.setBorder(bordered ? 0.75 * kPxPerPt : 0);
        tf.setBorderStyle(bordered ? QTextFrameFormat::BorderStyle_Solid : QTextFrameFormat::BorderStyle_None);
        tf.setBorderBrush(QColor(0, 0, 0));
        tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        QTextTable *table = m_b.cursor().insertTable(int(rows.size()), columns, tf);
        for (int r = 0; r < rows.size(); ++r) {
            int col = 0;
            for (QDomElement c = rows[r].firstChildElement(); !c.isNull() && col < columns; c = c.nextSiblingElement()) {
                if (is(c, "covered-table-cell")) {
                    col += std::max(1, qattr(c, "table:number-columns-repeated", QStringLiteral("1")).toInt());
                    continue;
                }
                if (!is(c, "table-cell"))
                    continue;
                const int repeat = std::max(1, qattr(c, "table:number-columns-repeated", QStringLiteral("1")).toInt());
                for (int k = 0; k < repeat && col < columns; ++k) {
                    const int cs = std::clamp(qattr(c, "table:number-columns-spanned", QStringLiteral("1")).toInt(), 1, columns - col);
                    const int rs = std::clamp(qattr(c, "table:number-rows-spanned", QStringLiteral("1")).toInt(), 1,
                                              int(rows.size()) - r);
                    if (cs > 1 || rs > 1)
                        table->mergeCells(r, col, rs, cs);
                    QTextTableCell cell = table->cellAt(r, col);
                    const ParaProps cellStyle = chain(qattr(c, "table:style-name"));
                    if (cellStyle.background) {
                        QTextTableCellFormat cf = cell.format().toTableCellFormat();
                        cf.setBackground(*cellStyle.background);
                        cell.setFormat(cf);
                    }
                    m_b.enterContainer(cell.firstCursorPosition());
                    blockContent(c, 0);
                    col += cs;
                }
            }
        }
        m_b.afterTable(table);
    }

    const zip::Reader &m_zip;
    QTextDocument *m_doc;
    Builder m_b;
    QHash<QString, Style> m_styles;
    QSet<QString> m_borderedCells;
    ParaProps m_defaultPara;
    int m_listCounter = 0;
};

} // namespace

// ===========================================================================
// API
// ===========================================================================

QStringList builtinExtensions()
{
    return {QStringLiteral("docx"), QStringLiteral("docm"), QStringLiteral("dotx"), QStringLiteral("odt"),
            QStringLiteral("ott"),  QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("markdown"),
            QStringLiteral("html"), QStringLiteral("htm")};
}

bool isBuiltinSupported(const QString &path)
{
    return builtinExtensions().contains(QFileInfo(path).suffix().toLower());
}

bool importDocx(const QByteArray &zipData, QTextDocument *doc, PageSetup *page, QString *error, QStringList *warnings)
{
    zip::Reader zip;
    if (!zip.setData(zipData)) {
        *error = QObject::tr("Fichier Word illisible ou abîmé.");
        return false;
    }
    DocxReader reader(zip, doc);
    if (!reader.read(page, error))
        return false;
    if (warnings)
        *warnings = reader.warnings();
    return true;
}

bool importOdt(const QByteArray &zipData, QTextDocument *doc, PageSetup *page, QString *error, QStringList *warnings)
{
    zip::Reader zip;
    if (!zip.setData(zipData)) {
        *error = QObject::tr("Fichier OpenDocument illisible ou abîmé.");
        return false;
    }
    OdtReader reader(zip, doc);
    if (!reader.read(page, error))
        return false;
    if (warnings)
        *warnings = reader.warnings();
    return true;
}

bool importDocument(const QString &path, QTextDocument *doc, PageSetup *page, QString *error, QStringList *warnings)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Impossible d'ouvrir %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const QByteArray data = f.readAll();
    const QString ext = QFileInfo(path).suffix().toLower();
    page->title = QFileInfo(path).completeBaseName();
    if (ext == QLatin1String("docx") || ext == QLatin1String("docm") || ext == QLatin1String("dotx"))
        return importDocx(data, doc, page, error, warnings);
    if (ext == QLatin1String("odt") || ext == QLatin1String("ott"))
        return importOdt(data, doc, page, error, warnings);
    QFont base(QStringLiteral("Calibri"));
    base.setPointSizeF(11);
    doc->setDefaultFont(base);
    const QString text = QString::fromUtf8(data);
    if (ext == QLatin1String("md") || ext == QLatin1String("markdown"))
        doc->setMarkdown(text);
    else if (ext == QLatin1String("html") || ext == QLatin1String("htm"))
        doc->setHtml(text);
    else if (ext == QLatin1String("txt"))
        doc->setPlainText(text);
    else {
        *error = QObject::tr("Le format .%1 demande LibreOffice ou Microsoft Word.").arg(ext);
        return false;
    }
    return true;
}

int writePdf(QTextDocument *doc, const PageSetup &page, const QString &output, QString *error)
{
    QPdfWriter writer(output);
    writer.setResolution(kLayoutDpi);
    writer.setCreator(QStringLiteral("Multitonic"));
    if (!page.title.isEmpty())
        writer.setTitle(page.title);
    const QPageSize size(page.sizeMm, QPageSize::Millimeter);
    const bool landscape = page.sizeMm.width() > page.sizeMm.height();
    QPageLayout layout(size, QPageLayout::Portrait, page.marginsMm, QPageLayout::Millimeter);
    if (landscape)
        layout = QPageLayout(QPageSize(QSizeF(page.sizeMm.height(), page.sizeMm.width()), QPageSize::Millimeter),
                             QPageLayout::Landscape, page.marginsMm, QPageLayout::Millimeter);
    if (!writer.setPageLayout(layout)) {
        *error = QObject::tr("Format de page non pris en charge.");
        return 0;
    }
    const QRectF body = writer.pageLayout().paintRectPixels(kLayoutDpi);
    doc->documentLayout()->setPaintDevice(&writer);
    doc->setDocumentMargin(0);
    doc->setPageSize(body.size());
    const int pages = doc->pageCount();
    QPainter painter;
    if (!painter.begin(&writer)) {
        *error = QObject::tr("Impossible d'écrire le PDF (fichier ouvert ailleurs ?).");
        return 0;
    }
    for (int i = 0; i < pages; ++i) {
        if (i > 0)
            writer.newPage();
        painter.save();
        // Mode standard : l'origine du peintre est déjà au coin de la zone imprimable.
        painter.translate(0, -i * body.height());
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.clip = QRectF(0, i * body.height(), body.width(), body.height());
        ctx.palette.setColor(QPalette::Text, Qt::black);
        painter.setClipRect(ctx.clip);
        doc->documentLayout()->draw(&painter, ctx);
        painter.restore();
    }
    painter.end();
    return pages;
}

bool convertBuiltin(const QString &input, const QString &output, QString *error, QStringList *warnings, int *pages)
{
    QTextDocument doc;
    PageSetup page;
    if (!importDocument(input, &doc, &page, error, warnings))
        return false;
    const int n = writePdf(&doc, page, output, error);
    if (pages)
        *pages = n;
    return n > 0;
}

} // namespace mt::docs
