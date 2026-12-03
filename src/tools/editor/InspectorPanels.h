#pragma once

#include "tools/editor/EditProject.h"

#include <QPushButton>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QPlainTextEdit;
class QToolButton;

namespace mt::editor {

class SliderRow;
struct MediaEntry;

// Bouton affichant une couleur ; un clic ouvre le sélecteur.
class ColorButton : public QPushButton
{
    Q_OBJECT
public:
    explicit ColorButton(bool alpha = false, QWidget *parent = nullptr);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);

signals:
    void colorPicked(const QColor &c);

private:
    QColor m_color;
    bool m_alpha;
};

// Réglages d'un clip vidéo ou image : vitesse, volume, cadrage, transition.
class ClipPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ClipPanel(QWidget *parent = nullptr);
    void setClip(const VideoClip &clip, const MediaEntry *media, bool isLast);

signals:
    void clipEdited(const mt::editor::VideoClip &clip, const QString &key);
    void splitRequested();
    void duplicateRequested();
    void deleteRequested();
    void transitionToAllRequested(const QString &type, double duration);

private:
    void edited(const QString &key);

    VideoClip m_clip;
    QLabel *m_title, *m_info;
    SliderRow *m_speed, *m_volume, *m_zoom;
    QCheckBox *m_muted;
    QDoubleSpinBox *m_duration;
    QWidget *m_durationRow;
    QComboBox *m_fit, *m_transition;
    QDoubleSpinBox *m_transitionDuration;
    QWidget *m_transitionBox;
    QPushButton *m_transitionAll;
};

class TextPanel : public QWidget
{
    Q_OBJECT
public:
    explicit TextPanel(QWidget *parent = nullptr);
    void setText(const TextClip &text);
    void focusEditor();

signals:
    void textEdited(const mt::editor::TextClip &text, const QString &key);
    void deleteRequested();
    void duplicateRequested();

private:
    void edited(const QString &key);

    TextClip m_text;
    QPlainTextEdit *m_edit;
    QFontComboBox *m_font;
    SliderRow *m_size, *m_outline;
    ColorButton *m_color, *m_outlineColor, *m_backgroundColor;
    QToolButton *m_bold, *m_italic;
    QCheckBox *m_shadow, *m_background;
    QComboBox *m_animation;
    QDoubleSpinBox *m_start, *m_duration;
};

class AudioPanel : public QWidget
{
    Q_OBJECT
public:
    explicit AudioPanel(QWidget *parent = nullptr);
    void setAudio(const AudioClip &audio);

signals:
    void audioEdited(const mt::editor::AudioClip &audio, const QString &key);
    void deleteRequested();
    void splitRequested();

private:
    void edited(const QString &key);

    AudioClip m_audio;
    QLabel *m_title, *m_info;
    SliderRow *m_volume;
    QDoubleSpinBox *m_fadeIn, *m_fadeOut;
};

class TransitionPanel : public QWidget
{
    Q_OBJECT
public:
    explicit TransitionPanel(QWidget *parent = nullptr);
    void setClip(const VideoClip &clip, double effectiveDuration);

signals:
    void transitionEdited(const QString &type, double duration);
    void transitionToAllRequested(const QString &type, double duration);

private:
    QComboBox *m_type;
    QDoubleSpinBox *m_duration;
    QLabel *m_note;
};

// Réglages du projet (sans sélection).
class ProjectPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ProjectPanel(QWidget *parent = nullptr);
    void setProject(const EditProject &project, int previewQuality);

signals:
    void aspectChanged(const QString &aspect);
    void fpsChanged(double fps);
    void previewQualityChanged(int shortSide);

private:
    QComboBox *m_aspect, *m_fps, *m_quality;
    QLabel *m_summary;
};

} // namespace mt::editor
