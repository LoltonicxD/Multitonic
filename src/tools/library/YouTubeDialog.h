#pragma once

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateTimeEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace mt {

namespace youtube {
class Uploader;
}

// Identifiants Google Cloud + connexion au compte YouTube (Paramètres et fenêtre de publication).
class YouTubeAccountWidget : public QWidget
{
    Q_OBJECT
public:
    explicit YouTubeAccountWidget(QWidget *parent = nullptr);
    void refresh();

private:
    QLabel *m_status;
    QLineEdit *m_clientId;
    QLineEdit *m_secret;
    QPushButton *m_connect;
    QPushButton *m_disconnect;
    QLabel *m_help;
};

// Fenêtre « Publier sur YouTube » pour une vidéo du dépôt.
class YouTubeDialog : public QDialog
{
    Q_OBJECT
public:
    YouTubeDialog(const QString &videoPath, const QString &title, const QString &thumbnail,
                  QWidget *parent = nullptr);

signals:
    void published(const QString &videoId);

protected:
    void reject() override;

private:
    void updateState();
    void publish();

    QString m_path;
    youtube::Uploader *m_uploader;
    YouTubeAccountWidget *m_account;
    QLineEdit *m_title;
    QLabel *m_titleCount;
    QPlainTextEdit *m_description;
    QLineEdit *m_tags;
    QComboBox *m_category;
    QComboBox *m_privacy;
    QCheckBox *m_schedule;
    QDateTimeEdit *m_publishAt;
    QRadioButton *m_kidsNo;
    QRadioButton *m_kidsYes;
    QLineEdit *m_thumbnail;
    QLabel *m_thumbPreview;
    QProgressBar *m_progress;
    QLabel *m_statusLabel;
    QLabel *m_result;
    QPushButton *m_publish;
    QPushButton *m_close;
};

} // namespace mt
