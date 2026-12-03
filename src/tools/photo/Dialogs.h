#pragma once

#include "tools/photo/Document.h"
#include "tools/photo/Params.h"
#include "tools/photo/ProjectFile.h"

#include <QDialog>
#include <QPointer>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QStackedWidget;

namespace mt::photo {

class Editor;
class ParamForm;
class ColorButton;

// Nouveau document : préréglages, dimensions, résolution, fond.
class NewDocumentDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NewDocumentDialog(const QColor &fg, const QColor &bg, QWidget *parent = nullptr);
    QSize documentSize() const;
    double dpi() const;
    QColor background() const;

private:
    QComboBox *m_preset, *m_background;
    QSpinBox *m_w, *m_h, *m_dpi;
    QColor m_fg, m_bg;
};

// Taille de l'image (rééchantillonnage) ou de la zone de travail (ancrage).
class ResizeDialog : public QDialog
{
    Q_OBJECT
public:
    ResizeDialog(const QSize &current, bool canvasMode, QWidget *parent = nullptr);
    QSize newSize() const;
    bool smooth() const;
    int anchor() const { return m_anchor; }
    QColor extension() const;

private:
    QSize m_current;
    bool m_canvas;
    QSpinBox *m_w, *m_h;
    QCheckBox *m_ratio;
    QComboBox *m_unit, *m_method, *m_extension = nullptr;
    int m_anchor = 4;
    bool m_block = false;
};

// Export : format, qualité, échelle, aperçu du poids.
class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    ExportDialog(const QImage &image, const QString &suggestedFormat, QWidget *parent = nullptr);
    io::ExportOptions options() const;

private:
    QImage m_image;
    QComboBox *m_format;
    QSpinBox *m_quality, *m_scale;
    QCheckBox *m_lossless;
    ColorButton *m_matte;
    QLabel *m_estimate;
    QTimer m_estimateTimer;
    void updateUi();
    void estimate();
};

// Réglage ou filtre destructif avec aperçu en direct sur le canevas.
class OperationDialog : public QDialog
{
    Q_OBJECT
public:
    // kind : « adjustment » ou « filter ».
    OperationDialog(Editor *editor, const QString &kind, const QString &key, QWidget *parent = nullptr);

    void accept() override;
    void reject() override;

private:
    QPointer<Editor> m_editor;
    QString m_kind, m_key;
    ParamForm *m_form;
    QCheckBox *m_preview;
    QTimer m_timer;
    void schedulePreview();
    void runPreview();
};

// Styles de calque : liste des effets à gauche, réglages à droite, aperçu en direct.
class LayerStyleDialog : public QDialog
{
    Q_OBJECT
public:
    LayerStyleDialog(Editor *editor, const QString &layerId, int initialEffect = -1, QWidget *parent = nullptr);
    void accept() override;
    void reject() override;

private:
    QPointer<Editor> m_editor;
    QString m_id;
    LayerStyle m_style;
    LayerStyle m_original;
    double m_fill = 1, m_opacity = 1;
    BlendMode m_blend = BlendMode::Normal;
    QListWidget *m_list;
    QStackedWidget *m_pages;
    QTimer m_timer;
    bool m_block = false;
    void apply();
};

// Remplir : couleur / mode / opacité.
class FillDialog : public QDialog
{
    Q_OBJECT
public:
    FillDialog(const QColor &fg, const QColor &bg, QWidget *parent = nullptr);
    QColor color() const;
    double opacity() const;
    BlendMode mode() const;

private:
    QComboBox *m_content, *m_mode;
    QSpinBox *m_opacity;
    ColorButton *m_custom;
    QColor m_fg, m_bg;
};

// Contour de la sélection.
class StrokeDialog : public QDialog
{
    Q_OBJECT
public:
    StrokeDialog(const QColor &fg, QWidget *parent = nullptr);
    double width() const;
    QColor color() const;
    int position() const;

private:
    QSpinBox *m_width;
    ColorButton *m_color;
    QComboBox *m_position;
};

} // namespace mt::photo
