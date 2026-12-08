#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QVBoxLayout;

namespace mt {

// Page d'accueil : logo, recherche, favoris et outils rangés par famille.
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
    // Reconstruit la liste des outils (recherche, favoris ou familles).
    void rebuildTools();

    QLabel *m_ffmpegPill;
    QLineEdit *m_search;
    QWidget *m_toolsHost = nullptr;
    QVBoxLayout *m_toolsLayout = nullptr;
};

} // namespace mt
