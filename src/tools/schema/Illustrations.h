#pragma once

#include "tools/schema/Library.h"

#include <QByteArray>
#include <QImage>
#include <QRectF>

class QPainter;

// Illustrations des appareils de régie (vue de face ou de trois quarts), dessinées en vectoriel
// d'après l'aspect réel de chaque famille de matériel : caméra d'épaule, tourelle PTZ, châssis en
// rack, pupitre de mélangeur, console son à faders… Elles remplacent le boîtier à ports quand le
// schéma est en vue « photos ». L'utilisateur peut aussi y mettre sa propre photo.
namespace mt::schema {

enum class Look {
    StudioCamera, Prompter, PtzCamera, PtzController, Rcp, ReplayRemote,
    Rack, SwitcherPanel, CompactSwitcher, Computer, Monitor, Waveform, FieldMonitor,
    AnalogMixer, DigitalConsole, Microphone, Speakers, Antenna, TallyLight,
    SmallBox, Nas, ButtonPad, Backpack, SatDish, LightingConsole, PowerCabinet,
};

// Façade d'un appareil en rack.
enum class Front { Leds, Bnc, Jacks, Xlr, Rj45, Drives, Screen, Cards, Breakers, Buttons, Recorder, Wireless };

struct Illustration
{
    Look look = Look::Rack;
    int units = 1;          // hauteur en U (racks)
    Front front = Front::Leds;
};

Illustration illustrationFor(const Template &t);
// Dessine l'illustration centrée dans « r » (fond transparent).
void drawIllustration(QPainter &p, const Template &t, const QRectF &r);
// Photo personnalisée décodée (avec cache) ; nulle si les données sont invalides.
QImage photoImage(const QByteArray &data);
// Prépare une image choisie par l'utilisateur pour l'enregistrer dans le schéma (réduite, JPEG ou PNG).
QByteArray encodePhoto(const QImage &image);

// Bibliothèque personnelle de photos par modèle (réutilisée pour les prochains appareils du même modèle).
QByteArray libraryPhoto(const QString &templateId);
void setLibraryPhoto(const QString &templateId, const QByteArray &data);

} // namespace mt::schema
