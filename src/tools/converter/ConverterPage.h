#pragma once

#include "core/MediaInfo.h"
#include "core/Tool.h"
#include "tools/converter/ConversionSettings.h"

#include <QSet>
#include <QVector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QWidget;

namespace mt {

class ConversionRunner;
class ProcessPool;

class ConverterPage : public ToolPage
{
    Q_OBJECT
public:
    explicit ConverterPage(QWidget *parent = nullptr);

    void openFiles(const QStringList &files) override;
    ConversionSettings settings() const;
    void applySettings(const ConversionSettings &s);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    struct Job
    {
        enum State { Waiting, Probing, Running, Done, Failed, Canceled };
        QString input;
        QString output;
        MediaInfo info;
        State state = Probing;
        double progress = 0;
        QString message;
    };

    QWidget *buildQueuePanel();
    QWidget *buildSettingsPanel();
    void addFiles(const QStringList &files);
    void removeSelected();
    void clearQueue();
    void updateRow(int row);
    void refreshAll();
    void onSettingsChanged();
    void applyPreset(int index);
    void updateEnabledState();
    void updateCommandPreview();
    void detectEncoders();
    void setRunning(bool running);
    void startQueue();
    void stopQueue();
    void runNext();
    QString outputPathFor(const Job &job, const QSet<QString> &reserved) const;
    QString outputDirectory() const;
    int currentRow() const;

    QVector<Job> m_jobs;
    ProcessPool *m_probes;
    ConversionRunner *m_runner;
    int m_currentJob = -1;
    bool m_running = false;
    bool m_applyingPreset = false;

    // File d'attente
    QTableWidget *m_table;
    QPushButton *m_startButton;
    QPushButton *m_stopButton;
    QPushButton *m_removeButton;
    QPushButton *m_clearButton;
    QLabel *m_summary;
    QWidget *m_emptyHint;

    // Réglages
    QWidget *m_settingsPanel;
    QComboBox *m_preset;
    QComboBox *m_container;
    QComboBox *m_videoCodec;
    QComboBox *m_quality;
    QDoubleSpinBox *m_targetSize;
    QComboBox *m_speed;
    QComboBox *m_resolution;
    QSpinBox *m_customWidth;
    QSpinBox *m_customHeight;
    QWidget *m_customSizeRow;
    QComboBox *m_scan;
    QComboBox *m_fps;
    QDoubleSpinBox *m_customFps;
    QComboBox *m_fpsMethod;
    QLabel *m_fpsHint;
    QComboBox *m_audioCodec;
    QComboBox *m_audioBitrate;
    QCheckBox *m_sameFolder;
    QCheckBox *m_addToLibrary;
    QPushButton *m_openOutput;
    QLineEdit *m_outputDir;
    QPushButton *m_browseOutput;
    QLabel *m_warnings;
    QPlainTextEdit *m_command;
};

} // namespace mt
