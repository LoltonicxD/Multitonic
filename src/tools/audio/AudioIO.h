#pragma once

#include "tools/audio/Dsp.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

// Import et export de fichiers audio. FFmpeg (déjà utilisé par Multitonic) décode et encode
// tous les formats ; le WAV est aussi lu et écrit nativement, ce qui permet de travailler
// sans FFmpeg et sert de référence dans les tests.
namespace mt::audio::io {

using Progress = std::function<bool(double)>; // fraction 0–1 ; renvoyer false pour annuler

struct Format
{
    QString id;          // "wav16", "mp3"…
    QString label;       // "MP3 (perte, compatible partout)"
    QString extension;   // "mp3"
    bool lossy = false;
    bool hasBitrate = false;
    QVector<int> bitrates; // kb/s proposés
    int defaultBitrate = 0;
};
QVector<Format> formats();
const Format *format(const QString &id);

struct ExportOptions
{
    QString format = QStringLiteral("wav16");
    int bitrateKbps = 0;     // 0 = valeur par défaut du format
    int sampleRate = 0;      // 0 = fréquence du projet
    int channels = 0;        // 0 = comme le mixage (1 ou 2)
    // Métadonnées (balises ID3 / Vorbis…)
    QString title, artist, album, year, genre, comment, track;
};

// Arguments FFmpeg pour encoder du PCM float 32 bits reçu sur l'entrée standard.
QStringList encodeArguments(const ExportOptions &o, int inputRate, int inputChannels, const QString &output);
// Arguments FFmpeg pour décoder la première piste audio d'un fichier en PCM float 32 bits.
QStringList decodeArguments(const QString &input, int rate, int channels);

bool exportFile(const Buffer &b, const ExportOptions &o, const QString &path, QString *error = nullptr,
                const Progress &progress = {});
bool importFile(const QString &path, int rate, Buffer &out, QString *error = nullptr, const Progress &progress = {});

// WAV natif : 16 ou 24 bits entiers, ou 32 bits flottants.
bool writeWav(const Buffer &b, const QString &path, int bits = 16, QString *error = nullptr);
bool readWav(const QString &path, Buffer &out, QString *error = nullptr);

QString importFilter();
QStringList audioExtensions();
bool isAudioFile(const QString &path);

} // namespace mt::audio::io
