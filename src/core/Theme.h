#pragma once

#include <QColor>
#include <QString>
#include <QVector>

class QApplication;

// Identité visuelle de Multitonic. Les couleurs ci-dessous sont celles du thème
// actif : elles changent quand l'utilisateur personnalise l'apparence.
namespace mt::theme {

inline QColor background{0x0E, 0x10, 0x17};
inline QColor sidebar{0x12, 0x14, 0x1D};
inline QColor surface{0x17, 0x1A, 0x24};
inline QColor surfaceRaised{0x1E, 0x22, 0x2F};
inline QColor border{0x2A, 0x2F, 0x3E};
inline QColor text{0xE8, 0xEA, 0xF2};
inline QColor textMuted{0x8B, 0x91, 0xA6};
inline QColor accent{0x8B, 0x5C, 0xF6};      // couleur principale
inline QColor accentAlt{0x22, 0xD3, 0xEE};   // seconde couleur du dégradé
inline QColor onAccent{0xFF, 0xFF, 0xFF};    // texte/icône sur un élément actif
inline QColor success{0x34, 0xD3, 0x99};
inline QColor warning{0xFB, 0xBF, 0x24};
inline QColor danger{0xF8, 0x71, 0x71};

enum class Mode { Dark, Light, System };
enum class TextSize { Small, Normal, Large };

struct AccentPreset
{
    QString id;
    QString label;
    QColor primary;
    QColor secondary;
};
QVector<AccentPreset> accentPresets();

struct Appearance
{
    Mode mode = Mode::Dark;
    QString accent = QStringLiteral("violet");
    TextSize textSize = TextSize::Normal;
    bool compact = false;      // marges réduites
    bool animations = true;    // effets de survol

    static Appearance load();
    void save() const;
    bool operator==(const Appearance &o) const;
    bool operator!=(const Appearance &o) const { return !(*this == o); }
};

const Appearance &current();
bool isDark();
// Applique l'apparence à toute l'application (palette, feuille de style, police).
void apply(QApplication &app, const Appearance &appearance = Appearance::load());
// Feuille de style générée (exposée pour les tests).
QString styleSheet(const Appearance &appearance);
// Couleur en "r,g,b" pour les rgba() des feuilles de style.
QString rgb(const QColor &c);

} // namespace mt::theme
