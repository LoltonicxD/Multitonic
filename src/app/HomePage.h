#pragma once

#include <QWidget>

class QLabel;

namespace mt {

// Page d'accueil : logo, présentation et accès rapide à chaque outil.
class HomePage : public QWidget
{
    Q_OBJECT
public:
    explicit HomePage(QWidget *parent = nullptr);
    void refreshStatus();

signals:
    void toolActivated(const QString &toolId);
    void settingsRequested();

private:
    QLabel *m_ffmpegPill;
};

} // namespace mt
