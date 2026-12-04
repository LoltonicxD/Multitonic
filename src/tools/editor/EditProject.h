#pragma once

#include "tools/editor/ColorGrade.h"
#include "tools/editor/ZoomMotion.h"

#include <QColor>
#include <QJsonObject>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QVector>

namespace mt::editor {

enum class MediaKind { Video, Image, Audio };

// Cadrage d'un clip dans l'image du projet.
enum class FitMode {
    Fit,   // image entière, bandes noires si besoin
    Fill,  // remplit le cadre, quitte à rogner
};

struct TransitionKind
{
    QString id;       // nom de la transition du filtre « xfade » de FFmpeg
    QString label;
    QString category; // vide pour « aucune »
};
// Catalogue complet (défini dans Transitions.cpp), « aucune » en premier.
const QVector<TransitionKind> &transitionKinds();
QStringList transitionCategories();
QString transitionLabel(const QString &id);
bool isKnownTransition(const QString &id);

// Effet visuel appliqué à un clip (flou, glitch, vignette…), voir Effects.h.
struct ClipEffect
{
    QString id;
    double amount = 50; // intensité, 0 – 100

    QJsonObject toJson() const;
    static ClipEffect fromJson(const QJsonObject &o);
    bool operator==(const ClipEffect &o) const { return id == o.id && amount == o.amount; }
};

// Un clip de la piste vidéo principale (vidéo ou image fixe).
struct VideoClip
{
    QString id;
    QString path;
    MediaKind kind = MediaKind::Video;
    double sourceDuration = 0;  // durée du fichier (0 pour une image)
    bool hasAudio = false;
    double in = 0;              // début dans la source (s)
    double out = 0;             // fin dans la source (s) ; pour une image : durée affichée
    double speed = 1;           // 0.25 – 4
    double volume = 1;          // 0 – 2
    bool muted = false;
    FitMode fit = FitMode::Fit;
    double zoom = 1;            // 1 – 3 (recadrage)
    QVector<ZoomKey> zoomKeys;  // zooms animés (images clés, temps depuis le début du clip)
    ColorGrade color;
    QVector<ClipEffect> effects; // appliqués dans l'ordre, après la couleur
    QString transition;         // transition vers le clip suivant ("" = coupe franche)
    double transitionDuration = 0.5;

    double length() const { return (out - in) / speed; }
    double maxOut() const { return kind == MediaKind::Image ? 3600 : sourceDuration; }
    QJsonObject toJson() const;
    static VideoClip fromJson(const QJsonObject &o);
};

// Animation d'entrée / de sortie d'un texte (la sortie joue l'entrée à l'envers).
enum class TextAnimation { None, Fade, Pop, SlideUp, SlideDown, SlideLeft, SlideRight, Zoom, Typewriter, Letters,
                           Blur, Bounce, Spin, Wipe };
// Animation en boucle pendant toute la durée du texte.
enum class TextLoop { None, Pulse, Swing, Wave, Blink, Float, Shake };

struct TextAnimationKind
{
    TextAnimation id;
    QString key;   // nom dans le fichier projet
    QString label;
};
const QVector<TextAnimationKind> &textAnimations();
struct TextLoopKind
{
    TextLoop id;
    QString key;
    QString label;
};
const QVector<TextLoopKind> &textLoops();

struct TextClip
{
    QString id;
    QString text;
    double start = 0;
    double duration = 3;
    QString font;               // vide = police par défaut
    double size = 8;            // hauteur des lettres, en % de la hauteur de l'image
    QColor color = Qt::white;
    bool gradient = false;      // dégradé de « color » vers « color2 »
    QColor color2 = QColor(255, 196, 0);
    double gradientAngle = 90;  // degrés, 90 = de haut en bas
    bool bold = true;
    bool italic = false;
    double letterSpacing = 0;   // espacement des lettres, en % de la taille
    double outline = 0;         // épaisseur du contour, en % de la taille
    QColor outlineColor = Qt::black;
    bool shadow = true;
    QColor shadowColor = QColor(0, 0, 0, 110);
    double shadowBlur = 0;      // 0 – 100
    double shadowDistance = 7.5; // en % de la taille
    bool glow = false;          // halo lumineux (néon)
    QColor glowColor = QColor(255, 64, 200);
    double glowSize = 40;       // 0 – 100
    bool background = false;
    QColor backgroundColor = QColor(0, 0, 0, 160);
    QPointF position{0.5, 0.82}; // centre du texte, en fraction de l'image
    TextAnimation animationIn = TextAnimation::Fade;
    TextAnimation animationOut = TextAnimation::Fade;
    TextLoop loop = TextLoop::None;
    double animationDuration = 0.4; // durée de l'entrée et de la sortie (s)

    double end() const { return start + duration; }
    QJsonObject toJson() const;
    static TextClip fromJson(const QJsonObject &o);
};

// Musique, voix off ou bruitage, placé librement sur la piste audio.
struct AudioClip
{
    QString id;
    QString path;
    double sourceDuration = 0;
    double start = 0;           // position sur la timeline
    double in = 0;
    double out = 0;
    double volume = 1;
    double fadeIn = 0;
    double fadeOut = 0;

    double length() const { return out - in; }
    double end() const { return start + length(); }
    QJsonObject toJson() const;
    static AudioClip fromJson(const QJsonObject &o);
};

struct AspectRatio
{
    QString id;
    QString label;
    int w;
    int h;
};
const QVector<AspectRatio> &aspectRatios();

// Un projet de montage. Simple valeur (copiable) : l'historique d'annulation en garde des copies.
struct EditProject
{
    static constexpr double kMinClip = 0.1;
    static constexpr double kMinSpeed = 0.25;
    static constexpr double kMaxSpeed = 4.0;

    QString aspect = QStringLiteral("16:9");
    double fps = 30;
    QVector<VideoClip> video;
    QVector<TextClip> texts;
    QVector<AudioClip> audio;
    // Sous-titres : chaque réplique est un TextClip dont seuls le texte et le minutage comptent ;
    // l'apparence commune vient de « subtitleStyle ».
    QVector<TextClip> subtitles;
    TextClip subtitleStyle = defaultSubtitleStyle();

    static TextClip defaultSubtitleStyle();
    // Réplique i avec l'apparence commune (pour l'aperçu et l'export).
    TextClip styledSubtitle(int i) const;
    int indexOfSubtitle(const QString &id) const;
    QString splitSubtitle(const QString &id, double t);
    // Trie les répliques et supprime les chevauchements (la précédente est raccourcie).
    void tidySubtitles();

    // Rapport largeur / hauteur.
    double aspectValue() const;
    // Taille de l'image pour une hauteur de référence (le plus petit côté vaut « shortSide »), dimensions paires.
    QSize frameSize(int shortSide) const;

    // Durée réelle de la transition entre le clip i et le clip i+1 (0 si aucune),
    // limitée pour ne jamais dépasser 45 % du plus court des deux clips.
    double transitionAfter(int i) const;
    double clipStart(int i) const;
    double clipEnd(int i) const { return clipStart(i) + video.at(i).length(); }
    double videoDuration() const;
    double duration() const; // tout compris (textes et audio au-delà de la vidéo exclus à l'export)

    // Clips visibles à l'instant t : un seul, ou deux pendant une transition (sortant, entrant).
    QVector<int> clipsAt(double t) const;
    int clipIndexAt(double t) const;
    // Position dans le fichier source du clip i pour l'instant t de la timeline.
    double sourceTime(int i, double t) const;

    int indexOfVideo(const QString &id) const;
    int indexOfText(const QString &id) const;
    int indexOfAudio(const QString &id) const;

    // Coupe l'élément sous t. Renvoie l'identifiant du nouveau morceau (à droite), ou vide.
    QString splitVideo(double t);
    QString splitText(const QString &id, double t);
    QString splitAudio(const QString &id, double t);

    // Points d'accroche pour le magnétisme (débuts/fins de clips).
    QVector<double> snapPoints() const;
    // Corrige les valeurs hors limites (après un chargement ou une édition).
    void sanitize();

    QJsonObject toJson() const;
    static EditProject fromJson(const QJsonObject &o, QString *error = nullptr);
    bool operator==(const EditProject &o) const;
    bool operator!=(const EditProject &o) const { return !(*this == o); }

    static QString newId();
};

QString mediaKindName(MediaKind k);
MediaKind mediaKindFromName(const QString &s);
// Devine le type d'un fichier d'après son extension.
MediaKind guessMediaKind(const QString &path);
QStringList imageExtensions();
QStringList audioExtensions();

} // namespace mt::editor
