#pragma once

#include "tools/studio/Compositor.h"
#include "tools/studio/Scene.h"
#include "tools/studio/Source.h"
#include "tools/studio/StudioSettings.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <memory>

namespace mt::studio {

// Collection de scènes et de sources, programme / aperçu et transitions.
// Vit dans le fil de l'interface et publie des instantanés pour le fil de rendu.
class StudioModel : public QObject
{
    Q_OBJECT
public:
    explicit StudioModel(QObject *parent = nullptr);
    ~StudioModel() override;

    // --- Chargement / enregistrement ---
    static QString defaultCollectionPath();
    bool load(const QString &path = {});
    bool save(const QString &path = {}) const;
    QVariantMap toMap() const;
    void fromMap(const QVariantMap &m);
    void createDefaultCollection();
    void setAutoSave(bool on) { m_autoSave = on; }

    // --- Réglages globaux ---
    void setCanvasSize(const QSize &size);
    QSize canvasSize() const { return m_canvas; }
    // Périphériques audio globaux (« Audio du bureau », « Micro/Aux »).
    void applyAudioDevices(const AudioSettings &audio);
    QList<std::shared_ptr<Source>> globalSources() const;

    // --- Scènes ---
    const QList<Scene> &scenes() const { return m_scenes; }
    const Scene *scene(const QString &id) const;
    QString addScene(const QString &name = {});
    QString duplicateScene(const QString &id);
    void removeScene(const QString &id);
    void renameScene(const QString &id, const QString &name);
    void moveScene(const QString &id, int delta);
    QString uniqueSceneName(const QString &base) const;

    QString programScene() const { return m_program; }
    QString previewScene() const { return m_preview; }
    // Scène modifiée par l'utilisateur : l'aperçu en mode studio, le programme sinon.
    QString editingScene() const { return m_studioMode ? m_preview : m_program; }
    // Clic sur une scène : aperçu en mode studio, transition vers le programme sinon.
    void selectScene(const QString &id);

    // --- Mode studio et transitions ---
    bool studioMode() const { return m_studioMode; }
    void setStudioMode(bool on);
    TransitionSpec transition() const { return m_transition; }
    void setTransition(const TransitionSpec &spec);
    void transitionTo(const QString &sceneId, const TransitionSpec &spec);
    // Mode studio : passe l'aperçu au programme.
    void transitionPreviewToProgram();
    void transitionPreviewToProgram(const TransitionSpec &spec);
    bool isTransitioning() const { return m_transitioning; }
    // Barre en T : 0..1 ; 1 termine la transition.
    void setManualProgress(double p);
    void finishTransition();
    bool swapAfterTransition = true;

    // --- Sources ---
    std::shared_ptr<Source> source(const QString &id) const;
    QList<std::shared_ptr<Source>> allSources() const;
    QString addSource(const QString &sceneId, const QString &type, const QString &name, const QVariantMap &settings);
    QString addExistingSource(const QString &sceneId, const QString &sourceId);
    void renameSource(const QString &id, const QString &name);
    void setSourceSettings(const QString &id, const QVariantMap &settings);
    void setSourceVideoFilters(const QString &id, const QList<FilterInstance> &filters);
    void setSourceAudio(const QString &id, const AudioParams &params);
    QString uniqueSourceName(const QString &base) const;
    int referenceCount(const QString &sourceId) const;
    SceneOptions sceneOptions(const QString &excludeId = {}) const;

    // --- Éléments de scène ---
    const SceneItem *item(const QString &sceneId, const QString &itemId) const;
    void removeItem(const QString &sceneId, const QString &itemId);
    void setItemVisible(const QString &sceneId, const QString &itemId, bool visible);
    void setItemLocked(const QString &sceneId, const QString &itemId, bool locked);
    void setItemTransform(const QString &sceneId, const QString &itemId, const ItemTransform &t);
    void setItemBlend(const QString &sceneId, const QString &itemId, const QString &blend, bool smooth);
    // delta : +1 vers le premier plan, -1 vers l'arrière ; top / bottom avec ±1000.
    void moveItem(const QString &sceneId, const QString &itemId, int delta);
    QString duplicateItem(const QString &sceneId, const QString &itemId);
    // Ajustements rapides (menu « Transformer »).
    void fitItem(const QString &sceneId, const QString &itemId, bool stretch);
    void centerItem(const QString &sceneId, const QString &itemId, Qt::Orientations o);
    void resetItemTransform(const QString &sceneId, const QString &itemId);
    QSize itemSourceSize(const SceneItem &item) const;

    QString selectedItem() const { return m_selectedItem; }
    void setSelectedItem(const QString &itemId);

    // Sources audibles en ce moment (globales + présentes dans le programme).
    QSet<QString> activeAudioSources() const;

    RenderThread *renderThread() const { return m_render; }
    std::shared_ptr<const RenderState> currentState() const { return m_state; }

signals:
    void scenesChanged();
    void sceneItemsChanged(const QString &sceneId);
    void sourcesChanged();
    void sourceChanged(const QString &sourceId);
    void programChanged(const QString &sceneId);
    void previewChanged(const QString &sceneId);
    void studioModeChanged(bool on);
    void transitionChanged();
    void transitionStateChanged(bool transitioning);
    void selectionChanged(const QString &itemId);

private:
    std::shared_ptr<Source> makeSource(const QString &type, const QString &id, const QString &name,
                                       const QVariantMap &settings, bool global);
    void collectReferenced(const QString &sceneId, QSet<QString> &out, int depth) const;
    void sweepUnusedSources();
    void schedulePublish();
    void publish();
    void scheduleSave();
    Scene *sceneMut(const QString &id);

    QList<Scene> m_scenes;
    QHash<QString, std::shared_ptr<Source>> m_sources;
    QString m_program;
    QString m_preview;
    bool m_studioMode = false;
    TransitionSpec m_transition;
    bool m_transitioning = false;
    QString m_transFrom, m_transTo;
    TransitionSpec m_activeSpec;
    qint64 m_transStart = 0;
    double m_manual = -1;
    QString m_selectedItem;
    QSize m_canvas{1920, 1080};
    QString m_path;
    bool m_autoSave = true;
    bool m_loading = false;
    QTimer m_publishTimer;
    QTimer m_saveTimer;
    QTimer m_finishTimer;
    RenderThread *m_render = nullptr;
    std::shared_ptr<const RenderState> m_state;
};

} // namespace mt::studio
