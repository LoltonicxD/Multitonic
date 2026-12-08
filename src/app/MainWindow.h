#pragma once

#include <QHash>
#include <QMainWindow>

class QButtonGroup;
class QLabel;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

namespace mt {

class HomePage;
class SettingsPage;
class ToolPage;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    void showHome();
    void showTool(const QString &toolId);
    void showSettings();
    void saveWindowState();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildSidebar();
    QToolButton *addNavButton(const QString &text, const QString &icon, int pageIndex);
    void showPage(int index);
    void rebuildFavorites();
    // Téléphone : barre du haut (menu, titre) et menu latéral escamotable.
    QWidget *buildMobileBar();
    void setDrawerOpen(bool open);
    void layoutDrawer();

    QStackedWidget *m_pages;
    QButtonGroup *m_nav;
    HomePage *m_home;
    SettingsPage *m_settings;
    QHash<QString, int> m_toolIndex;
    QHash<QString, ToolPage *> m_toolPages;
    QToolButton *m_settingsButton = nullptr;
    bool m_mobile = false;
    QWidget *m_central = nullptr;
    QWidget *m_sidebar = nullptr;
    QWidget *m_scrim = nullptr;
    QLabel *m_mobileTitle = nullptr;
    QToolButton *m_backButton = nullptr;
    QWidget *m_favorites = nullptr;
    QVBoxLayout *m_favoritesLayout = nullptr;
};

} // namespace mt
