#include "app/SettingsPage.h"
#include "tools/library/MediaVault.h"
#include "tools/library/YouTubeDialog.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Platform.h"
#include "core/Format.h"
#include "core/Updater.h"
#include "core/Ui.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QProcess>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace mt {

SettingsPage::SettingsPage(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    const bool mobile = platform::isMobile();
    platform::enableTouchScrolling(scroll);
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(mobile ? 12 : 28, mobile ? 12 : 24, mobile ? 12 : 28, 24);
    v->setSpacing(14);
    v->addLayout(ui::pageHeader(QStringLiteral("settings"), theme::textMuted, tr("Paramètres"),
                                mobile ? tr("Apparence et mises à jour.")
                                       : tr("Apparence, mises à jour, FFmpeg et emplacement de votre dépôt de médias.")));

    v->addWidget(buildAppearance());
    v->addWidget(buildUpdates());

    // ----- FFmpeg -----
    auto *ff = new QGroupBox(tr("FFMPEG"));
    auto *fv = new QVBoxLayout(ff);
    fv->setSpacing(10);
    auto *statusRow = new QHBoxLayout;
    m_ffmpegStatus = new QLabel;
    statusRow->addWidget(m_ffmpegStatus);
    statusRow->addStretch();
    fv->addLayout(statusRow);
    m_ffmpegVersion = ui::label(QString(), "Muted");
    m_ffmpegVersion->setWordWrap(true);
    m_ffmpegVersion->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fv->addWidget(m_ffmpegVersion);
    auto *help = ui::label(
        tr("Multitonic utilise FFmpeg pour lire les métadonnées, créer les miniatures et convertir. "
           "Il est cherché à côté de l'application, puis dans le PATH. Vous pouvez aussi indiquer "
           "le dossier qui contient <b>ffmpeg</b> et <b>ffprobe</b> :"), "Muted");
    help->setWordWrap(true);
    help->setTextFormat(Qt::RichText);
    fv->addWidget(help);
    auto *dirRow = new QHBoxLayout;
    m_ffmpegDir = new QLineEdit;
    m_ffmpegDir->setPlaceholderText(tr("Détection automatique"));
    auto *browse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    auto *reset = ui::iconButton(QStringLiteral("x"), tr("Revenir à la détection automatique"));
    dirRow->addWidget(m_ffmpegDir, 1);
    dirRow->addWidget(browse);
    dirRow->addWidget(reset);
    fv->addLayout(dirRow);
    auto *download = ui::button(tr("Télécharger FFmpeg"), QStringLiteral("external"));
    download->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    fv->addWidget(download);
    v->addWidget(ff);

    // ----- Dépôt -----
    auto *lib = new QGroupBox(tr("DÉPÔT DE MÉDIAS"));
    auto *lv = new QVBoxLayout(lib);
    auto *lh = ui::label(tr("Dossier où le dépôt enregistre vos vidéos, images et sons (rangés dans Vidéos, Images et "
                            "Audio). Tout fichier déposé dans ce dossier apparaît automatiquement dans Multitonic :"), "Muted");
    lh->setWordWrap(true);
    lv->addWidget(lh);
    auto *vaultRow = new QHBoxLayout;
    m_vaultDir = new QLineEdit;
    auto *vaultBrowse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    auto *vaultOpen = ui::iconButton(QStringLiteral("external"), tr("Ouvrir le dossier"));
    vaultRow->addWidget(m_vaultDir, 1);
    vaultRow->addWidget(vaultBrowse);
    vaultRow->addWidget(vaultOpen);
    lv->addLayout(vaultRow);
    auto *dataHint = ui::label(tr("Base de données et miniatures : %1")
                                   .arg(QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))),
                               "Muted");
    dataHint->setWordWrap(true);
    dataHint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lv->addWidget(dataHint);
    v->addWidget(lib);

    // ----- YouTube -----
    auto *yt = new QGroupBox(tr("PUBLICATION YOUTUBE"));
    auto *yv = new QVBoxLayout(yt);
    auto *ytHint = ui::label(tr("Publiez les vidéos du dépôt directement sur votre chaîne. Multitonic utilise vos propres "
                                "identifiants Google Cloud : rien ne transite par un serveur tiers."), "Muted");
    ytHint->setWordWrap(true);
    yv->addWidget(ytHint);
    yv->addWidget(new YouTubeAccountWidget);
    v->addWidget(yt);

    // ----- À propos -----
    auto *about = new QGroupBox(tr("À PROPOS"));
    auto *ah = new QHBoxLayout(about);
    ah->setSpacing(18);
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(64));
    logo->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    ah->addWidget(logo);
    auto *at = new QVBoxLayout;
    at->addWidget(ui::label(QStringLiteral("Multitonic %1").arg(QStringLiteral(MULTITONIC_VERSION)), "SectionTitle"));
    auto *credits = ui::label(tr("Boîte à outils multimédia écrite en C++ avec Qt %1. "
                                 "Les conversions sont assurées par FFmpeg.").arg(QString::fromLatin1(qVersion())),
                              "Muted");
    credits->setWordWrap(true);
    at->addWidget(credits);
    ah->addLayout(at, 1);
    v->addWidget(about);
    v->addStretch();
    scroll->setWidget(content);

    if (mobile) {
        // Téléphone : FFmpeg, le dépôt de médias et la publication YouTube sont réservés à l'ordinateur.
        ff->hide();
        lib->hide();
        yt->hide();
        credits->setText(tr("Boîte à outils multimédia écrite en C++ avec Qt %1. Version mobile : les outils "
                            "qui utilisent FFmpeg restent disponibles sur ordinateur.")
                             .arg(QString::fromLatin1(qVersion())));
    }

    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier contenant ffmpeg"),
                                                              m_ffmpegDir->text());
        if (!dir.isEmpty())
            applyFfmpegDirectory(dir);
    });
    connect(reset, &QPushButton::clicked, this, [this] { applyFfmpegDirectory({}); });
    connect(m_ffmpegDir, &QLineEdit::editingFinished, this, [this] {
        if (QDir::fromNativeSeparators(m_ffmpegDir->text()) != ffmpeg::customDirectory())
            applyFfmpegDirectory(m_ffmpegDir->text());
    });
    connect(download, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://ffmpeg.org/download.html"))); });
    connect(vaultBrowse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier du dépôt"), m_vaultDir->text());
        if (!dir.isEmpty()) {
            m_vaultDir->setText(QDir::toNativeSeparators(dir));
            vault::setDirectory(dir);
            emit AppEvents::instance()->vaultDirectoryChanged();
        }
    });
    connect(m_vaultDir, &QLineEdit::editingFinished, this, [this] {
        const QString dir = QDir::fromNativeSeparators(m_vaultDir->text().trimmed());
        if (dir.isEmpty() || dir == vault::directory())
            return;
        vault::setDirectory(dir);
        emit AppEvents::instance()->vaultDirectoryChanged();
    });
    connect(AppEvents::instance(), &AppEvents::vaultDirectoryChanged, this,
            [this] { m_vaultDir->setText(QDir::toNativeSeparators(vault::directory())); });
    connect(vaultOpen, &QPushButton::clicked, this, [this] {
        const QString dir = QDir::fromNativeSeparators(m_vaultDir->text());
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    refresh();
}

QGroupBox *SettingsPage::buildAppearance()
{
    const theme::Appearance a = theme::current();
    auto *box = new QGroupBox(tr("APPARENCE"));
    auto *form = new QFormLayout(box);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    if (platform::isMobile())
        form->setRowWrapPolicy(QFormLayout::WrapAllRows); // téléphone : libellés au-dessus des champs

    m_mode = new QComboBox;
    m_mode->addItem(tr("Sombre"), int(theme::Mode::Dark));
    m_mode->addItem(tr("Clair"), int(theme::Mode::Light));
    m_mode->addItem(tr("Comme le système"), int(theme::Mode::System));
    m_mode->setCurrentIndex(m_mode->findData(int(a.mode)));
    m_mode->setMaximumWidth(260);
    form->addRow(tr("Thème"), m_mode);

    // Pastilles de couleur : chaque préréglage est un dégradé à deux teintes.
    auto *swatches = new QWidget;
    auto *sh = new QHBoxLayout(swatches);
    sh->setContentsMargins(0, 0, 0, 0);
    sh->setSpacing(10);
    m_accents = new QButtonGroup(this);
    m_accents->setExclusive(true);
    int i = 0;
    for (const theme::AccentPreset &p : theme::accentPresets()) {
        auto *b = new QPushButton;
        b->setCheckable(true);
        b->setFixedSize(34, 34);
        b->setToolTip(p.label);
        b->setCursor(Qt::PointingHandCursor);
        b->setProperty("accentId", p.id);
        b->setStyleSheet(QStringLiteral(
            "QPushButton { border-radius: 17px; border: 3px solid transparent;"
            " background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %1, stop:1 %2); }"
            "QPushButton:hover { border-color: %3; }"
            "QPushButton:checked { border-color: %4; }")
                             .arg(p.primary.name(), p.secondary.name(), theme::border.name(), theme::text.name()));
        b->setChecked(p.id == a.accent);
        m_accents->addButton(b, i++);
        sh->addWidget(b);
    }
    sh->addStretch();
    form->addRow(tr("Couleur d'accent"), swatches);

    m_textSize = new QComboBox;
    m_textSize->addItem(tr("Petite"), int(theme::TextSize::Small));
    m_textSize->addItem(tr("Normale"), int(theme::TextSize::Normal));
    m_textSize->addItem(tr("Grande"), int(theme::TextSize::Large));
    m_textSize->setCurrentIndex(m_textSize->findData(int(a.textSize)));
    m_textSize->setMaximumWidth(260);
    form->addRow(tr("Taille du texte"), m_textSize);

    m_compact = new QCheckBox(tr("Interface compacte (marges réduites)"));
    m_compact->setChecked(a.compact);
    m_hover = new QCheckBox(tr("Effets de survol sur les cartes"));
    m_hover->setChecked(a.animations);
    form->addRow(QString(), m_compact);
    form->addRow(QString(), m_hover);

    connect(m_mode, &QComboBox::currentIndexChanged, this, &SettingsPage::appearanceEdited);
    connect(m_textSize, &QComboBox::currentIndexChanged, this, &SettingsPage::appearanceEdited);
    connect(m_accents, &QButtonGroup::idClicked, this, &SettingsPage::appearanceEdited);
    connect(m_compact, &QCheckBox::toggled, this, &SettingsPage::appearanceEdited);
    connect(m_hover, &QCheckBox::toggled, this, &SettingsPage::appearanceEdited);
    return box;
}

void SettingsPage::appearanceEdited()
{
    theme::Appearance a;
    a.mode = theme::Mode(m_mode->currentData().toInt());
    if (QAbstractButton *b = m_accents->checkedButton())
        a.accent = b->property("accentId").toString();
    a.textSize = theme::TextSize(m_textSize->currentData().toInt());
    a.compact = m_compact->isChecked();
    a.animations = m_hover->isChecked();
    if (a == theme::current())
        return;
    a.save();
    // La fenêtre est reconstruite (en différé) pour que tout prenne les nouvelles couleurs.
    emit AppEvents::instance()->appearanceChanged();
}

QGroupBox *SettingsPage::buildUpdates()
{
    auto *box = new QGroupBox(tr("MISES À JOUR"));
    auto *v = new QVBoxLayout(box);
    v->setSpacing(10);

    // Téléphone : les boutons passent sous le texte.
    auto *row = new QBoxLayout(platform::isMobile() ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_updateStatus = new QLabel;
    m_updateStatus->setWordWrap(true);
    row->addWidget(m_updateStatus, 1);
    m_checkButton = ui::button(tr("Rechercher une mise à jour"), QStringLiteral("refresh"));
    m_installButton = ui::button(QString(), QStringLiteral("upload"), true);
    row->addWidget(m_checkButton);
    row->addWidget(m_installButton);
    v->addLayout(row);

    m_downloadBar = new QProgressBar;
    m_downloadBar->setMinimumHeight(20);
    m_downloadBar->hide();
    v->addWidget(m_downloadBar);

    m_updateNotes = new QLabel;
    m_updateNotes->setObjectName(QStringLiteral("Muted"));
    m_updateNotes->setTextFormat(Qt::MarkdownText);
    m_updateNotes->setWordWrap(true);
    m_updateNotes->setOpenExternalLinks(true);
    m_updateNotes->hide();
    v->addWidget(m_updateNotes);

    m_autoCheck = new QCheckBox(tr("Vérifier automatiquement au démarrage"));
    m_autoCheck->setChecked(Updater::instance()->autoCheck());
    v->addWidget(m_autoCheck);

    Updater *up = Updater::instance();
    connect(m_autoCheck, &QCheckBox::toggled, up, &Updater::setAutoCheck);
    connect(m_checkButton, &QPushButton::clicked, up, [up] { up->check(false); });
    connect(m_installButton, &QPushButton::clicked, this, [this, up] {
        if (up->isDownloading()) {
            up->cancelDownload();
            return;
        }
        up->downloadAndInstall();
        refreshUpdateState();
    });
    connect(up, &Updater::checkStarted, this, &SettingsPage::refreshUpdateState);
    connect(up, &Updater::checkFinished, this, [this](bool, const QString &error, bool) {
        refreshUpdateState();
        if (!error.isEmpty())
            ui::setPillState(m_updateStatus, "warn", error);
    });
    connect(up, &Updater::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_downloadBar->show();
        m_downloadBar->setRange(0, total > 0 ? 1000 : 0);
        if (total > 0)
            m_downloadBar->setValue(int(received * 1000 / total));
        m_downloadBar->setFormat(tr("Téléchargement… %1 / %2").arg(fmt::size(received), fmt::size(total)));
    });
    connect(up, &Updater::downloadFinished, this, [this](bool ok, const QString &error) {
        m_downloadBar->hide();
        refreshUpdateState();
        if (!ok)
            ui::setPillState(m_updateStatus, "error", error);
        else if (Updater::instance()->canInstallAutomatically())
            ui::setPillState(m_updateStatus, "ok", tr("Installation en cours, Multitonic va redémarrer…"));
    });
    refreshUpdateState();
    return box;
}

void SettingsPage::refreshUpdateState()
{
    Updater *up = Updater::instance();
    const Updater::Release r = up->latest();
    m_checkButton->setEnabled(!up->isChecking() && !up->isDownloading());
    if (up->isChecking()) {
        ui::setPillState(m_updateStatus, "warn", tr("Recherche en cours…"));
    } else if (up->updateAvailable()) {
        ui::setPillState(m_updateStatus, "ok",
                         tr("●  Version %1 disponible (vous avez la %2)").arg(r.version, Updater::currentVersion()));
    } else if (!r.version.isEmpty()) {
        ui::setPillState(m_updateStatus, "ok", tr("✓  Multitonic est à jour (version %1)").arg(Updater::currentVersion()));
    } else {
        const QDateTime last = QSettings().value("updates/lastCheck").toDateTime();
        ui::setPillState(m_updateStatus, "warn",
                         tr("Version %1").arg(Updater::currentVersion())
                             + (last.isValid() ? tr(" · dernière vérification : %1").arg(QLocale().toString(last, QLocale::ShortFormat))
                                               : QString()));
    }
    m_installButton->setVisible(up->updateAvailable());
    if (up->isDownloading())
        m_installButton->setText(tr("Annuler"));
    else if (up->canInstallAutomatically())
        m_installButton->setText(tr("Mettre à jour vers %1").arg(r.version));
    else
        m_installButton->setText(tr("Télécharger la version %1").arg(r.version));
    m_updateNotes->setVisible(up->updateAvailable() && !r.notes.isEmpty());
    m_updateNotes->setText(tr("**Nouveautés de la version %1**\n\n%2").arg(r.version, r.notes));
}

void SettingsPage::applyFfmpegDirectory(const QString &dir)
{
    ffmpeg::setCustomDirectory(QDir::fromNativeSeparators(dir.trimmed()));
    refresh();
    emit AppEvents::instance()->ffmpegConfigurationChanged();
}

void SettingsPage::refresh()
{
    m_ffmpegDir->setText(QDir::toNativeSeparators(ffmpeg::customDirectory()));
    m_vaultDir->setText(QDir::toNativeSeparators(vault::directory()));
    if (!platform::canRunExternalTools())
        return;

    const QString exe = ffmpeg::ffmpegPath();
    if (!ffmpeg::isAvailable()) {
        ui::setPillState(m_ffmpegStatus, "error", tr("●  FFmpeg ou FFprobe introuvable"));
        m_ffmpegVersion->setText(tr("Installez FFmpeg puis relancez la détection, ou indiquez son dossier ci-dessous."));
        return;
    }
    ui::setPillState(m_ffmpegStatus, "ok", tr("●  FFmpeg détecté"));
    m_ffmpegVersion->setText(QDir::toNativeSeparators(exe));
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, exe] {
        const QString first = QString::fromUtf8(p->readAllStandardOutput()).section('\n', 0, 0).trimmed();
        p->deleteLater();
        m_ffmpegVersion->setText(first + QStringLiteral("\n") + QDir::toNativeSeparators(exe));
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(exe, {"-hide_banner", "-version"});
}

} // namespace mt
