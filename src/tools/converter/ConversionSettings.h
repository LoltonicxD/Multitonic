#pragma once

#include "core/MediaInfo.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace mt {

// Réglages d'une conversion, traduits en arguments ffmpeg par buildArguments().
struct ConversionSettings
{
    enum class ScanMode {
        Keep,              // conserver le balayage de la source
        Progressive,       // i → p : désentrelacer, même cadence d'images (50i → 25p)
        ProgressiveDouble, // i → p : désentrelacer une image par trame (50i → 50p, plus fluide)
        Interlaced,        // p → i : entrelacer (50p → 50i, trame haute en premier)
    };
    enum class FpsMethod {
        DropDuplicate,     // supprime/duplique des images (rapide, sans artefact)
        Blend,             // fondu entre images voisines
        Interpolate,       // interpolation de mouvement (lent, très fluide)
    };
    enum class Quality { Maximum, High, Balanced, Compact };
    enum class Speed { Slow, Medium, Fast };

    QString container = QStringLiteral("mp4");      // extension de sortie
    QString videoCodec = QStringLiteral("libx264"); // encodeur ffmpeg, "copy" ou "none"
    QString audioCodec = QStringLiteral("aac");     // encodeur ffmpeg, "copy" ou "none"
    int audioBitrateKbps = 192;

    int targetHeight = 0;   // 0 = résolution source
    int customWidth = 0;    // si > 0 : taille exacte (avec bandes noires si besoin)
    ScanMode scan = ScanMode::Keep;
    double frameRate = 0;   // 0 = cadence source
    FpsMethod fpsMethod = FpsMethod::DropDuplicate;
    Quality quality = Quality::High;
    Speed speed = Speed::Medium;
    double targetSizeMB = 0; // si > 0 : débit calculé pour viser cette taille de fichier

    // Débit vidéo (kb/s) nécessaire pour atteindre targetSizeMB, ou 0 si impossible à calculer.
    int targetVideoBitrateKbps(const MediaInfo &source) const;
    bool supportsTargetSize() const;
    QJsonObject toJson() const;
    static ConversionSettings fromJson(const QJsonObject &o);

    bool reencodesVideo() const;
    bool isAudioOnlyContainer() const;
    bool changesImage() const;

    // Arguments complets pour ffmpeg (sans le chemin de l'exécutable).
    QStringList buildArguments(const QString &input, const QString &output,
                               const MediaInfo &source = {}) const;
    QStringList videoFilters(const MediaInfo &source = {}) const;
    // Avertissements de compatibilité à afficher à l'utilisateur.
    QStringList warnings(const MediaInfo &source = {}) const;
    // ex. « clip » → « clip_720p50_h264.mp4 »
    QString suggestedFileName(const QString &input, const MediaInfo &source = {}) const;
};

struct Choice
{
    QString label;
    QString value;
};

namespace conversion {
QVector<Choice> containers();
QVector<Choice> videoCodecs();
QVector<Choice> audioCodecs();
QString shortCodecName(const QString &encoder);
// Cadence de sortie effective, compte tenu du balayage choisi.
double outputFrameRate(const ConversionSettings &s, const MediaInfo &source);
} // namespace conversion

} // namespace mt
