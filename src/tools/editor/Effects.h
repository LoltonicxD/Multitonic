#pragma once

#include "tools/editor/EditProject.h"

#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

namespace mt::editor {

struct EffectKind
{
    QString id;
    QString label;
    QString category;
    QString description;
    bool hasAmount = true;      // intensité réglable
    double defaultAmount = 50;
    bool exportOnly = false;    // visible seulement dans le fichier exporté (stabilisation)
    bool animated = false;      // dépend du temps (à recalculer à chaque image)
};

const QVector<EffectKind> &effectKinds();
const EffectKind *effectKind(const QString &id);
QString effectLabel(const QString &id);
QStringList effectCategories();

// Chaque effet existe en deux versions : des filtres FFmpeg pour l'export, et le même calcul
// en C++ pour l'aperçu en direct. Les réglages sont relatifs à la taille de l'image,
// pour que l'aperçu (360p) ressemble au fichier final (1080p ou 4K).
namespace effects {

struct Context
{
    QSize frame{1920, 1080};
    double clipLength = 5; // durée du clip sur la timeline (s)
    double fps = 30;
};

// Complète la chaîne de filtres d'un clip. « chain » est la chaîne en cours (sans étiquette de sortie).
// Les effets à plusieurs branches (lueur, symétrie) ferment la chaîne, l'ajoutent à « chains » et en
// commencent une nouvelle ; « prefix » rend leurs étiquettes uniques.
void appendFilters(QString &chain, QStringList &chains, const QVector<ClipEffect> &list, const Context &ctx,
                   const QString &prefix);

// Filtres d'un seul effet, pour les tests (chaîne linéaire, ou vide pour un effet à branches).
QString linearFilter(const ClipEffect &effect, const Context &ctx);

// Applique les effets à une image d'aperçu (RGBX8888), « t » = temps écoulé depuis le début du clip.
void apply(QImage &image, const QVector<ClipEffect> &list, double t, const Context &ctx);
void applyOne(QImage &image, const ClipEffect &effect, double t, const Context &ctx);

bool isAnimated(const QVector<ClipEffect> &list);

} // namespace effects

} // namespace mt::editor
