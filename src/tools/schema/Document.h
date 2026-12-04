#pragma once

#include "tools/schema/Library.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

#include <optional>

// Document de l'outil « Plan de feu et régie » : appareils, câbles et annotations, enregistrés
// au format JSON (.mtschema). Tout ce qui ne dépend pas de l'affichage vit ici pour être testé.
namespace mt::schema {

QString newUid();

// Un élément posé sur le schéma (appareil, projecteur ou structure).
struct Element
{
    QString uid;
    QString templateId;
    QString label;              // nom affiché (« CAM 1 », « EVS A »…)
    QPointF pos;                // coin haut-gauche (appareils) ou centre (projecteurs, structures)
    double rotation = 0;        // degrés (projecteurs et structures)
    QColor color;               // couleur de gélatine / d'accent (invalide = par défaut)
    QHash<QString, int> portCounts;
    // Projecteurs
    int channel = 0;            // circuit / numéro de canal (0 = aucun)
    int universe = 1;
    int address = 0;            // adresse DMX (0 = non adressé)
    QString gel;                // référence de filtre (« L201 », « R132 »…)
    QString notes;
    // Structures
    double lengthM = 0;
    double depthM = 0;
    // Régie : appareil montré en photo / illustration (par défaut) ou en boîtier détaillé avec ses ports.
    bool detailed = false;
    QByteArray photo;           // photo personnalisée (JPEG ou PNG), enregistrée dans le fichier

    const Template *tmpl() const { return Library::find(templateId); }
    QVector<Port> ports() const;
    std::optional<Port> port(const QString &id) const;
};

enum class CableStyle { Orthogonal, Curved, Straight };

// Câble : soit entre deux ports (vue détaillée), soit simple trait de couleur entre deux appareils
// (ports vides) ou vers un point libre du schéma (appareil vide).
struct Cable
{
    QString uid;
    QString fromEl, fromPort;   // côté sortie (ou premier port d'une liaison bidirectionnelle)
    QString toEl, toPort;
    QPointF freeA, freeB;       // extrémités libres (quand fromEl / toEl sont vides)
    double width = 3;           // épaisseur du trait (traits libres)
    int dash = 0;               // 0 plein, 1 tirets, 2 pointillés (traits libres)

    // Trait libre, sans ports (la couleur est celle choisie par l'utilisateur).
    bool isSimple() const { return fromPort.isEmpty() || toPort.isEmpty(); }
    QString label;
    CableStyle style = CableStyle::Orthogonal;
    double bend = 0;            // décalage du tronçon central, réglable à la souris
    QColor color;               // invalide = couleur du signal
};

enum class NoteKind { Text, Zone, Legend, TitleBlock };

struct Note
{
    QString uid;
    NoteKind kind = NoteKind::Text;
    QRectF rect;
    QString text;
    QColor color;
    double fontSize = 14;
};

// Ligne de légende : soit un type de projecteur, soit un type de signal.
struct LegendRow
{
    QString templateId;       // projecteur (plan de feu)
    Signal signal = Signal::SDI;  // signal (régie)
    QString label;
    int count = 0;
    int power = 0;            // watts cumulés
    QColor color;             // trait libre : couleur du trait (invalide pour un signal)
};

class Document
{
public:
    Mode mode = Mode::Video;
    QString title;
    QString venue;
    QString author;
    QString date;
    QString revision = QStringLiteral("A");
    // Vue des nouveaux appareils de régie : détaillée (ports) ou photos (par défaut).
    bool detailedView = false;

    QVector<Element> elements;
    QVector<Cable> cables;
    QVector<Note> notes;

    // --- Fichiers -----------------------------------------------------------------------
    QJsonObject toJson() const;
    static Document fromJson(const QJsonObject &o, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    static std::optional<Document> load(const QString &path, QString *error = nullptr);

    // --- Accès --------------------------------------------------------------------------
    int indexOfElement(const QString &uid) const;
    Element *element(const QString &uid);
    const Element *element(const QString &uid) const;
    int indexOfCable(const QString &uid) const;
    Cable *cable(const QString &uid);
    int indexOfNote(const QString &uid) const;
    Note *note(const QString &uid);

    // --- Édition ------------------------------------------------------------------------
    // Ajoute un élément depuis un modèle, avec une étiquette numérotée (« CAM 3 »).
    Element &addElement(const QString &templateId, const QPointF &pos);
    // Étiquette libre suivante pour un préfixe (« CAM » → « CAM 4 »).
    QString nextLabel(const QString &prefix) const;
    void removeElement(const QString &uid);
    // Le câble est-il possible ? Raison lisible sinon.
    bool canConnect(const QString &elA, const QString &portA, const QString &elB, const QString &portB,
                    QString *why = nullptr) const;
    // Relie deux ports (dans n'importe quel ordre) ; renvoie l'identifiant du câble ou une chaîne vide.
    QString connect(const QString &elA, const QString &portA, const QString &elB, const QString &portB,
                    QString *why = nullptr);
    bool portUsed(const QString &el, const QString &port, const QString &ignoreCable = {}) const;
    // Trace un trait de couleur entre deux appareils (ou points libres si l'appareil est vide).
    QString addLine(const QString &elA, const QPointF &a, const QString &elB, const QPointF &b, const QColor &color,
                    double width = 3);
    // Passe tous les appareils en vue détaillée (ports) ou en photos.
    void setDetailedView(bool on);
    // Retire les câbles dont un port n'existe plus (après réduction du nombre de ports).
    int pruneCables();
    // Signal transporté par un câble.
    Signal cableSignal(const Cable &c) const;

    // --- Plan de feu --------------------------------------------------------------------
    // Numérote les projecteurs perche par perche, de la face vers le lointain, de jardin à cour.
    void autoNumberChannels(int first = 1);
    // Adresse les projecteurs dans l'ordre des circuits, sans chevauchement, univers par univers.
    void autoAddress(int universe = 1, int firstAddress = 1);
    int totalPower() const;
    int fixtureCount() const;

    // Légende : projecteurs utilisés (plan de feu) ou signaux câblés (régie).
    QVector<LegendRow> legend() const;
    // Vérifications : adresses DMX qui se chevauchent, appareils non câblés…
    QStringList checks() const;

    // --- Modèles prêts à l'emploi -------------------------------------------------------
    static Document blank(Mode mode);
    static Document example(Mode mode);
};

// ---------------------------------------------------------------------------
// Géométrie (partagée par l'affichage, l'export et les tests)
// ---------------------------------------------------------------------------
namespace geom {

constexpr double kHeader = 46;   // hauteur de l'en-tête d'un appareil
constexpr double kRow = 18;      // pas entre deux ports
constexpr double kPad = 10;      // marge sous le dernier port
constexpr double kStub = 22;     // longueur du départ droit d'un câble
constexpr double kGrid = 10;     // pas de la grille magnétique

constexpr double kPictureW = 176; // appareil en photo / illustration
constexpr double kPictureH = 150;
constexpr double kPictureImageH = 104;

QSizeF deviceSize(const Element &e);
// Point d'attache d'un trait libre sur un appareil, du côté de « toward » ; *dir = ±1.
QPointF lineAnchor(const Element &e, const QPointF &toward, int *dir);
// Centre d'un élément (appareil ou symbole) en coordonnées de scène.
QPointF elementCenter(const Element &e);
// Extrémités et chemin d'un câble quelconque (ports ou trait libre). Faux si une extrémité manque.
bool cableEnds(const Document &d, const Cable &c, QPointF *a, int *da, QPointF *b, int *db);
// Position d'un port dans le repère de l'appareil.
QPointF portLocalPos(const Element &e, const Port &p);
QPointF portScenePos(const Element &e, const Port &p);
inline int portDirection(const Port &p) { return p.side == Side::Left ? -1 : 1; }
// Taille d'un projecteur / d'une structure (avant rotation), en pixels.
QSizeF symbolSize(const Element &e);

// Points d'un câble orthogonal du port a (direction da = ±1) au port b.
QVector<QPointF> orthogonalRoute(const QPointF &a, int da, const QPointF &b, int db, double bend);
// Chemin final selon le style (coins arrondis, courbe ou droit).
QPainterPath cablePath(const QPointF &a, int da, const QPointF &b, int db, double bend, CableStyle style);
// Le tronçon déplacé par « bend » est-il vertical (glisser en X) ? Sinon horizontal (glisser en Y).
bool bendIsHorizontalDrag(const QPointF &a, int da, const QPointF &b, int db);

double snap(double v, double step = kGrid);

} // namespace geom

} // namespace mt::schema
