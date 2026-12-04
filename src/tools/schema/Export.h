#pragma once

#include <QImage>
#include <QString>

namespace mt::schema {

class Scene;

enum class ExportFormat { Png, Svg, Pdf };

struct ExportOptions
{
    bool light = true;        // fond blanc, prêt à imprimer
    double scale = 2.0;       // PNG : pixels par unité de scène
    double margin = 40;       // marge autour du dessin
};

ExportFormat exportFormatForPath(const QString &path);
QImage renderImage(Scene *scene, const ExportOptions &o = {});
bool exportTo(Scene *scene, const QString &path, const ExportOptions &o = {}, QString *error = nullptr);

} // namespace mt::schema
