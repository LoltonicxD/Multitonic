#pragma once

#include "tools/editor/EditProject.h"
#include "tools/editor/RenderGraph.h"

#include <QDialog>
#include <QTemporaryDir>

#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;

namespace mt {
class ConversionRunner;
}

namespace mt::editor {

// Export du montage en fichier vidéo, avec suivi de progression.
class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    ExportDialog(const EditProject &project, const QString &suggestedName, QWidget *parent = nullptr);
    ~ExportDialog() override;

    ExportSettings settings() const;

protected:
    void reject() override;

private:
    void start();
    void finish(bool ok, const QString &error);
    void updateSummary();
    void detectEncoders();

    EditProject m_project;
    ConversionRunner *m_runner;
    std::unique_ptr<QTemporaryDir> m_work;
    QString m_output;
    QStackedWidget *m_stack;
    QLineEdit *m_file;
    QComboBox *m_resolution, *m_fps, *m_codec, *m_quality, *m_container;
    QCheckBox *m_addToLibrary;
    QLabel *m_summary;
    QProgressBar *m_progress;
    QLabel *m_status;
    QPushButton *m_exportButton, *m_cancelButton, *m_openFolder, *m_play;
};

} // namespace mt::editor
