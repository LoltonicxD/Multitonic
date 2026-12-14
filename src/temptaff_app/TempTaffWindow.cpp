#include "temptaff_app/TempTaffWindow.h"

#include "app/UpdateButton.h"
#include "core/AppEvents.h"
#include "core/Platform.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "core/Updater.h"
#include "tools/temptaff/Firestore.h"
#include "tools/temptaff/TempTaffTool.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace mt {

// ---------------------------------------------------------------------------
// Fenêtre principale
// ---------------------------------------------------------------------------
TempTaffWindow::TempTaffWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("TempTaff"));
    const bool mobile = platform::isMobile();

    auto *central = new QWidget;
    central->setObjectName(QStringLiteral("PageRoot"));
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Barre du haut : logo, nom, version, état et bouton « Mise à jour », réglages.
    auto *bar = new QFrame;
    bar->setObjectName(QStringLiteral("TempTaffTopBar"));
    bar->setStyleSheet(QStringLiteral("#TempTaffTopBar { background: %1; border-bottom: 1px solid %2; }")
                           .arg(theme::sidebar.name(), theme::border.name()));
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(mobile ? 10 : 20, mobile ? 6 : 10, mobile ? 8 : 16, mobile ? 6 : 10);
    row->setSpacing(mobile ? 6 : 10);
    auto *logo = new QLabel;
    const int logoSize = mobile ? 26 : 32;
    logo->setPixmap(QIcon(QStringLiteral(":/temptaff_app/logo.svg")).pixmap(logoSize, logoSize));
    row->addWidget(logo);
    auto *name = new QLabel(QStringLiteral("TempTaff"));
    name->setStyleSheet(QStringLiteral("font-size: %1pt; font-weight: 800; color: %2;")
                            .arg(mobile ? 14 : 16)
                            .arg(theme::text.name()));
    row->addWidget(name);
    auto *version = ui::label(QStringLiteral("v%1").arg(Updater::currentVersion()), "Muted");
    row->addWidget(version);
    row->addStretch(1);
    // Bouton « Mise à jour » (commun aux applications autonomes) et son état.
    m_update = new UpdateButton(QStringLiteral("TempTaff"), this);
    if (!mobile)
        row->addWidget(m_update->status());
    row->addWidget(m_update->button());
    auto *settings = ui::iconButton(QStringLiteral("settings"), tr("Réglages"));
    row->addWidget(settings);
    root->addWidget(bar);

    if (mobile) {
        // Téléphone : l'état de la mise à jour passe sous la barre (pas la place à côté du bouton).
        auto *statusRow = new QHBoxLayout;
        statusRow->setContentsMargins(10, 6, 10, 0);
        statusRow->addWidget(m_update->status());
        statusRow->addStretch(1);
        root->addLayout(statusRow);
    }

    m_page = new TempTaffPage(central, false);
    root->addWidget(m_page, 1);
    setCentralWidget(central);

    connect(settings, &QPushButton::clicked, this, &TempTaffWindow::showSettings);
    // La page TempTaff renvoie vers les « Paramètres » de Multitonic : ici, nos réglages.
    connect(AppEvents::instance(), &AppEvents::settingsRequested, this, [this](const QString &) { showSettings(); });

    QSettings st;
    if (!restoreGeometry(st.value(QStringLiteral("window/geometry")).toByteArray()))
        resize(1180, 820);
}

void TempTaffWindow::saveWindowState()
{
    QSettings().setValue(QStringLiteral("window/geometry"), saveGeometry());
}

void TempTaffWindow::closeEvent(QCloseEvent *event)
{
    saveWindowState();
    QMainWindow::closeEvent(event);
}

void TempTaffWindow::showSettings()
{
    TempTaffSettingsDialog dialog(this);
    dialog.exec();
}

QPushButton *TempTaffWindow::updateButton() const
{
    return m_update->button();
}

QLabel *TempTaffWindow::updateStatus() const
{
    return m_update->status();
}

// ---------------------------------------------------------------------------
// Réglages
// ---------------------------------------------------------------------------
TempTaffSettingsDialog::TempTaffSettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Réglages de TempTaff"));
    setMinimumWidth(platform::isMobile() ? 0 : 520);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(14);

    // Base Firebase (la même que le site TempTaff par défaut).
    auto *fb = new QGroupBox(tr("BASE FIREBASE"));
    auto *fv = new QVBoxLayout(fb);
    auto *hint = ui::label(tr("Projet Firestore où TempTaff range vos semaines (le même que le site TempTaff). "
                              "Changer de base déconnecte le compte."),
                           "Muted");
    hint->setWordWrap(true);
    fv->addWidget(hint);
    auto *form = new QFormLayout;
    if (platform::isMobile())
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    m_project = new QLineEdit;
    m_project->setPlaceholderText(temptaff::FirebaseConfig{}.projectId);
    m_key = new QLineEdit;
    m_key->setPlaceholderText(QStringLiteral("AIza…"));
    form->addRow(tr("ID du projet"), m_project);
    form->addRow(tr("Clé web (apiKey)"), m_key);
    fv->addLayout(form);
    auto *fbRow = new QHBoxLayout;
    auto *apply = ui::button(tr("Enregistrer"), QStringLiteral("save"), true);
    auto *reset = ui::button(tr("Rétablir la base du site"));
    m_fbStatus = new QLabel;
    fbRow->addWidget(apply);
    fbRow->addWidget(reset);
    fbRow->addWidget(m_fbStatus, 1);
    fv->addLayout(fbRow);
    v->addWidget(fb);

    auto load = [this] {
        const temptaff::FirebaseConfig c = temptaff::loadFirebaseConfig();
        m_project->setText(c.projectId);
        m_key->setText(c.apiKey);
    };
    load();
    auto save = [this, load](const temptaff::FirebaseConfig &c) {
        temptaff::saveFirebaseConfig(c);
        load();
        ui::setPillState(m_fbStatus, "ok", tr("✓  Enregistré"));
        emit AppEvents::instance()->temptaffConfigChanged();
    };
    connect(apply, &QPushButton::clicked, this, [this, save] {
        temptaff::FirebaseConfig c;
        if (!m_project->text().trimmed().isEmpty())
            c.projectId = m_project->text().trimmed();
        if (!m_key->text().trimmed().isEmpty())
            c.apiKey = m_key->text().trimmed();
        save(c);
    });
    connect(reset, &QPushButton::clicked, this, [save] { save(temptaff::FirebaseConfig{}); });

    // Mises à jour
    auto *upBox = new QGroupBox(tr("MISES À JOUR"));
    auto *uv = new QVBoxLayout(upBox);
    m_autoCheck = new QCheckBox(tr("Rechercher les mises à jour au démarrage"));
    m_autoCheck->setChecked(Updater::instance()->autoCheck());
    connect(m_autoCheck, &QCheckBox::toggled, Updater::instance(), &Updater::setAutoCheck);
    uv->addWidget(m_autoCheck);
    auto *upHint = ui::label(tr("Version installée : %1. Les nouvelles versions sont publiées sur GitHub en même temps "
                                "que Multitonic ; le bouton « Mise à jour » en haut de la fenêtre les installe.")
                                 .arg(Updater::currentVersion()),
                             "Muted");
    upHint->setWordWrap(true);
    uv->addWidget(upHint);
    v->addWidget(upBox);

    // Apparence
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
void temptaffapp::importFromMultitonic()
{
    QSettings mine;
    if (mine.value(QStringLiteral("app/importedFromMultitonic"), false).toBool())
        return;
    mine.setValue(QStringLiteral("app/importedFromMultitonic"), true);

    QSettings multitonic(QStringLiteral("Multitonic"), QStringLiteral("Multitonic"));
    for (const QString &group : {QStringLiteral("temptaff"), QStringLiteral("appearance")}) {
        multitonic.beginGroup(group);
        const QStringList keys = multitonic.allKeys();
        for (const QString &key : keys) {
            const QString full = group + QLatin1Char('/') + key;
            if (!mine.contains(full))
                mine.setValue(full, multitonic.value(key));
        }
        multitonic.endGroup();
    }

    // Comptes « sur cet ordinateur » (hors ligne) : on copie leurs fichiers s'ils n'existent pas ici.
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QDir from(QDir(base).absoluteFilePath(QStringLiteral("../Multitonic/temptaff")));
    const QDir to(QDir(base).filePath(QStringLiteral("temptaff")));
    if (!from.exists() || QDir::cleanPath(from.absolutePath()) == QDir::cleanPath(to.absolutePath()))
        return;
    QDir().mkpath(to.absolutePath());
    const QStringList files = from.entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString &f : files) {
        if (!QFile::exists(to.filePath(f)))
            QFile::copy(from.filePath(f), to.filePath(f));
    }
}

} // namespace mt
