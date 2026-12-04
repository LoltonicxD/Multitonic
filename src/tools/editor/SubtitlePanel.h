#pragma once

#include "tools/editor/EditProject.h"
#include "tools/editor/SpeechRecognizer.h"

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace mt::editor {

class ColorButton;
class FontPicker;
class SliderRow;

// Inspecteur d'une réplique de sous-titre : texte, minutage, navigation, et apparence commune
// à tous les sous-titres (styles prêts à l'emploi, police, taille, couleurs, position).
class SubtitlePanel : public QWidget
{
    Q_OBJECT
public:
    explicit SubtitlePanel(QWidget *parent = nullptr);
    void setProject(const EditProject &project, const QString &cueId);
    void focusEditor();

signals:
    void cueEdited(const mt::editor::TextClip &cue, const QString &key);
    void styleEdited(const mt::editor::TextClip &style, const QString &key);
    void navigateRequested(const QString &cueId);
    void deleteRequested();
    void splitRequested();
    void generateRequested();
    void importRequested();
    void exportRequested();
    void clearRequested();

private:
    void editCue(const QString &key);
    void editStyle(const QString &key);

    TextClip m_cue, m_style;
    QString m_prevId, m_nextId;
    QLabel *m_counter;
    QPlainTextEdit *m_edit;
    QDoubleSpinBox *m_start, *m_end, *m_size;
    QPushButton *m_prev, *m_next;
    FontPicker *m_font;
    SliderRow *m_outline, *m_position;
    ColorButton *m_color, *m_outlineColor, *m_backgroundColor;
    QCheckBox *m_bold, *m_background, *m_shadow;
    QComboBox *m_animation;
};

// Fenêtre « Sous-titres automatiques » : langue, modèle (téléchargé à la demande), longueur des
// répliques, puis reconnaissance avec barre de progression.
class SubtitleDialog : public QDialog
{
    Q_OBJECT
public:
    SubtitleDialog(const EditProject &project, QWidget *parent = nullptr);
    ~SubtitleDialog() override;

    QVector<TextClip> cues() const { return m_cues; }
    bool replaceExisting() const;

private:
    void refreshModel();
    void startDownload();
    void generate();
    void setBusy(bool busy);
    QString selectedModelPath() const;

    EditProject m_project;
    QVector<TextClip> m_cues;
    SpeechRecognizer *m_recognizer;
    ModelDownloader *m_downloader;
    QString m_customModel;
    QComboBox *m_language, *m_model;
    QLabel *m_modelState, *m_stage;
    QPushButton *m_download, *m_browse, *m_generate, *m_cancel;
    QSpinBox *m_maxChars;
    QCheckBox *m_translate, *m_replace;
    QProgressBar *m_progress;
    bool m_busy = false;
    bool m_generateAfterDownload = false;
};

} // namespace mt::editor
