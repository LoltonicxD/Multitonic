#pragma once

#include "tools/audio/AudioProject.h"

#include <QImage>

namespace mt::audio {

// Résumés de forme d'onde (min / max / énergie par bloc) pour dessiner rapidement
// des heures de son à n'importe quel zoom. Les résumés sont calculés une fois par canal
// et étendus au fil de l'eau quand un canal grandit (enregistrement en cours).
namespace waveform {

constexpr int kBlock = 256;

struct Column
{
    float min = 0, max = 0, rms = 0;
    bool valid = false;
};

// Valeurs min/max/RMS de [from, to) (indices locaux au canal).
Column column(const ChannelPtr &channel, qint64 from, qint64 to);
// Libère les résumés des canaux qui n'existent plus.
void purge();

// Spectrogramme d'un canal : une colonne par pixel, échelle de fréquences logarithmique.
// « first » et « samplesPerPixel » sont en échantillons locaux.
QImage spectrogram(const ChannelPtr &channel, int rate, double first, double samplesPerPixel, int width, int height);

} // namespace waveform
} // namespace mt::audio
