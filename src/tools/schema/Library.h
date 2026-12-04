#pragma once

#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

// Bibliothèque de matériel de l'outil « Plan de feu et régie » : types de signaux, ports et
// modèles d'appareils (régie vidéo, audio, réseau) et de projecteurs (plan de feu).
namespace mt::schema {

// Type de schéma.
enum class Mode { Video, Lighting };

// Famille de signal d'un port ou d'un câble. Chaque famille a sa couleur et son trait.
enum class Signal {
    SDI,          // SDI 3G / 12G
    HDMI,
    Fibre,        // fibre optique (SMPTE, SDI sur fibre)
    IP,           // vidéo sur IP : NDI, SMPTE 2110, SRT
    Ethernet,     // réseau et contrôle IP
    Ref,          // synchro : black burst, tri-level, LTC
    Audio,        // audio analogique (XLR, jack)
    AES,          // audio numérique : AES3, MADI
    Dante,        // audio sur IP : Dante, AES67, Ravenna
    Control,      // RS-422, GPIO, tally
    DMX,          // DMX 512
    USB,
    Power,        // alimentation
};

struct SignalInfo
{
    Signal signal;
    QString id;        // identifiant stable (fichiers)
    QString name;      // nom affiché
    QColor color;
    Qt::PenStyle style;
};

const QVector<SignalInfo> &signalInfos();
const SignalInfo &signalInfo(Signal s);
Signal signalFromId(const QString &id, Signal fallback = Signal::SDI);
// Deux ports peuvent-ils être reliés (même famille, ou famille réseau compatible) ?
bool signalsCompatible(Signal a, Signal b);

enum class Dir { In, Out, Bidir };
enum class Side { Left, Right };

// Groupe de ports d'un modèle : « SDI IN %1 » × 16. Le nombre est réglable par appareil
// (entre 1 et maxCount) quand maxCount > count.
struct PortGroup
{
    QString key;      // préfixe des identifiants de ports (« sdi_in » → sdi_in1, sdi_in2…)
    QString label;    // libellé, « %1 » remplacé par le numéro
    Signal signal = Signal::SDI;
    Dir dir = Dir::In;
    Side side = Side::Left;
    int count = 1;
    int maxCount = 1;
};

// Port concret d'un appareil (après dépliage des groupes).
struct Port
{
    QString id;
    QString label;
    Signal signal = Signal::SDI;
    Dir dir = Dir::In;
    Side side = Side::Left;
    int row = 0;      // rang sur son côté (0 = en haut)
};

// Nature d'un élément de la bibliothèque.
enum class Kind {
    Device,     // boîtier avec des ports (régie)
    Fixture,    // projecteur vu de dessus (plan de feu)
    Structure,  // perche, pont, scène, pied…
};

// Symbole dessiné pour les projecteurs et les structures.
enum class Symbol {
    None,
    PC, Fresnel, Profile, Par, ParLed, MovingSpot, MovingWash, MovingBeam, LedBar, Strobe,
    Blinder2, Blinder4, Cyclo, FollowSpot, LedPanel, Fog, Hazer, Sunstrip,
    Truss, Pipe, Stage, Tower, Screen, Audience,
};

struct Template
{
    QString id;
    QString name;        // nom du modèle (« HyperDeck Studio Mini »)
    QString maker;       // fabricant
    QString category;    // rubrique de la bibliothèque
    Mode mode = Mode::Video;
    Kind kind = Kind::Device;
    Symbol symbol = Symbol::None;
    QColor color;        // couleur d'en-tête (appareils) ou de repère (projecteurs)
    QString description;
    QString shortName;   // étiquette proposée à l'ajout (« CAM », « EVS »…)
    int width = 180;     // largeur du boîtier en pixels (appareils)
    int power = 0;       // puissance en watts (projecteurs)
    int dmxChannels = 0; // empreinte DMX (projecteurs)
    double lengthM = 0;  // longueur par défaut (structures), en mètres
    double depthM = 0;   // profondeur par défaut (scène, public), en mètres
    QVector<PortGroup> ports;
};

class Library
{
public:
    static const QVector<Template> &all();
    static const Template *find(const QString &id);
    // Rubriques, dans l'ordre d'affichage, pour un type de schéma.
    static QStringList categories(Mode mode);
    static QVector<const Template *> inCategory(const QString &category);
};

// Dépliage des groupes de ports d'un modèle, avec les nombres réglés pour l'appareil.
QVector<Port> expandPorts(const Template &t, const QHash<QString, int> &counts = {});

// Pixels par mètre sur un plan de feu.
constexpr double kPixelsPerMeter = 50.0;

} // namespace mt::schema
