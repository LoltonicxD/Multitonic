#include "tools/audio/AudioTool.h"

#include "tools/audio/AudioPage.h"

#include <QObject>

// Les icônes de l'outil sont dans leur propre fichier de ressources (audio.qrc),
// compilé dans la bibliothèque statique : il faut l'initialiser explicitement.
static void initAudioResources()
{
    static bool done = false;
    if (!done) {
        Q_INIT_RESOURCE(audio);
        done = true;
    }
}

namespace mt {

AudioTool::AudioTool()
{
    initAudioResources();
}

QString AudioTool::name() const
{
    return QObject::tr("Studio audio");
}

QString AudioTool::description() const
{
    return QObject::tr("Montage sonore multipiste façon Audacity : coupez, mixez, enregistrez votre micro et appliquez "
                       "égaliseur, compresseur, réduction de bruit, réverbération… Export WAV, MP3, FLAC, OGG, Opus, M4A.");
}

ToolPage *AudioTool::createPage(QWidget *parent)
{
    return new audio::AudioPage(parent);
}

} // namespace mt
