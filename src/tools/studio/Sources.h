#pragma once

#include "tools/studio/Source.h"

#include <QStringList>

namespace mt::studio {

Source *createSourceImpl(const QString &type, const QString &id);

// Arguments FFmpeg de capture d'écran (exposés pour les tests).
// method : dxgi, gdi, x11, avfoundation ; rect en pixels physiques ; out = taille produite.
QStringList screenCaptureArgs(const QString &method, int dxgiIndex, const QRect &rect, int fps, bool cursor,
                              const QSize &out);
// Taille de sortie d'une capture : la taille native, éventuellement ramenée dans le canevas.
QSize fitCaptureSize(const QSize &native, const QSize &canvas, bool limit);
// Arguments de lecture d'un média (vidéo seule ou audio seul).
QStringList mediaVideoArgs(const QString &input, bool loop, bool hwDecode, const QSize &out, bool realtime = true);
QStringList mediaAudioArgs(const QString &input, bool loop, int sampleRate, bool realtime = true);

} // namespace mt::studio
