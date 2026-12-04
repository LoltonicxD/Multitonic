#pragma once

#include "tools/downloader/YtDlp.h"

#include <QPointer>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QRadioButton;
class QTableWidget;

namespace mt {

class FileDownload;

// Onglet « Vidéo et audio » : téléchargement par lien avec yt-dlp.
class VideoPanel : public QWidget
{
    Q_OBJECT
public:
    explicit VideoPanel(QWidget *parent = nullptr);
    ~VideoPanel() override;

    ytdlp::Options options() const;
    void addUrls(const QStringList &urls);

private:
    struct Job
    {
        enum State { Waiting, Running, Done, Failed, Canceled };
        QString url;
        QString title;
        ytdlp::Options options;
        State state = Waiting;
        double progress = 0;
        int part = 0;
        qint64 lastDownloaded = 0;
        QString message;
        QStringList files;
    };

    QWidget *buildSourceCard();
    QWidget *buildOptionsCard();
    QWidget *buildQueueCard();
    void refreshTool();
    void installTool();
    void updateTool();
    void analyze();
    void showInfo(const ytdlp::Info &info);
    void enqueue();
    void runNext();
    void stopAll();
    void updateRow(int row);
    void updateOptionsState();
    void saveOptions() const;
    bool m_loading = true; // réglages en cours de lecture : ne rien enregistrer

    QVector<Job> m_jobs;
    int m_current = -1;
    QPointer<QProcess> m_process;
    QPointer<QProcess> m_infoProcess;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderr;
    FileDownload *m_installer;
    QNetworkAccessManager *m_net;

    // Outil
    QLabel *m_toolStatus;
    QPushButton *m_installButton;
    QPushButton *m_updateButton;

    // Source
    QPlainTextEdit *m_urls;
    QPushButton *m_analyzeButton;
    QWidget *m_infoBox;
    QLabel *m_thumb;
    QLabel *m_infoTitle;
    QLabel *m_infoDetails;

    // Options
    QRadioButton *m_videoMode;
    QRadioButton *m_audioMode;
    QComboBox *m_quality;
    QCheckBox *m_h264;
    QComboBox *m_audioFormat;
    QComboBox *m_audioBitrate;
    QCheckBox *m_playlist;
    QCheckBox *m_thumbnail;
    QCheckBox *m_metadata;
    QCheckBox *m_subtitles;
    QComboBox *m_cookies;
    QLineEdit *m_outputDir;
    QCheckBox *m_addToLibrary;
    QWidget *m_videoOptions;
    QWidget *m_audioOptions;

    // File
    QTableWidget *m_table;
    QPushButton *m_startButton;
    QPushButton *m_stopButton;
    QLabel *m_summary;
};

} // namespace mt
