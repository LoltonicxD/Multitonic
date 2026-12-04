#pragma once

#include <QString>
#include <QVector>

// Polices intégrées à l'application (Google Fonts, licences OFL / Apache, voir resources/fonts/LICENSES.txt).
// Elles sont chargées au premier besoin, pour l'interface comme pour le rendu des textes à l'export.
namespace mt::editor::fonts {

struct FontChoice
{
    QString family;
    QString category; // « Titres », « Manuscrites », « Fantaisie »…
};

// Charge les polices intégrées (une seule fois). Nécessite une QGuiApplication.
void ensureLoaded();
// Polices intégrées, dans l'ordre d'affichage.
const QVector<FontChoice> &bundled();
bool isBundled(const QString &family);

} // namespace mt::editor::fonts
