#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

// Icônes vectorielles (SVG) recolorées à la volée pour suivre le thème.
namespace mt::icons {

QPixmap pixmap(const QString &name, const QColor &color, int size, bool filled = false);
QIcon icon(const QString &name, const QColor &color = QColor(0xE8, 0xEA, 0xF2), bool filled = false);
// Icône à deux états (bouton cochable) : couleur normale / couleur active.
QIcon stateful(const QString &name, const QColor &off, const QColor &on);
QPixmap logo(int size);

} // namespace mt::icons
