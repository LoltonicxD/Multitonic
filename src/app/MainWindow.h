#pragma once

#include <QHash>
#include <QMainWindow>

class QButtonGroup;
class QStackedWidget;
class QToolButton;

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

private:
    QWidget *buildSidebar();
    QToolButton *addNavButton(const QString &text, const QString &icon, int pageIndex);
    void showPage(int index);

    QStackedWidget *m_pages;
    QButtonGroup *m_nav;
    HomePage *m_home;
    SettingsPage *m_settings;
    QHash<QString, int> m_toolIndex;
    QHash<QString, ToolPage *> m_toolPages;
    QToolButton *m_settingsButton = nullptr;
};

} // namespace mt
