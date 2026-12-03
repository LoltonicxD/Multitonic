#pragma once

#include <QColor>

class QApplication;

// Identité visuelle de Multitonic : thème sombre, dégradé violet → cyan.
namespace mt::theme {

inline const QColor background{0x0E, 0x10, 0x17};
inline const QColor sidebar{0x12, 0x14, 0x1D};
inline const QColor surface{0x17, 0x1A, 0x24};
inline const QColor surfaceRaised{0x1E, 0x22, 0x2F};
inline const QColor border{0x2A, 0x2F, 0x3E};
inline const QColor text{0xE8, 0xEA, 0xF2};
inline const QColor textMuted{0x8B, 0x91, 0xA6};
inline const QColor accent{0x8B, 0x5C, 0xF6};      // violet
inline const QColor accentAlt{0x22, 0xD3, 0xEE};   // cyan
inline const QColor success{0x34, 0xD3, 0x99};
inline const QColor warning{0xFB, 0xBF, 0x24};
inline const QColor danger{0xF8, 0x71, 0x71};

void apply(QApplication &app);

} // namespace mt::theme
