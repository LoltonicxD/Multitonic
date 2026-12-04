#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace mt::audioconv {

struct Format
{
    QString id;         // mp3, m4a, opus…
    QString label;
    QString extension;
    QString codec;      // encodeur FFmpeg
    bool lossless = false;
    bool cover = false; // peut contenir une pochette
};
QVector<Format> formats();
Format format(const QString &id);

struct Settings
{
    QString format = QStringLiteral("mp3");
    int bitrateKbps = 192;   // formats avec perte (0 = qualité variable)
    int vbrQuality = 2;      // MP3 VBR : V0 (meilleure) … V9
    int sampleRate = 0;      // 0 = identique à la source
    int channels = 0;        // 0 = identique, 1 = mono, 2 = stéréo
    int bitDepth = 16;       // WAV / AIFF
    bool normalize = false;  // EBU R128 (-16 LUFS)
    bool keepMetadata = true;
    bool keepCover = true;

    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject &o);
};

// Arguments FFmpeg (le dernier est le fichier de sortie, comme l'attend ConversionRunner).
QStringList buildArguments(const Settings &s, const QString &input, const QString &output, int sourceSampleRate = 0);
// Nom du fichier de sortie (sans collision avec un fichier existant ou réservé).
QString outputPath(const QString &input, const QString &dir, const QString &extension,
                   const QStringList &reserved = {});

} // namespace mt::audioconv
