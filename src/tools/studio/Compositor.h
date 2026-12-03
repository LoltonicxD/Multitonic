#pragma once

#include "tools/studio/Scene.h"
#include "tools/studio/Source.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPainter>
#include <QThread>

#include <atomic>
#include <memory>

namespace mt::studio {

// Instantané immuable de tout ce qu'il faut pour dessiner : publié par le modèle (fil de
// l'interface) et lu par le fil de rendu sans verrou sur le modèle.
struct RenderItem
{
    std::shared_ptr<Source> source;
    QString itemId;
    ItemTransform transform;
    QString blend;
    bool smooth = true;
    QList<FilterInstance> filters;
    QString nestedScene; // source de type « scène »
};

struct RenderScene
{
    QList<RenderItem> items;
};

struct RenderState
{
    QSize canvas{1920, 1080};
    QHash<QString, RenderScene> scenes;
    QString program;
    QString preview;
    bool studioMode = false;
    // Transition en cours (programme ← « to »).
    bool transitioning = false;
    QString from;
    QString to;
    TransitionSpec spec;
    qint64 transitionStartNs = 0; // horloge monotone (nowNs())
    double manualProgress = -1;   // barre en T : valeur imposée (sinon calcul selon la durée)
};

qint64 nowNs();

// Dessin d'une scène (sans transition) à la taille « out » (canevas mis à l'échelle).
QImage renderScene(const RenderState &state, const QString &sceneId, const QSize &out, double timeSec, int depth = 0);
// Image du programme, transition comprise ; « progress » reçoit l'avancement (ou -1).
QImage renderProgram(const RenderState &state, const QSize &out, double timeSec, double *progress = nullptr);
QPainter::CompositionMode blendMode(const QString &blend);

// Fil de rendu : compose le programme à cadence fixe (une image par période, dupliquée si le
// rendu prend du retard, pour que les sorties restent à fréquence constante) et l'aperçu.
class RenderThread : public QThread
{
    Q_OBJECT
public:
    explicit RenderThread(QObject *parent = nullptr);
    ~RenderThread() override;

    void setState(std::shared_ptr<const RenderState> state);
    std::shared_ptr<const RenderState> state() const;
    void setFrameRate(int num, int den);
    void setPreviewFps(int fps);
    void setPreviewWidth(int w) { m_previewWidth = w; }
    void stopRendering();

    // Statistiques
    double averageRenderMs() const { return m_avgRenderMs.load(); }
    qint64 laggedFrames() const { return m_lagged.load(); }
    qint64 renderedFrames() const { return m_rendered.load(); }
    double actualFps() const { return m_actualFps.load(); }

signals:
    // Chaque image de programme, à cadence exacte (connexion en file vers les sorties).
    void programFrame(const QImage &frame, qint64 index);
    // Images pour l'affichage, à cadence réduite.
    void displayFrames(const QImage &program, const QImage &preview);
    // La transition est arrivée à son terme.
    void transitionReached(const QString &to);

protected:
    void run() override;

private:
    mutable QMutex m_mutex;
    std::shared_ptr<const RenderState> m_state;
    std::atomic<int> m_fpsNum{30};
    std::atomic<int> m_fpsDen{1};
    std::atomic<int> m_previewFps{30};
    std::atomic<int> m_previewWidth{960};
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_rateChanged{false};
    std::atomic<double> m_avgRenderMs{0};
    std::atomic<double> m_actualFps{0};
    std::atomic<qint64> m_lagged{0};
    std::atomic<qint64> m_rendered{0};
};

} // namespace mt::studio
