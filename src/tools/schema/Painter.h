#pragma once

#include "tools/schema/Document.h"

#include <QColor>
#include <QPixmap>
#include <QSet>

class QPainter;

// Dessin des appareils, projecteurs, structures, câbles et annotations. Le même code sert au
// canevas, aux exports (PNG, SVG, PDF) et aux vignettes de la bibliothèque.
namespace mt::schema {

struct Style
{
    bool dark = true;
    QColor canvas;
    QColor gridMinor;
    QColor gridMajor;
    QColor deviceFill;
    QColor deviceFillAlt;    // rangées alternées
    QColor deviceBorder;
    QColor text;
    QColor textMuted;
    QColor selection;
    QColor fixtureBody;
    QColor fixtureLine;
    QColor structure;
    QColor stageFill;
    QColor paper;            // fond de la légende et du cartouche
    bool showAddresses = true;
    bool showGels = true;
    bool showCableLabels = true;

    static Style darkStyle();
    static Style lightStyle();
};

// Options d'affichage d'un appareil (ports survolés, câblés, compatibles avec un câble en cours).
struct DeviceState
{
    bool selected = false;
    QString hoverPort;
    QSet<QString> usedPorts;
    QSet<QString> candidatePorts;   // ports où le câble en cours peut se brancher
    bool connecting = false;
};

void drawDevice(QPainter &p, const Element &e, const Style &s, const DeviceState &state);
// Projecteur ou structure, dessiné autour de l'origine (le centre de l'élément).
void drawFixture(QPainter &p, const Element &e, const Style &s, bool selected);
void drawStructure(QPainter &p, const Element &e, const Style &s, bool selected);
// Symbole seul, dans un rectangle (vignettes, légende).
void drawSymbol(QPainter &p, Symbol symbol, const QRectF &r, const QColor &body, const QColor &line,
                const QColor &lens);
void drawCable(QPainter &p, const QPainterPath &path, const QColor &color, Qt::PenStyle style, bool selected,
               bool hovered, const QString &label, const Style &s, bool arrow, double width = 2.2);

QSizeF noteSize(const Note &n, const Document &doc);
void drawNote(QPainter &p, const Note &n, const Document &doc, const Style &s, bool selected);

QPixmap templatePreview(const Template &t, int size, const Style &s);

} // namespace mt::schema
