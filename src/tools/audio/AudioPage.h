#pragma once

#include "core/Tool.h"
#include "tools/audio/AudioProject.h"
#include "tools/audio/Effects.h"

#include <QPointer>

class QComboBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QSlider;
class QToolButton;

namespace mt::audio {

class AudioEngine;
class LevelMeter;
class TrackArea;

// Studio audio : éditeur multipiste inspiré d'Audacity.
class AudioPage : public ToolPage
{
    Q_OBJECT
public:
    explicit AudioPage(QWidget *parent = nullptr);
    ~AudioPage() override;

    void openFiles(const QStringList &files) override;

    // Accès pour les tests et les captures d'écran.
    Project &project() { return m_project; }
    TrackArea *trackArea() const { return m_tracks; }
    void importBuffer(const QString &name, const Buffer &b, qint64 offset = 0);
    void commit(const QString &description);
    bool applyEffect(const QString &id, const fx::Values &values);

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void hideEvent(QHideEvent *e) override;

private:
    QWidget *buildToolbar();
    QWidget *buildStatusBar();
    QMenu *buildEffectsMenu(bool generators);
    QMenu *buildAnalyzeMenu();
    QMenu *buildTracksMenu();
    QMenu *buildLabelsMenu();
    void setupShortcuts();

    // Projet et historique
    void newProject();
    void openProject();
    bool saveProject(bool saveAs = false);
    bool confirmDiscard();
    void undo();
    void redo();
    void resetHistory();
    void refresh();
    void updateTitle();
    void updateSelectionFields();

    // Fichiers
    void importFiles();
    void importPaths(const QStringList &paths);
    void exportAudio();

    // Édition
    qint64 cursor() const;
    bool requireSelection(bool needsTime = true);
    void cut();
    void copy();
    void paste();
    void deleteSelection();
    void silenceSelection();
    void trimSelection();
    void duplicateSelection();
    void splitNew();
    void selectAll();
    void runEffect(const fx::Effect &effect);
    void repeatLastEffect();

    // Pistes
    void showTrackMenu(int index, const QPoint &global);
    void removeTrack(int index);
    void addEmptyTrack(int channels);
    void setView(Track::View view);

    // Marqueurs et analyse
    void addLabel();
    void manageLabels();
    void labelClipping();
    void labelSilences();
    Buffer analysisBuffer(QString *scope) const;

    // Lecture / enregistrement
    void togglePlay();
    void play(bool loopOverride = false);
    void stopAll();
    void toggleRecord();
    void startRecording();
    void finishRecording();
    void seek(qint64 sample);

    Project m_project;
    std::vector<Project> m_history;
    std::vector<QString> m_historyLabels;
    int m_historyIndex = 0;
    int m_savedIndex = 0;
    QString m_projectPath;
    Clipboard m_clipboard;
    dsp::NoiseProfile m_noiseProfile;
    QString m_lastEffect;
    fx::Values m_lastValues;

    AudioEngine *m_engine;
    TrackArea *m_tracks;
    LevelMeter *m_playMeter;
    LevelMeter *m_recordMeter;
    QLabel *m_subtitle = nullptr;
    QPushButton *m_undoButton = nullptr;
    QPushButton *m_redoButton = nullptr;
    QToolButton *m_playButton = nullptr;
    QToolButton *m_recordButton = nullptr;
    QToolButton *m_loopButton = nullptr;
    QToolButton *m_selectTool = nullptr;
    QToolButton *m_moveTool = nullptr;
    QLabel *m_timecode = nullptr;
    QLineEdit *m_selStartEdit = nullptr;
    QLineEdit *m_selEndEdit = nullptr;
    QLabel *m_selLength = nullptr;
    QComboBox *m_rateCombo = nullptr;
    QComboBox *m_speedCombo = nullptr;
    QSlider *m_masterSlider = nullptr;

    qint64 m_playStart = 0;
    QString m_recordTrackId;
    qint64 m_recordStart = 0;
    int m_recordCount = 0;
};

} // namespace mt::audio
