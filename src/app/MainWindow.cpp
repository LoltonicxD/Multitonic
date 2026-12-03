#include "app/MainWindow.h"

#include "app/HomePage.h"
#include "app/SettingsPage.h"
#include "core/AppEvents.h"
#include "core/ToolRegistry.h"
#include "core/Ui.h"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QScreen>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolButton>

namespace mt {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Multitonic"));
    setMinimumSize(1040, 680);

    auto *central = new QWidget;
    auto *h = new QHBoxLayout(central);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);

    m_pages = new QStackedWidget;
    m_pages->setObjectName(QStringLiteral("Pages"));
    m_nav = new QButtonGroup(this);
    m_nav->setExclusive(true);

    m_home = new HomePage;
    m_pages->addWidget(m_home);
    for (const auto &tool : ToolRegistry::instance().tools()) {
        ToolPage *page = tool->createPage(m_pages);
        const int idx = m_pages->addWidget(page);
        m_toolIndex.insert(tool->id(), idx);
        m_toolPages.insert(tool->id(), page);
    }
    m_settings = new SettingsPage;
    m_pages->addWidget(m_settings);

    h->addWidget(buildSidebar());
    h->addWidget(m_pages, 1);
    setCentralWidget(central);

    statusBar()->setSizeGripEnabled(false);
    statusBar()->hide();

    connect(m_home, &HomePage::toolActivated, this, &MainWindow::showTool);
    connect(AppEvents::instance(), &AppEvents::openToolRequested, this,
            [this](const QString &id, const QStringList &files) {
                showTool(id);
                if (ToolPage *page = m_toolPages.value(id); page && !files.isEmpty())
                    page->openFiles(files);
            });
    connect(AppEvents::instance(), &AppEvents::statusMessage, this, [this](const QString &msg) {
        statusBar()->show();
        statusBar()->showMessage(msg, 6000);
    });
    connect(statusBar(), &QStatusBar::messageChanged, this, [this](const QString &msg) {
        if (msg.isEmpty())
            statusBar()->hide();
    });
    connect(AppEvents::instance(), &AppEvents::ffmpegConfigurationChanged, m_home, &HomePage::refreshStatus);

    QSettings st;
    if (!restoreGeometry(st.value("window/geometry").toByteArray())) {
        resize(1320, 840);
        if (const QScreen *screen = this->screen())
            move(screen->availableGeometry().center() - rect().center());
    }
    const QString last = st.value("window/lastTool").toString();
    if (m_toolIndex.contains(last))
        showTool(last);
    else
        showHome();
}

QWidget *MainWindow::buildSidebar()
{
    auto *side = new QFrame;
    side->setObjectName(QStringLiteral("Sidebar"));
    side->setFixedWidth(264);
    auto *v = new QVBoxLayout(side);
    v->setContentsMargins(14, 18, 14, 14);
    v->setSpacing(4);

    auto *brand = new QHBoxLayout;
    brand->setSpacing(10);
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(36));
    brand->addWidget(logo);
    brand->addWidget(ui::label(QStringLiteral("Multitonic"), "SidebarBrand"));
    brand->addStretch();
    v->addLayout(brand);
    v->addSpacing(18);

    v->addWidget(addNavButton(tr("Accueil"), QStringLiteral("home"), 0));
    v->addWidget(ui::label(tr("OUTILS"), "SidebarSection"));
    for (const auto &tool : ToolRegistry::instance().tools())
        v->addWidget(addNavButton(tool->name(), tool->iconName(), m_toolIndex.value(tool->id())));
    v->addStretch();
    v->addWidget(addNavButton(tr("Paramètres"), QStringLiteral("settings"), m_pages->indexOf(m_settings)));
    v->addSpacing(8);
    auto *version = ui::label(tr("Version %1").arg(QStringLiteral(MULTITONIC_VERSION)), "SidebarVersion");
    version->setContentsMargins(12, 0, 0, 0);
    v->addWidget(version);
    return side;
}

QToolButton *MainWindow::addNavButton(const QString &text, const QString &icon, int pageIndex)
{
    auto *b = new QToolButton;
    b->setObjectName(QStringLiteral("NavButton"));
    b->setText(QStringLiteral(" ") + text);
    b->setIcon(icons::stateful(icon, theme::textMuted, Qt::white));
    b->setIconSize(QSize(18, 18));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setCheckable(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_nav->addButton(b, pageIndex);
    connect(b, &QToolButton::clicked, this, [this, pageIndex] { showPage(pageIndex); });
    return b;
}

void MainWindow::showPage(int index)
{
    m_pages->setCurrentIndex(index);
    if (QAbstractButton *b = m_nav->button(index))
        b->setChecked(true);
    if (m_pages->currentWidget() == m_settings)
        m_settings->refresh();
    if (m_pages->currentWidget() == m_home)
        m_home->refreshStatus();
    QString toolId;
    for (auto it = m_toolIndex.cbegin(); it != m_toolIndex.cend(); ++it)
        if (it.value() == index)
            toolId = it.key();
    QSettings().setValue("window/lastTool", toolId);
}

void MainWindow::showHome()
{
    showPage(0);
}

void MainWindow::showTool(const QString &toolId)
{
    if (m_toolIndex.contains(toolId))
        showPage(m_toolIndex.value(toolId));
}

void MainWindow::showSettings()
{
    showPage(m_pages->indexOf(m_settings));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings().setValue("window/geometry", saveGeometry());
    QMainWindow::closeEvent(event);
}

} // namespace mt
