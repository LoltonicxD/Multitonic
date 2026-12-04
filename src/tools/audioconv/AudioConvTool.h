#pragma once

#include "core/MediaInfo.h"
#include "core/Tool.h"
#include "tools/audioconv/AudioConvSettings.h"

#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace mt {

class ConversionRunner;
class ProcessPool;

class AudioConvTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("audioconv"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("utilities/audio-convert"); }
    QColor accentColor() const override { return QColor(0x34, 0xD3, 0x99); }
    ToolPage *createPage(QWidget *parent) override;
};

// Conversion audio par lots : MP3, AAC, Opus, FLAC, WAV… à partir de fichiers audio ou vidéo.
class AudioConvPage : public ToolPage
{
    Q_OBJECT
public:
    explicit AudioConvPage(QWidget *parent = nullptr);
    void openFiles(const QStringList &files) override;
    audioconv::Settings settings() const;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    struct Job
    {
        enum State { Probing, Waiting, Running, Done, Failed, Canceled };
        QString input;
        QString output;
        MediaInfo info;
        State state = Probing;
        double progress = 0;
        QString message;
        int runner = -1;
    };

    QWidget *buildQueue();
    QWidget *buildSettings();
    void addFiles(const QStringList &paths);
    void updateRow(int row);
    void updateSummary();
    void updateSettingsState();
    void saveSettings() const;
    bool m_loading = true; // réglages en cours de lecture : ne rien enregistrer
    void start();
    void stop();
    void schedule();
    QString outputDir() const;

    QVector<Job> m_jobs;
    ProcessPool *m_probes;
    QVector<ConversionRunner *> m_runners;
    QVector<int> m_runnerJob;
    bool m_running = false;

    QTableWidget *m_table;
    QWidget *m_emptyHint;
    QLabel *m_summary;
    QPushButton *m_startButton;
    QPushButton *m_stopButton;

    QComboBox *m_format;
    QComboBox *m_bitrate;
    QLabel *m_bitrateLabel;
    QComboBox *m_bitDepth;
    QLabel *m_bitDepthLabel;
    QComboBox *m_sampleRate;
    QComboBox *m_channels;
    QCheckBox *m_normalize;
    QCheckBox *m_metadata;
    QCheckBox *m_cover;
    QCheckBox *m_sameFolder;
    QLineEdit *m_outputDir;
    QLabel *m_hint;
};

} // namespace mt
