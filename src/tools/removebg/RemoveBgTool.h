#pragma once

#include "core/Tool.h"
#include "tools/removebg/Matting.h"

#include <QFutureWatcher>
#include <QImage>
#include <QVector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class QTimer;
class QToolButton;

namespace mt {

class FileDownload;
class MaskCanvas;

class RemoveBgTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("removebg"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("utilities/eraser"); }
    QColor accentColor() const override { return QColor(0xA7, 0x8B, 0xFA); }
    ToolPage *createPage(QWidget *parent) override;
};

// Suppression d'arrière-plan hors ligne (réseau de neurones exécuté sur l'ordinateur).
class RemoveBgPage : public ToolPage
{
    Q_OBJECT
public:
    explicit RemoveBgPage(QWidget *parent = nullptr);
    ~RemoveBgPage() override;
    void openFiles(const QStringList &files) override;
    bool loadImage(const QString &path);

private:
    QWidget *buildCanvasCard();
    QWidget *buildSettings();
    matting::Model currentModel() const;
    QString currentModelFile() const;
    matting::Refine refineSettings() const;
    matting::Background background() const;
    void refreshEngineState();
    void installRuntime();
    void downloadModel();
    void runModel();
    void scheduleRender();
    void render();
    void setBusy(bool busy, const QString &text = {});
    void paintStroke(const QPointF &from, const QPointF &to, double radius, bool keep);
    void exportImage();
    void copyImage();
    QImage finalImage() const;   // pleine résolution, recadrée si demandé
    void batchProcess();
    void saveSettings() const;

    // Document
    QString m_path;
    QImage m_source;        // pleine résolution
    QImage m_preview;       // réduite pour l'affichage
    QImage m_rawMask;       // prédiction brute, pleine résolution
    QImage m_rawPreview;    // prédiction brute, taille aperçu
    QImage m_edits;         // retouches au pinceau (taille aperçu)
    QVector<QImage> m_undo;
    double m_previewScale = 1.0;
    int m_renderGeneration = 0;
    bool m_busy = false;
    QString m_customModel;

    FileDownload *m_download;
    QTimer *m_renderTimer;
    QFutureWatcher<QImage> *m_renderWatcher;

    // Interface
    MaskCanvas *m_canvas;
    QLabel *m_status;
    QProgressBar *m_progress;
    QPushButton *m_openButton;
    QToolButton *m_compare;
    QToolButton *m_keepBrush;
    QToolButton *m_eraseBrush;
    QSlider *m_brushSize;
    QPushButton *m_undoButton;
    QPushButton *m_resetEdits;

    QComboBox *m_model;
    QLabel *m_modelInfo;
    QPushButton *m_modelButton;
    QLabel *m_runtimeBox;
    QPushButton *m_runtimeButton;
    QSlider *m_hardness;
    QSlider *m_shift;
    QSlider *m_feather;
    QCheckBox *m_mainSubject;
    QCheckBox *m_decontaminate;
    QButtonGroup *m_bgGroup;
    QWidget *m_colorRow;
    QPushButton *m_colorButton;
    QColor m_bgColor = Qt::white;
    QWidget *m_pictureRow;
    QLabel *m_pictureName;
    QImage m_bgPicture;
    QWidget *m_blurRow;
    QSlider *m_blur;
    QComboBox *m_exportFormat;
    QCheckBox *m_crop;
    QPushButton *m_saveButton;
    QPushButton *m_copyButton;
    QPushButton *m_batchButton;
};

} // namespace mt
