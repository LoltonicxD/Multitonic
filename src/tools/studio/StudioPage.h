#pragma once

#include "core/Tool.h"
#include "tools/studio/StudioSettings.h"

#include <QHash>
#include <QImage>
#include <QPointer>

#include <functional>

class QComboBox;
class QDockWidget;
class QLabel;
class QListWidget;
class QMainWindow;
class QPushButton;
class QShortcut;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTimer;
class QToolButton;

namespace mt::studio {

class AudioMixer;
class CanvasView;
class MixerPanel;
class OutputManager;
class Projector;
class StudioModel;

class StudioPage : public ToolPage
{
    Q_OBJECT
public:
    explicit StudioPage(QWidget *parent = nullptr);
    ~StudioPage() override;

    void openFiles(const QStringList &files) override;

    // Accès pour les tests et les captures d'écran.
    StudioModel *model() const { return m_model; }
    OutputManager *outputs() const { return m_outputs; }
    AudioMixer *mixer() const { return m_mixer; }
    void ensureStarted();
    void applySettings(const StudioSettings &s);
    const StudioSettings &settings() const { return m_settings; }

protected:
    void showEvent(QShowEvent *e) override;

private:
    QWidget *buildCentral();
    QDockWidget *buildScenesDock();
    QDockWidget *buildSourcesDock();
    QDockWidget *buildTransitionsDock();
    QDockWidget *buildControlsDock();
    QDockWidget *buildStatsDock();
    void buildMenus();

    void refreshScenes();
    void refreshSources();
    void refreshControls();
    void refreshStatus();
    void refreshDestinations();
    void refreshTransition();
    void updateStudioLayout();

    void addSourceOfType(const QString &type);
    void showSourceMenu(const QString &itemId, const QPoint &globalPos);
    void openProperties(const QString &sourceId);
    void openFilters(const QString &sourceId);
    void openTransform(const QString &itemId);
    void removeSelected();
    void openSettings(const QString &page = {});
    void toggleStream();
    void toggleRecord();
    void toggleReplay();
    void takeScreenshot();
    void openProjector(int screen, bool preview);
    void installHotkeys();

    StudioSettings m_settings;
    StudioModel *m_model = nullptr;
    AudioMixer *m_mixer = nullptr;
    OutputManager *m_outputs = nullptr;
    bool m_started = false;
    std::function<void()> m_applyDockSizes;

    QMainWindow *m_win = nullptr;
    QStackedWidget *m_centerStack = nullptr;
    CanvasView *m_single = nullptr;
    CanvasView *m_preview = nullptr;
    CanvasView *m_program = nullptr;
    QSlider *m_tbar = nullptr;
    QPushButton *m_transitionButton = nullptr;
    QListWidget *m_scenes = nullptr;
    QListWidget *m_sources = nullptr;
    MixerPanel *m_mixerPanel = nullptr;
    QComboBox *m_transitionType = nullptr;
    QSpinBox *m_transitionDuration = nullptr;
    QComboBox *m_transitionDirection = nullptr;
    QPushButton *m_transitionColor = nullptr;
    QPushButton *m_streamButton = nullptr;
    QLabel *m_destinationsLabel = nullptr; // état de chaque plateforme (multi-diffusion)
    QPushButton *m_recordButton = nullptr;
    QPushButton *m_pauseButton = nullptr;
    QPushButton *m_replayButton = nullptr;
    QPushButton *m_saveReplayButton = nullptr;
    QPushButton *m_studioButton = nullptr;
    QLabel *m_livePill = nullptr;
    QLabel *m_recPill = nullptr;
    QLabel *m_statusLive = nullptr;
    QLabel *m_statusRec = nullptr;
    QLabel *m_statusPerf = nullptr;
    QLabel *m_statsLabel = nullptr;
    QLabel *m_message = nullptr;
    QTimer *m_statusTimer = nullptr;
    QImage m_lastProgram;
    QList<QPointer<Projector>> m_projectors;
    QList<QShortcut *> m_shortcuts;
};

} // namespace mt::studio
