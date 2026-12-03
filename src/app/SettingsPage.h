#pragma once

#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

namespace mt {

class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void refresh();

private:
    void applyFfmpegDirectory(const QString &dir);
    QGroupBox *buildAppearance();
    QGroupBox *buildUpdates();
    void appearanceEdited();
    void refreshUpdateState();

    QComboBox *m_mode;
    QButtonGroup *m_accents;
    QComboBox *m_textSize;
    QCheckBox *m_compact;
    QCheckBox *m_hover;

    QLabel *m_updateStatus;
    QLabel *m_updateNotes;
    QPushButton *m_checkButton;
    QPushButton *m_installButton;
    QProgressBar *m_downloadBar;
    QCheckBox *m_autoCheck;

    QLabel *m_ffmpegStatus;
    QLabel *m_ffmpegVersion;
    QLineEdit *m_ffmpegDir;
    QLineEdit *m_vaultDir;
};

} // namespace mt
