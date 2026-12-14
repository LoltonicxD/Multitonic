#include "regie_app/RegieWindow.h"

#include "app/UpdateButton.h"
#include "core/AppEvents.h"
#include "core/Platform.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "core/Updater.h"
#include "tools/regie/RegieTool.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

namespace mt {

RegieWindow::RegieWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("Régie Chauny"));
    const bool mobile = platform::isMobile();

    auto *central = new QWidget;
    central->setObjectName(QStringLiteral("PageRoot"));
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Barre du haut : logo de la salle, nom, version, état et bouton « Mise à jour », réglages.
    auto *bar = new QFrame;
    bar->setObjectName(QStringLiteral("RegieTopBar"));
    bar->setStyleSheet(QStringLiteral("#RegieTopBar { background: %1; border-bottom: 1px solid %2; }")
                           .arg(theme::sidebar.name(), theme::border.name()));
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(mobile ? 10 : 20, mobile ? 6 : 10, mobile ? 8 : 16, mobile ? 6 : 10);
    row->setSpacing(mobile ? 6 : 10);
    auto *logo = new QLabel;
    const int logoSize = mobile ? 28 : 34;
    logo->setPixmap(QIcon(QStringLiteral(":/web/regie-chauny/chauny.png")).pixmap(logoSize, logoSize));
    row->addWidget(logo);
    auto *name = new QLabel(mobile ? tr("Régie Chauny") : tr("Régie Chauny — Spectacle / Régie"));
    name->setStyleSheet(QStringLiteral("font-size: %1pt; font-weight: 800; color: #e67e22; letter-spacing: 1px;")
                            .arg(mobile ? 13 : 15));
    row->addWidget(name);
    if (!mobile)
        row->addWidget(ui::label(QStringLiteral("v%1").arg(Updater::currentVersion()), "Muted"));
    row->addStretch(1);
    m_update = new UpdateButton(tr("Régie Chauny"), this);
    if (!mobile)
        row->addWidget(m_update->status());
    row->addWidget(m_update->button());
    auto *settings = ui::iconButton(QStringLiteral("settings"), tr("Réglages"));
    row->addWidget(settings);
    root->addWidget(bar);

    if (mobile) {
        auto *statusRow = new QHBoxLayout;
        statusRow->setContentsMargins(10, 6, 10, 0);
        statusRow->addWidget(m_update->status());
        statusRow->addStretch(1);
        root->addLayout(statusRow);
    }

    m_page = new RegiePage(central, false);
    root->addWidget(m_page, 1);
    setCentralWidget(central);

    connect(settings, &QPushButton::clicked, this, &RegieWindow::showSettings);
    connect(AppEvents::instance(), &AppEvents::settingsRequested, this, [this](const QString &) { showSettings(); });

    QSettings st;
    if (!restoreGeometry(st.value(QStringLiteral("window/geometry")).toByteArray()))
        resize(1220, 840);
}

void RegieWindow::saveWindowState()
{
    QSettings().setValue(QStringLiteral("window/geometry"), saveGeometry());
}

void RegieWindow::closeEvent(QCloseEvent *event)
{
    saveWindowState();
    QMainWindow::closeEvent(event);
}

void RegieWindow::showSettings()
{
    RegieSettingsDialog dialog(this);
    dialog.exec();
}

// ---------------------------------------------------------------------------
// Réglages
// ---------------------------------------------------------------------------
RegieSettingsDialog::RegieSettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Réglages de Régie Chauny"));
    setMinimumWidth(platform::isMobile() ? 0 : 480);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(14);

    auto *upBox = new QGroupBox(tr("MISES À JOUR"));
    auto *uv = new QVBoxLayout(upBox);
    m_autoCheck = new QCheckBox(tr("Rechercher les mises à jour au démarrage"));
    m_autoCheck->setChecked(Updater::instance()->autoCheck());
    connect(m_autoCheck, &QCheckBox::toggled, Updater::instance(), &Updater::setAutoCheck);
    uv->addWidget(m_autoCheck);
    auto *upHint = ui::label(tr("Version installée : %1. Chaque nouvelle version (patch note) est publiée sur GitHub "
                                "en même temps que Multitonic ; le bouton « Mise à jour » en haut de la fenêtre "
                                "affiche les nouveautés puis l'installe. La base de données (gélatines, stock, "
                                "planning) est mise à jour avec l'application.")
                                 .arg(Updater::currentVersion()),
                             "Muted");
    upHint->setWordWrap(true);
    uv->addWidget(upHint);
    v->addWidget(upBox);

    auto *look = new QGroupBox(tr("APPARENCE"));
    auto *lf = new QFormLayout(look);
    m_mode = new QComboBox;
    m_mode->addItem(tr("Sombre"), int(theme::Mode::Dark));
    m_mode->addItem(tr("Clair"), int(theme::Mode::Light));
    m_mode->addItem(tr("Comme le système"), int(theme::Mode::System));
    m_mode->setCurrentIndex(qMax(0, m_mode->findData(int(theme::Appearance::load().mode))));
    lf->addRow(tr("Thème"), m_mode);
    v->addWidget(look);
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this] {
        theme::Appearance a = theme::Appearance::load();
        a.mode = theme::Mode(m_mode->currentData().toInt());
        if (a == theme::Appearance::load())
            return;
        a.save();
        // La fenêtre est reconstruite (main.cpp) : on ferme d'abord la boîte de dialogue.
        accept();
        emit AppEvents::instance()->appearanceChanged();
    });

    v->addStretch(1);
    auto *buttons = new QDialogButtonBox;
    auto *close = buttons->addButton(tr("Fermer"), QDialogButtonBox::RejectRole);
    close->setCursor(Qt::PointingHandCursor);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(buttons);
}

// ---------------------------------------------------------------------------
// Reprise des réglages de Multitonic
// ---------------------------------------------------------------------------
void regieapp::importFromMultitonic()
{
    QSettings mine;
    if (mine.value(QStringLiteral("app/importedFromMultitonic"), false).toBool())
        return;
    mine.setValue(QStringLiteral("app/importedFromMultitonic"), true);

    QSettings multitonic(QStringLiteral("Multitonic"), QStringLiteral("Multitonic"));
    for (const QString &group : {QStringLiteral("regie"), QStringLiteral("appearance")}) {
        multitonic.beginGroup(group);
        const QStringList keys = multitonic.allKeys();
        for (const QString &key : keys) {
            const QString full = group + QLatin1Char('/') + key;
            if (!mine.contains(full))
                mine.setValue(full, multitonic.value(key));
        }
        multitonic.endGroup();
    }
}

} // namespace mt
