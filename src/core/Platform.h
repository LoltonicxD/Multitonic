#pragma once

#include <QString>

class QAbstractScrollArea;

// Différences entre l'ordinateur (Windows, Linux, macOS) et le téléphone (Android).
// Sur Android, les programmes externes (FFmpeg, yt-dlp, LibreOffice…) n'existent pas :
// seuls les outils qui s'en passent sont proposés, les autres affichent un message clair.
namespace mt::platform {

// Vrai sur Android. Sur ordinateur, la variable d'environnement MULTITONIC_MOBILE=1
// force l'interface mobile (pour la tester sans téléphone).
bool isMobile();

// Vrai quand l'application peut lancer des programmes externes (QProcess).
bool canRunExternalTools();

// Facteur appliqué aux tailles de texte (Qt compte 1 pt = 1 dp sur Android).
double fontScale();

// Défilement au doigt (avec inertie) d'une zone défilante, sur téléphone seulement.
void enableTouchScrolling(QAbstractScrollArea *area);

// Texte affiché à la place d'un outil qui demande un ordinateur.
QString desktopOnlyMessage();

} // namespace mt::platform
