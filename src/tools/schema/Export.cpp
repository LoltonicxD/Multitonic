#include "tools/schema/Export.h"

#include "tools/schema/Scene.h"

#include <QFileInfo>
#include <QObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>

namespace mt::schema {

namespace {

// Prépare la scène pour un rendu : style clair ou sombre, sans grille ni sélection.
class RenderGuard
{
public:
    RenderGuard(Scene *scene, bool light) : m_scene(scene), m_style(scene->style())
    {
        m_selection = scene->selectedElements() + scene->selectedCables() + scene->selectedNotes();
        scene->clearSelection();
        Style s = light ? Style::lightStyle() : Style::darkStyle();
        s.showAddresses = m_style.showAddresses;
        s.showGels = m_style.showGels;
        s.showCableLabels = m_style.showCableLabels;
        scene->setStyle(s);
        scene->setExporting(true);
    }
    ~RenderGuard()
    {
        m_scene->setExporting(false);
        m_scene->setStyle(m_style);
        m_scene->selectUids(m_selection);
    }

private:
    Scene *m_scene;
    Style m_style;
    QStringList m_selection;
};

QRectF sourceRect(Scene *scene, double margin)
{
    QRectF r = scene->contentRect();
    if (!r.isValid() || r.isEmpty())
        r = QRectF(0, 0, 400, 300);
    return r.adjusted(-margin, -margin, margin, margin);
}

} // namespace

ExportFormat exportFormatForPath(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("svg"))
        return ExportFormat::Svg;
    if (ext == QLatin1String("pdf"))
        return ExportFormat::Pdf;
    return ExportFormat::Png;
}

QImage renderImage(Scene *scene, const ExportOptions &o)
{
    RenderGuard guard(scene, o.light);
    const QRectF src = sourceRect(scene, o.margin);
    const QSize size = (src.size() * o.scale).toSize().boundedTo(QSize(16000, 16000));
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(scene->style().canvas);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    scene->render(&p, QRectF(QPointF(0, 0), size), src, Qt::KeepAspectRatio);
    p.end();
    return img;
}

bool exportTo(Scene *scene, const QString &path, const ExportOptions &o, QString *error)
{
    const ExportFormat fmt = exportFormatForPath(path);
    if (fmt == ExportFormat::Png) {
        const QImage img = renderImage(scene, o);
        if (!img.save(path, "PNG")) {
            if (error)
                *error = QObject::tr("Impossible d'écrire %1.").arg(path);
            return false;
        }
        return true;
    }

    RenderGuard guard(scene, o.light);
    const QRectF src = sourceRect(scene, o.margin);
    if (fmt == ExportFormat::Svg) {
        QSvgGenerator gen;
        gen.setFileName(path);
        gen.setSize(src.size().toSize());
        gen.setViewBox(QRectF(QPointF(0, 0), src.size()));
        gen.setTitle(scene->doc().title);
        gen.setDescription(QObject::tr("Schéma réalisé avec Multitonic"));
        QPainter p;
        if (!p.begin(&gen)) {
            if (error)
                *error = QObject::tr("Impossible d'écrire %1.").arg(path);
            return false;
        }
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        scene->render(&p, QRectF(QPointF(0, 0), src.size()), src, Qt::KeepAspectRatio);
        p.end();
        return QFileInfo::exists(path);
    }

    // PDF : une page A3 dans l'orientation du dessin, le schéma centré.
    QPdfWriter pdf(path);
    pdf.setTitle(scene->doc().title);
    pdf.setCreator(QStringLiteral("Multitonic"));
    pdf.setResolution(300);
    const bool landscape = src.width() >= src.height();
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::A3),
                                  landscape ? QPageLayout::Landscape : QPageLayout::Portrait,
                                  QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter));
    QPainter p;
    if (!p.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Impossible d'écrire %1.").arg(path);
        return false;
    }
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    const QRect page = pdf.pageLayout().paintRectPixels(pdf.resolution());
    const QRectF target(QPointF(0, 0), QSizeF(page.size()));
    p.fillRect(target, scene->style().canvas);
    scene->render(&p, target, src, Qt::KeepAspectRatio);
    p.end();
    return true;
}

} // namespace mt::schema
