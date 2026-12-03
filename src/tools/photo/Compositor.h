#pragma once

#include "tools/photo/Document.h"

#include <QHash>

// Fusion des calques : modes de fusion, opacités, masques, écrêtage, groupes,
// calques de réglage et styles. Garde en cache les rendus coûteux (texte, effets).
namespace mt::photo {

// Mélange séparable d'une composante (fond cb, source cs, 0..1).
float blendChannel(BlendMode mode, float cb, float cs);
// Mélange d'une couleur complète (gère aussi les modes non séparables).
void blendColor(BlendMode mode, const float cb[3], const float cs[3], float out[3]);

class Compositor
{
public:
    // Image fusionnée (ARGB32 prémultiplié) de la zone « roi » (tout le canevas si vide).
    QImage render(const Document &doc, const QRect &roi = {});
    // Contenu d'un calque avec ses effets (taille du canevas), mis en cache.
    QImage styledContent(const Layer &layer, const QSize &canvas);
    // Contenu brut (sans effets), mis en cache.
    QImage content(const Layer &layer, const QSize &canvas);
    void clear();

private:
    struct Entry
    {
        QString key;
        QImage image;
    };
    QHash<QString, Entry> m_content, m_styled;
};

// Rendu ponctuel sans cache (tests, export).
QImage flattenDocument(const Document &doc);

} // namespace mt::photo
