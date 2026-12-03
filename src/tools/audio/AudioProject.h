#pragma once

#include "tools/audio/Dsp.h"

#include <QColor>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

namespace mt::audio {

using ChannelPtr = std::shared_ptr<const Channel>;

// Une piste : un bloc de son continu (mono ou stéréo) placé à « offset » échantillons
// du début du projet. Les canaux sont partagés en lecture seule : copier une piste ou
// tout le projet (historique d'annulation) ne copie pas le son tant qu'on ne le modifie pas.
struct Track
{
    enum class View { Waveform, WaveformDb, Spectrogram };

    QString id;
    QString name;
    std::vector<ChannelPtr> channels;
    qint64 offset = 0;
    double gainDb = 0;
    double pan = 0;          // -1 … +1
    bool mute = false;
    bool solo = false;
    bool selected = true;
    View view = View::Waveform;
    QColor color;
    int height = 128;        // hauteur d'affichage (pixels)

    int channelCount() const { return int(channels.size()); }
    qint64 length() const { return channels.empty() || !channels.front() ? 0 : qint64(channels.front()->size()); }
    qint64 end() const { return offset + length(); }

    // Copie de [start, end) en temps projet ; les zones hors de la piste valent du silence.
    Buffer extract(qint64 start, qint64 end, int rate) const;
    void setData(const Buffer &b);
    Buffer toBuffer(int rate) const;
};

// Marqueur (ou région si end > start), comme les « étiquettes » d'Audacity.
struct Label
{
    qint64 start = 0;
    qint64 end = 0;
    QString text;
};

struct Project
{
    int rate = 44100;
    std::vector<Track> tracks;
    std::vector<Label> labels;

    qint64 length() const;
    double seconds() const { return rate > 0 ? double(length()) / rate : 0; }
    bool isEmpty() const { return tracks.empty(); }
    Track *find(const QString &id);
    int indexOf(const QString &id) const;
    std::vector<int> selectedTracks() const;
    bool anySolo() const;
    bool isAudible(const Track &t) const { return !t.mute && (!anySolo() || t.solo); }

    static QString newId();
    static QColor trackColor(int index);
};

// Presse-papiers : une entrée par piste copiée, toutes de même longueur.
struct Clipboard
{
    int rate = 44100;
    std::vector<Buffer> tracks;
    qint64 length() const { return tracks.empty() ? 0 : tracks.front().frames(); }
    bool isEmpty() const { return tracks.empty() || length() == 0; }
};

// Opérations d'édition. Les positions sont en échantillons, en temps projet.
namespace edit {

Track makeTrack(const QString &name, const Buffer &b, int colorIndex);

// Supprime [start, end) : la suite de la piste recule.
void removeRange(Track &t, qint64 start, qint64 end);
// Insère du son à « at » : la suite de la piste avance. Du silence comble un éventuel écart.
void insert(Track &t, qint64 at, const Buffer &b);
// Remplace [start, end) par « b » (de longueur quelconque).
void replace(Track &t, qint64 start, qint64 end, const Buffer &b);
void silenceRange(Track &t, qint64 start, qint64 end);
// Ne garde que [start, end).
void trim(Track &t, qint64 start, qint64 end);
// Retire le silence en début de piste (décale l'offset d'autant).
void trimLeadingSilence(Track &t, float threshold = 1e-4f);

Clipboard copy(const Project &p, qint64 start, qint64 end);
void cut(Project &p, qint64 start, qint64 end, Clipboard *clip);
void remove(Project &p, qint64 start, qint64 end);
void silence(Project &p, qint64 start, qint64 end);
void trim(Project &p, qint64 start, qint64 end);
// Colle dans les pistes sélectionnées (crée les pistes manquantes). Renvoie la longueur collée.
qint64 paste(Project &p, qint64 at, qint64 replaceEnd, const Clipboard &clip);
// Copie la sélection dans de nouvelles pistes, au même instant.
void duplicate(Project &p, qint64 start, qint64 end);
// Déplace la sélection dans une nouvelle piste (la piste d'origine garde un silence).
void splitToNewTrack(Project &p, qint64 start, qint64 end);
// Insère du silence dans les pistes sélectionnées.
void insertSilence(Project &p, qint64 at, qint64 frames);

// Applique un traitement à la sélection de chaque piste sélectionnée.
// Le traitement peut changer la longueur (vitesse, tempo…) : la suite de la piste suit.
using Processor = std::function<Buffer(const Buffer &)>;
void apply(Project &p, qint64 start, qint64 end, const Processor &fn);

// Mixe les pistes audibles sélectionnées (gain et panoramique compris).
Buffer mix(const Project &p, qint64 start, qint64 end, bool selectedOnly, int channels = 2);
void mixAndRender(Project &p);
void splitStereo(Project &p);
void makeStereo(Project &p);       // fusionne deux pistes mono sélectionnées en une piste stéréo
void convertToMono(Project &p);
void resampleProject(Project &p, int newRate);

} // namespace edit

// « 1:23.456 », « 1:02:03.4 »…
QString formatTime(double seconds, int decimals = 3);
// Lit « 83.5 », « 1:23.5 » ou « 1:02:03.456 » ; renvoie -1 si invalide.
double parseTime(const QString &text);

// Projet « .mtaudio » : un seul fichier binaire (métadonnées + échantillons).
bool saveProject(const Project &p, const QString &path, QString *error = nullptr);
bool loadProject(Project &p, const QString &path, QString *error = nullptr);

} // namespace mt::audio
