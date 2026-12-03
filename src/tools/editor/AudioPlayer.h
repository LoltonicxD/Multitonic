#pragma once

#include "tools/editor/EditProject.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QProcess;
class QIODevice;
class QAudioSink;

namespace mt::editor {

// Son de l'aperçu : FFmpeg mixe toute la timeline à partir d'un instant donné
// (même graphe que l'export) et le résultat est joué en PCM.
// Sans Qt Multimedia à la compilation, la lecture est muette.
class AudioPlayer : public QObject
{
    Q_OBJECT
public:
    explicit AudioPlayer(QObject *parent = nullptr);
    ~AudioPlayer() override;

    // Le son est produit par tranches (mémoire bornée) : le moteur relance au-delà.
    static constexpr double kChunkSeconds = 300;

    static bool isSupported();
    // « clock » a démarré à l'instant « start » de la timeline : le son est recalé dessus.
    void start(const EditProject &project, double start, const QElapsedTimer &clock);
    void stop();

private:
    void feed();

    QPointer<QProcess> m_process;
    QByteArray m_buffer;
    QTimer m_feeder;
    qint64 m_dropBytes = -1;
    QElapsedTimer m_clock;
#ifdef MULTITONIC_HAS_AUDIO
    QAudioSink *m_sink = nullptr;
    QIODevice *m_device = nullptr;
#endif
};

} // namespace mt::editor
