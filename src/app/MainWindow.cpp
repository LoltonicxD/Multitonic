#include "app/MainWindow.h"

#include "app/DesktopOnlyPage.h"
#include "app/HomePage.h"
#include "app/SettingsPage.h"
#include "core/AppEvents.h"
#include "core/Platform.h"
#include "core/ToolRegistry.h"
#include "core/Updater.h"
#include "core/Ui.h"

#include <QButtonGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QScrollArea>
#include <QScreen>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolButton>

namespace mt {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Multitonic"));
    m_mobile = platform::isMobile();
    if (!m_mobile)
        setMinimumSize(1040, 680);

    auto *central = new QWidget;
    m_central = central;

    m_pages = new QStackedWidget;
    m_pages->setObjectName(QStringLiteral("Pages"));
    m_nav = new QButtonGroup(this);
    m_nav->setExclusive(true);

    m_home = new HomePage;
    m_pages->addWidget(m_home);
    for (const auto &tool : ToolRegistry::instance().tools()) {
        ToolPage *page = nullptr;
        QWidget *container = nullptr;
        if (m_mobile && !tool->availableOnMobile()) {
            // Téléphone : l'outil a besoin d'un ordinateur (FFmpeg, yt-dlp…), on l'explique.
            auto *desktopOnly = new DesktopOnlyPage(*tool, m_pages);
            connect(desktopOnly, &DesktopOnlyPage::backRequested, this, &MainWindow::showHome);
            page = desktopOnly;
            container = page;
        } else if (m_mobile) {
            // Téléphone : une page plus large que l'écran défile au lieu d'être coupée.
            page = tool->createPage(nullptr);
            auto *scroll = new QScrollArea(m_pages);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setWidgetResizable(true);
            scroll->setWidget(page);
            container = scroll;
        } else {
            page = tool->createPage(m_pages);
            container = page;
        }
        const int idx = m_pages->addWidget(container);
        m_toolIndex.insert(tool->id(), idx);
        m_toolPages.insert(tool->id(), page);
    }
    m_settings = new SettingsPage;
    m_pages->addWidget(m_settings);

    if (m_mobile) {
        // Téléphone : barre du haut + pages en plein écran, menu latéral par-dessus.
        auto *v = new QVBoxLayout(central);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        v->addWidget(buildMobileBar());
        v->addWidget(m_pages, 1);
        m_scrim = new QWidget(central);
        m_scrim->setObjectName(QStringLiteral("DrawerScrim"));
        m_scrim->setAttribute(Qt::WA_StyledBackground);
        m_scrim->installEventFilter(this);
        m_scrim->hide();
        auto *drawer = new QScrollArea(central);
        drawer->setObjectName(QStringLiteral("Drawer"));
        drawer->setFrameShape(QFrame::NoFrame);
        drawer->setWidgetResizable(true);
        drawer->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        drawer->setWidget(buildSidebar());
        platform::enableTouchScrolling(drawer);
        m_sidebar = drawer;
        m_sidebar->hide();
        central->installEventFilter(this);
        qApp->installEventFilter(this);
    } else {
        auto *h = new QHBoxLayout(central);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(0);
        h->addWidget(buildSidebar());
        h->addWidget(m_pages, 1);
    }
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
    connect(AppEvents::instance(), &AppEvents::filesSentToTool, this,
            [this](const QString &id, const QStringList &files) {
                if (ToolPage *page = m_toolPages.value(id); page && !files.isEmpty())
                    page->openFiles(files);
            });

    // Une mise à jour disponible est signalée sur le bouton Paramètres et dans la barre d'état.
    auto markUpdate = [this] {
        const bool available = Updater::instance()->updateAvailable();
        m_settingsButton->setText(QStringLiteral(" ") + tr("Paramètres") + (available ? QStringLiteral("  ●") : QString()));
        m_settingsButton->setToolTip(available ? tr("Mise à jour %1 disponible").arg(Updater::instance()->latest().version)
                                               : QString());
    };
    markUpdate();
    connect(Updater::instance(), &Updater::checkFinished, this,
            [this, markUpdate](bool available, const QString &, bool) {
                markUpdate();
                if (available)
                    emit AppEvents::instance()->statusMessage(
                        tr("Multitonic %1 est disponible : rendez-vous dans Paramètres pour mettre à jour.")
                            .arg(Updater::instance()->latest().version));
            });

    QSettings st;
    if (m_mobile) {
        // Plein écran : rien à restaurer.
    } else if (!restoreGeometry(st.value("window/geometry").toByteArray())) {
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
        if (!m_mobile || tool->availableOnMobile())
            v->addWidget(addNavButton(tool->name(), tool->iconName(), m_toolIndex.value(tool->id())));
    if (m_mobile) {
        // Téléphone : les outils qui demandent un ordinateur sont regroupés à part.
        v->addSpacing(8);
        v->addWidget(ui::label(tr("SUR ORDINATEUR"), "SidebarSection"));
        for (const auto &tool : ToolRegistry::instance().tools())
            if (!tool->availableOnMobile()) {
                QToolButton *b = addNavButton(tool->name(), tool->iconName(), m_toolIndex.value(tool->id()));
                b->setToolTip(platform::desktopOnlyMessage());
                b->setProperty("desktopOnly", true);
                v->addWidget(b);
            }
    }
    v->addStretch();
    m_settingsButton = addNavButton(tr("Paramètres"), QStringLiteral("settings"), m_pages->indexOf(m_settings));
    v->addWidget(m_settingsButton);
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
    b->setIcon(icons::stateful(icon, theme::textMuted, theme::onAccent));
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
    if (m_mobile) {
        setDrawerOpen(false);
        QString title = QStringLiteral("Multitonic");
        if (m_pages->currentWidget() == m_settings)
            title = tr("Paramètres");
        for (const auto &tool : ToolRegistry::instance().tools())
            if (m_toolIndex.value(tool->id(), -1) == index)
                title = tool->name();
        m_mobileTitle->setText(title);
        m_backButton->setVisible(index != 0);
    }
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

void MainWindow::saveWindowState()
{
    QSettings().setValue("window/geometry", saveGeometry());
}

QWidget *MainWindow::buildMobileBar()
{
    auto *bar = new QFrame;
    bar->setObjectName(QStringLiteral("MobileBar"));
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(6, 6, 12, 6);
    h->setSpacing(4);
    auto makeButton = [](const QString &text, const QString &tip) {
        auto *b = new QToolButton;
        b->setObjectName(QStringLiteral("MobileBarButton"));
        b->setText(text);
        b->setToolTip(tip);
        b->setMinimumSize(48, 48);
        return b;
    };
    auto *menu = makeButton(QStringLiteral("☰"), tr("Menu"));
    m_backButton = makeButton(QStringLiteral("←"), tr("Retour à l'accueil"));
    m_backButton->hide();
    connect(menu, &QToolButton::clicked, this, [this] { setDrawerOpen(!m_sidebar->isVisible()); });
    connect(m_backButton, &QToolButton::clicked, this, &MainWindow::showHome);
    h->addWidget(menu);
    h->addWidget(m_backButton);
    m_mobileTitle = ui::label(QStringLiteral("Multitonic"), "MobileTitle");
    h->addWidget(m_mobileTitle, 1);
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(28));
    h->addWidget(logo);
    return bar;
}

void MainWindow::setDrawerOpen(bool open)
{
    if (!m_sidebar)
        return;
    layoutDrawer();
    m_scrim->setVisible(open);
    m_sidebar->setVisible(open);
    if (open) {
        m_scrim->raise();
        m_sidebar->raise();
    }
}

void MainWindow::layoutDrawer()
{
    if (!m_sidebar || !m_central)
        return;
    const QRect r = m_central->rect();
    m_scrim->setGeometry(r);
    m_sidebar->setGeometry(0, 0, qMin(300, int(r.width() * 0.85)), r.height());
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_mobile)
        return QMainWindow::eventFilter(watched, event);
    if (watched == m_central && event->type() == QEvent::Resize) {
        layoutDrawer();
    } else if (watched == m_scrim && event->type() == QEvent::MouseButtonPress) {
        setDrawerOpen(false);
        return true;
    } else if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
               && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Back) {
        // Bouton « Retour » d'Android : ferme le menu, puis revient à l'accueil, puis quitte.
        // Une boîte de dialogue ouverte garde le comportement normal (elle se ferme).
        if (QApplication::activeModalWidget() || QApplication::activePopupWidget())
            return false;
        const bool canHandle = m_sidebar->isVisible() || m_pages->currentIndex() != 0;
        if (!canHandle)
            return false;
        if (event->type() == QEvent::KeyRelease) {
            if (m_sidebar->isVisible())
                setDrawerOpen(false);
            else
                showHome();
        }
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveWindowState();
    QMainWindow::closeEvent(event);
}

} // namespace mt
