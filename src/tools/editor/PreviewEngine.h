#pragma once

#include "tools/editor/EditProject.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <deque>
#include <memory>

class QProcess;

namespace mt::editor {

class CubeLut;
class AudioPlayer;

// Flux d'images d'un clip pendant la lecture (FFmpeg → images RGBA brutes).
class ClipStream : public QObject
{
    Q_OBJECT
public:
    ClipStream(const VideoClip &clip, const QSize &frame, double fps, double origin, double sourceTime,
               double maxSeconds, QObject *parent = nullptr);
    ~ClipStream() override;

    QString clipId() const { return m_clipId; }
    // Dernière image dont l'instant (timeline) est ≤ t ; nulle si aucune n'est encore arrivée.
    QImage frameAt(double t);
    qint64 serial() const { return m_serial; }
    bool failed() const { return m_failed; }

private:
    void read();

    QString m_clipId;
    QPointer<QProcess> m_process;
    QByteArray m_buffer;
    QSize m_frame;
    double m_fps;
    double m_origin;
    qint64 m_index = 0;
    std::deque<std::pair<double, QImage>> m_queue;
    QImage m_current;
    qint64 m_serial = 0;
    bool m_failed = false;
};

// Moteur d'aperçu : compose l'image de la timeline à un instant donné (clips, couleurs,
// transitions, textes) et gère la lecture en temps réel, avec le son si Qt Multimedia est présent.
class PreviewEngine : public QObject
{
    Q_OBJECT
public:
    explicit PreviewEngine(QObject *parent = nullptr);
    ~PreviewEngine() override;

    void setProject(const EditProject &project);
    const EditProject &project() const { return m_project; }
    // Taille de l'aperçu : plus petit côté en pixels (360, 540, 720).
    void setQuality(int shortSide);
    int quality() const { return m_quality; }
    QSize frameSize() const;

    double position() const { return m_position; }
    bool isPlaying() const { return m_playing; }
    void seek(double t);
    void play();
    void pause();
    void togglePlay();
    // Affiche l'image d'origine, sans correction colorimétrique (comparaison avant / après).
    void setCompareOriginal(bool original);
    bool compareOriginal() const { return m_compare; }
    // Texte masqué dans l'aperçu (pendant son déplacement à la souris, il est dessiné à part).
    void setHiddenText(const QString &id);

    QImage currentFrame() const { return m_frame; }
    // Dernière image brute (non étalonnée) d'un clip, pour les vignettes de filtres.
    QImage rawFrame(const QString &clipId) const { return m_raw.value(clipId); }
    bool hasAudioOutput() const;

    // Applique la couleur d'un clip à une image (LUT 3D en cache).
    static void applyGrade(QImage &image, const ColorGrade &grade);

signals:
    void frameReady(const QImage &frame);
    void positionChanged(double t);
    void playingChanged(bool playing);
    void problem(const QString &message);

private:
    struct Grab
    {
        QPointer<QProcess> process;
        QString key;
    };
    QString stillKey(const VideoClip &clip, double sourceTime) const;
    void requestStill();
    void startGrab(int clipIndex, const QString &key);
    void tick();
    void startPlayback();
    void stopStreams();
    void compose(double t, const QHash<QString, QImage> &frames);
    void drawTransition(class QPainter &p, const QImage &a, const QImage &b, double progress,
                        const QString &type) const;
    QString videoSignature() const;
    QString audioSignature() const;

    EditProject m_project;
    int m_quality = 360;
    double m_position = 0;
    bool m_playing = false;
    bool m_compare = false;
    QString m_hiddenText;
    QImage m_frame;
    QHash<QString, QImage> m_raw;

    // Images fixes (tête de lecture à l'arrêt)
    QHash<QString, QImage> m_stills;
    QStringList m_stillOrder;
    QHash<QString, Grab> m_grabs; // par identifiant de clip

    // Lecture
    QTimer m_timer;
    QElapsedTimer m_clock;
    double m_playOrigin = 0;
    QHash<QString, ClipStream *> m_streams;
    QHash<QString, qint64> m_shownSerial;
    std::unique_ptr<AudioPlayer> m_audio;
    QString m_videoSig, m_audioSig;
    double m_lastTextCompose = -1;
};

} // namespace mt::editor
