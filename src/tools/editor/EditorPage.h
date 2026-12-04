#pragma once

#include "core/Tool.h"
#include "tools/editor/EditProject.h"
#include "tools/editor/TimelineWidget.h"

#include <QElapsedTimer>
#include <QTimer>

class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTabWidget;
class QToolButton;

namespace mt::editor {

class AudioPanel;
class ClipPanel;
class ColorPanel;
class EffectsPanel;
class MediaPool;
class PreviewEngine;
class PreviewWidget;
class ProjectPanel;
class SubtitlePanel;
class TextPanel;
class TransitionPanel;
class ZoomPanel;

// Outil « Montage vidéo » : médias, aperçu, inspecteur et timeline.
class EditorPage : public ToolPage
{
    Q_OBJECT
public:
    explicit EditorPage(QWidget *parent = nullptr);
    ~EditorPage() override;

    void openFiles(const QStringList &files) override;

    // Accès pour les tests et les captures d'écran.
    const EditProject &project() const { return m_project; }
    void loadProject(const EditProject &project, const QString &path = {});
    MediaPool *media() const { return m_media; }
    PreviewEngine *engine() const { return m_engine; }
    void select(const Selection &s);

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

private:
    struct PendingInsert
    {
        QString path;
        int track;
        double time;
        int index;
    };

    QWidget *buildMediaPanel();
    QWidget *buildPreviewPanel();
    QWidget *buildInspector();
    QWidget *buildTimelinePanel();
    void setupShortcuts();

    // Historique : à appeler avant chaque modification. « key » regroupe les gestes continus.
    void checkpoint(const QString &key = {});
    void commit();
    void refresh();
    void refreshInspector();
    void refreshTitle();
    void undo();
    void redo();
    void scheduleAutosave();
    void autosave();
    bool restoreAutosave();

    // Médias et timeline
    void importMedia();
    void importFromLibrary();
    void addMediaToBin(const QStringList &paths);
    void insertMedia(const QStringList &paths, int track, double time, int index);
    void processPending();
    void refreshMediaItem(const QString &path);
    void addText();
    void addMusic();
    void splitAtPlayhead();
    void deleteSelection();
    void duplicateSelection();
    void showContextMenu(const Selection &s, const QPoint &globalPos, double time);

    // Fichiers projet
    bool confirmDiscard();
    void newProject();
    void openProject();
    bool saveProject(bool saveAs = false);
    QJsonObject projectFileJson() const;

    void exportVideo();
    // Sous-titres
    void generateSubtitles();
    void importSubtitles();
    void exportSubtitles();
    void clearSubtitles();
    void refreshZoomPlayhead();
    void setZoomPicking(bool on);
    void updateEffectThumbnails();
    void stepFrames(int frames);

    EditProject m_project;
    QString m_projectPath;
    bool m_modified = false;
    QVector<EditProject> m_undo, m_redo;
    QString m_lastKey;
    QElapsedTimer m_lastEdit;
    QTimer m_autosave;
    Selection m_selection;
    QVector<PendingInsert> m_pending;

    MediaPool *m_media;
    PreviewEngine *m_engine;

    QLabel *m_subtitle;
    QPushButton *m_undoButton, *m_redoButton, *m_exportButton;
    QListWidget *m_bin;
    QLabel *m_binHint;
    PreviewWidget *m_preview;
    QLabel *m_timecode;
    QToolButton *m_playButton;
    QToolButton *m_compareButton;
    QStackedWidget *m_inspector;
    ProjectPanel *m_projectPanel;
    QTabWidget *m_clipTabs;
    ClipPanel *m_clipPanel;
    ColorPanel *m_colorPanel;
    TextPanel *m_textPanel;
    AudioPanel *m_audioPanel;
    TransitionPanel *m_transitionPanel;
    EffectsPanel *m_effectsPanel;
    ZoomPanel *m_zoomPanel;
    SubtitlePanel *m_subtitlePanel;
    qint64 m_effectThumbKey = 0;
    TimelineWidget *m_timeline;
    QToolButton *m_splitButton, *m_deleteButton, *m_duplicateButton;
};

} // namespace mt::editor
