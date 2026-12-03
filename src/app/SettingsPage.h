#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;

namespace mt {

class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void refresh();

private:
    void applyFfmpegDirectory(const QString &dir);

    QLabel *m_ffmpegStatus;
    QLabel *m_ffmpegVersion;
    QLineEdit *m_ffmpegDir;
    QLineEdit *m_vaultDir;
};

} // namespace mt
