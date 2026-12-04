#pragma once

#include "core/Tool.h"

#include <QColor>
#include <QFutureWatcher>
#include <QImage>
#include <QPointer>
#include <QVector>
#include <atomic>
#include <functional>
#include <memory>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTimer;
class QVBoxLayout;

namespace mt {

// Aperçu : une ou plusieurs images côte à côte, avec légende et damier sous la transparence.
class PreviewStrip : public QWidget
{
    Q_OBJECT
public:
    struct Item
    {
        QString caption;
        QImage image;
    };
    explicit PreviewStrip(QWidget *parent = nullptr);
    void setItems(const QList<Item> &items);
    void setPlaceholder(const QString &text);
    QSize sizeHint() const override { return {640, 360}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<Item> m_items;
    QString m_placeholder;
};

// Base commune des outils d'images par lots : liste de fichiers, aperçu, réglages,
// destination et traitement en arrière-plan.
class ImageBatchPage : public ToolPage
{
    Q_OBJECT
public:
    void openFiles(const QStringList &files) override;
    QStringList files() const;
    // Lance le traitement de toute la liste (bouton principal).
    void start();
    bool isRunning() const { return m_running; }

    // Traite un fichier ; renvoie les fichiers écrits. Appelée hors du fil de l'interface :
    // elle ne doit dépendre que de ce qu'elle a capturé.
    using Job = std::function<QStringList(const QString &input, const QString &outDir, QString *error)>;

signals:
    void batchFinished(const QStringList &outputs);

protected:
    ImageBatchPage(const QString &settingsPrefix, const QString &icon, const QColor &accent,
                   const QString &title, const QString &subtitle, QWidget *parent);
    // À appeler à la fin du constructeur de la classe fille.
    void finishSetup(QWidget *settingsPanel, const QString &startLabel);

    virtual Job makeJob() const = 0;
    // Aperçu du fichier courant (image source réduite à ~1400 px au plus).
    virtual QList<PreviewStrip::Item> buildPreview(const QString &path, const QImage &preview,
                                                   const QSize &originalSize) const = 0;
    virtual QString previewInfo(const QString &path, const QSize &originalSize) const;
    // Filtre les fichiers ajoutés (par défaut : toutes les images).
    virtual QStringList acceptFiles(const QStringList &paths) const;
    virtual QString emptyHint() const;

    void requestPreview();
    QString outputDirFor(const QString &input) const;
    QString currentFile() const;
    QString settingsPrefix() const { return m_prefix; }
    bool m_loading = true; // réglages en cours de lecture : ne rien enregistrer

    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QWidget *buildFileList();
    QWidget *buildPreviewCard();
    QWidget *buildDestination();
    void addFiles(const QStringList &paths);
    void loadPreviewSource();
    void refreshPreview();
    void updateSummary();
    void setItemState(int row, const QString &state, const QString &tooltip, const QColor &color);
    void finish();

    QString m_prefix;
    QString m_icon;
    QColor m_accent;
    QVBoxLayout *m_root;
    QListWidget *m_list;
    QLabel *m_empty;
    PreviewStrip *m_preview;
    QLabel *m_previewInfo;
    QCheckBox *m_sameFolder;
    QLineEdit *m_outputDir;
    QLabel *m_summary;
    QProgressBar *m_progress;
    QPushButton *m_start;
    QPushButton *m_stop;
    QTimer *m_previewTimer;

    QString m_previewPath;
    QImage m_previewImage;
    QSize m_previewOriginal;
    QFutureWatcher<QImage> *m_previewLoader;
    QStringList m_outputs;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    bool m_running = false;
};

} // namespace mt
