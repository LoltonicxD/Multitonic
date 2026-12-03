#pragma once

#include "tools/editor/ColorGrade.h"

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
    QString id;     // nom du filtre « xfade » de FFmpeg
    QString label;
};
const QVector<TransitionKind> &transitionKinds();
QString transitionLabel(const QString &id);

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
    ColorGrade color;
    QString transition;         // transition vers le clip suivant ("" = coupe franche)
    double transitionDuration = 0.5;

    double length() const { return (out - in) / speed; }
    double maxOut() const { return kind == MediaKind::Image ? 3600 : sourceDuration; }
    QJsonObject toJson() const;
    static VideoClip fromJson(const QJsonObject &o);
};

enum class TextAnimation { None, Fade, Pop, Slide };

struct TextClip
{
    QString id;
    QString text;
    double start = 0;
    double duration = 3;
    QString font;               // vide = police par défaut
    double size = 8;            // hauteur des lettres, en % de la hauteur de l'image
    QColor color = Qt::white;
    bool bold = true;
    bool italic = false;
    double outline = 0;         // épaisseur du contour, en % de la taille
    QColor outlineColor = Qt::black;
    bool shadow = true;
    bool background = false;
    QColor backgroundColor = QColor(0, 0, 0, 160);
    QPointF position{0.5, 0.82}; // centre du texte, en fraction de l'image
    TextAnimation animation = TextAnimation::Fade;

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
