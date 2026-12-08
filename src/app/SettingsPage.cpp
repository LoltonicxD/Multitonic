#include "app/SettingsPage.h"

#include "core/AppEvents.h"
#include "core/Download.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Platform.h"
#include "core/SecretStore.h"
#include "core/Ui.h"
#include "core/Updater.h"
#include "tools/document/DocConverter.h"
#include "tools/downloader/YtDlp.h"
#include "tools/library/MediaVault.h"
#include "tools/library/YouTube.h"
#include "tools/library/YouTubeDialog.h"
#include "tools/studio/StudioSettings.h"
#include "tools/temptaff/Firestore.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QUrl>

namespace mt {

namespace {

// Ligne « chemin + Parcourir + Revenir à l'automatique ».
struct PathRow
{
    QHBoxLayout *layout;
    QLineEdit *edit;
    QPushButton *browse;
    QPushButton *reset;
};

PathRow pathRow(const QString &placeholder, const QString &resetTip)
{
    PathRow r;
    r.layout = new QHBoxLayout;
    r.edit = new QLineEdit;
    r.edit->setPlaceholderText(placeholder);
    r.edit->setClearButtonEnabled(true);
    r.browse = ui::button(QObject::tr("Parcourir…"), QStringLiteral("folder"));
    r.reset = ui::iconButton(QStringLiteral("x"), resetTip);
    r.layout->addWidget(r.edit, 1);
    r.layout->addWidget(r.browse);
    r.layout->addWidget(r.reset);
    return r;
}

QLabel *hint(const QString &text)
{
    auto *l = ui::label(text, "Muted");
    l->setWordWrap(true);
    l->setTextFormat(Qt::RichText);
    l->setOpenExternalLinks(true);
    return l;
}

} // namespace

SettingsPage::SettingsPage(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    const bool mobile = platform::isMobile();
    const bool desktop = !mobile; // téléphone : FFmpeg, YouTube, diffusion et dépôt restent sur ordinateur
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(mobile ? 12 : 28, mobile ? 12 : 24, mobile ? 12 : 28, mobile ? 8 : 20);
    outer->setSpacing(mobile ? 10 : 16);
    if (!mobile)
        outer->addLayout(ui::pageHeader(QStringLiteral("settings"), theme::textMuted, tr("Paramètres"),
                                        tr("Vos réglages, rangés par rubrique : apparence, comptes et clés, "
                                           "programmes, dossiers et mises à jour.")));

    m_stack = new QStackedWidget;
    if (mobile) {
        // Téléphone : la rubrique se choisit dans une liste déroulante au-dessus.
        m_navCombo = new QComboBox;
        outer->addWidget(m_navCombo);
        outer->addWidget(m_stack, 1);
        connect(m_navCombo, &QComboBox::currentIndexChanged, m_stack, &QStackedWidget::setCurrentIndex);
    } else {
        auto *body = new QHBoxLayout;
        body->setSpacing(18);
        m_nav = new QListWidget;
        m_nav->setObjectName(QStringLiteral("SettingsNav"));
        m_nav->setFixedWidth(230);
        m_nav->setIconSize(QSize(18, 18));
        m_nav->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        body->addWidget(m_nav, 0, Qt::AlignTop);
        body->addWidget(m_stack, 1);
        outer->addLayout(body, 1);
        connect(m_nav, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    }

    QVBoxLayout *col = addSection(QStringLiteral("appearance"), tr("Apparence"), QStringLiteral("palette"),
                                  tr("Thème, couleur d'accent et taille du texte."));
    col->addWidget(buildAppearance());

    col = addSection(QStringLiteral("accounts"), tr("Comptes et clés"), QStringLiteral("tag"),
                     desktop ? tr("Vos identifiants : YouTube, base TempTaff et clés de diffusion en direct. "
                                  "Les secrets sont chiffrés sur cet ordinateur.")
                             : tr("La base Firebase utilisée par TempTaff."));
    if (desktop) {
        col->addWidget(buildYouTube());
        col->addWidget(buildYouTubeDefaults());
    }
    col->addWidget(buildTempTaff());
    if (desktop)
        col->addWidget(buildStreaming());

    if (desktop) {
        col = addSection(QStringLiteral("programs"), tr("Programmes"), QStringLiteral("terminal"),
                         tr("Programmes externes utilisés par les outils. Laissez vide pour la détection "
                            "automatique, ou indiquez votre propre installation."));
        col->addWidget(buildFfmpeg());
        col->addWidget(buildYtDlp());
        col->addWidget(buildLibreOffice());

        col = addSection(QStringLiteral("folders"), tr("Dossiers"), QStringLiteral("folder"),
                         tr("Où Multitonic range vos médias et ses propres données."));
        col->addWidget(buildVault());
    }

    col = addSection(QStringLiteral("updates"), tr("Mises à jour"), QStringLiteral("refresh"),
                     tr("Version installée et nouvelles versions."));
    col->addWidget(buildUpdates());

    col = addSection(QStringLiteral("about"), tr("À propos"), QStringLiteral("sparkles"), QString());
    col->addWidget(buildAbout());

    if (m_nav) // liste entière visible, sans défilement
        m_nav->setFixedHeight(m_nav->sizeHintForRow(0) * m_nav->count() + 2 * m_nav->frameWidth() + 14);
    const QString last = QSettings().value(QStringLiteral("settings/section")).toString();
    showSection(m_sectionIds.contains(last) ? last : m_sectionIds.first());
    auto remember = [this](int i) {
        if (i >= 0 && i < m_sectionIds.size())
            QSettings().setValue(QStringLiteral("settings/section"), m_sectionIds.at(i));
    };
    connect(m_stack, &QStackedWidget::currentChanged, this, remember);
    refresh();
}

QVBoxLayout *SettingsPage::addSection(const QString &id, const QString &title, const QString &icon,
                                      const QString &subtitle)
{
    const bool mobile = platform::isMobile();
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    platform::enableTouchScrolling(scroll);
    if (mobile)
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(0, 0, mobile ? 0 : 6, 12);
    v->setSpacing(14);
    if (!mobile)
        v->addWidget(ui::label(title, "CategoryTitle"));
    if (!subtitle.isEmpty())
        v->addWidget(hint(subtitle));
    auto *col = new QVBoxLayout;
    col->setSpacing(14);
    v->addLayout(col);
    v->addStretch();
    scroll->setWidget(content);
    m_stack->addWidget(scroll);
    m_sectionIds << id;
    const QIcon ic = icons::icon(icon, theme::textMuted);
    if (m_nav)
        m_nav->addItem(new QListWidgetItem(ic, title));
    if (m_navCombo)
        m_navCombo->addItem(ic, title);
    return col;
}

void SettingsPage::showSection(const QString &id)
{
    const int i = m_sectionIds.indexOf(id);
    if (i < 0)
        return;
    if (m_nav)
        m_nav->setCurrentRow(i);
    if (m_navCombo)
        m_navCombo->setCurrentIndex(i);
    m_stack->setCurrentIndex(i);
}

// ---------------------------------------------------------------------------
// Comptes et clés
// ---------------------------------------------------------------------------
QGroupBox *SettingsPage::buildYouTube()
{
    auto *yt = new QGroupBox(tr("YOUTUBE — IDENTIFIANTS GOOGLE CLOUD"));
    auto *yv = new QVBoxLayout(yt);
    yv->addWidget(hint(tr("Publiez les vidéos du dépôt directement sur votre chaîne. Multitonic utilise vos propres "
                          "identifiants OAuth (ID client et code secret) : rien ne transite par un serveur tiers.")));
    yv->addWidget(new YouTubeAccountWidget);
    auto *ask = new QCheckBox(tr("Proposer la publication sur YouTube après chaque import dans le dépôt"));
    ask->setChecked(askYouTubeOnImport());
    connect(ask, &QCheckBox::toggled, this, [](bool on) { setAskYouTubeOnImport(on); });
    yv->addWidget(ask);
    return yt;
}

QGroupBox *SettingsPage::buildYouTubeDefaults()
{
    auto *box = new QGroupBox(tr("YOUTUBE — VALEURS PAR DÉFAUT DES PUBLICATIONS"));
    auto *form = new QFormLayout(box);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(10);
    QSettings st;
    auto *desc = new QPlainTextEdit(st.value("youtube/defaultDescription").toString());
    desc->setPlaceholderText(tr("Texte ajouté à chaque nouvelle publication (liens, réseaux, signature…)"));
    desc->setMinimumHeight(90);
    desc->setMaximumHeight(140);
    auto *tags = new QLineEdit(st.value("youtube/defaultTags").toString());
    tags->setPlaceholderText(tr("mots-clés séparés par des virgules"));
    auto *privacy = new QComboBox;
    privacy->addItem(tr("Privée"), QStringLiteral("private"));
    privacy->addItem(tr("Non répertoriée"), QStringLiteral("unlisted"));
    privacy->addItem(tr("Publique"), QStringLiteral("public"));
    privacy->setCurrentIndex(qMax(0, privacy->findData(st.value("youtube/privacy", "private").toString())));
    auto *category = new QComboBox;
    for (const auto &c : youtube::categories())
        category->addItem(c.second, c.first);
    category->setCurrentIndex(qMax(0, category->findData(st.value("youtube/category", "22").toString())));
    form->addRow(tr("Description"), desc);
    form->addRow(tr("Mots-clés"), tags);
    form->addRow(tr("Visibilité"), privacy);
    form->addRow(tr("Catégorie"), category);
    connect(desc, &QPlainTextEdit::textChanged, this,
            [desc] { QSettings().setValue("youtube/defaultDescription", desc->toPlainText()); });
    connect(tags, &QLineEdit::textChanged, this,
            [](const QString &t) { QSettings().setValue("youtube/defaultTags", t.trimmed()); });
    connect(privacy, &QComboBox::currentIndexChanged, this,
            [privacy] { QSettings().setValue("youtube/privacy", privacy->currentData()); });
    connect(category, &QComboBox::currentIndexChanged, this,
            [category] { QSettings().setValue("youtube/category", category->currentData()); });
    return box;
}

QGroupBox *SettingsPage::buildTempTaff()
{
    auto *box = new QGroupBox(tr("TEMPTAFF — BASE FIREBASE"));
    auto *v = new QVBoxLayout(box);
    v->addWidget(hint(tr("Projet Firestore où TempTaff range vos semaines (le même que le site TempTaff). "
                         "La clé web <i>apiKey</i> se trouve dans la console Firebase, Paramètres du projet. "
                         "Changer de base déconnecte le compte TempTaff.")));
    auto *form = new QFormLayout;
    if (platform::isMobile())
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    m_fbProject = new QLineEdit;
    m_fbProject->setPlaceholderText(temptaff::FirebaseConfig{}.projectId);
    m_fbKey = new QLineEdit;
    m_fbKey->setPlaceholderText(tr("AIza…"));
    form->addRow(tr("ID du projet"), m_fbProject);
    form->addRow(tr("Clé web (apiKey)"), m_fbKey);
    v->addLayout(form);
    auto *row = new QHBoxLayout;
    auto *apply = ui::button(tr("Enregistrer"), QStringLiteral("save"), true);
    auto *reset = ui::button(tr("Rétablir la base du site"));
    m_fbStatus = new QLabel;
    row->addWidget(apply);
    row->addWidget(reset);
    row->addWidget(m_fbStatus, 1);
    v->addLayout(row);
    auto load = [this] {
        const temptaff::FirebaseConfig c = temptaff::loadFirebaseConfig();
        m_fbProject->setText(c.projectId);
        m_fbKey->setText(c.apiKey);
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
        if (!m_fbProject->text().trimmed().isEmpty())
            c.projectId = m_fbProject->text().trimmed();
        if (!m_fbKey->text().trimmed().isEmpty())
            c.apiKey = m_fbKey->text().trimmed();
        save(c);
    });
    connect(reset, &QPushButton::clicked, this, [save] { save(temptaff::FirebaseConfig{}); });
    return box;
}

QGroupBox *SettingsPage::buildStreaming()
{
    auto *box = new QGroupBox(tr("DIFFUSION EN DIRECT — CLÉS DE FLUX"));
    auto *v = new QVBoxLayout(box);
    v->addWidget(hint(tr("Plateformes et clés de flux du Studio de diffusion (YouTube, Twitch, Facebook, serveur RTMP…). "
                         "Le direct peut partir vers plusieurs plateformes à la fois.")));
    m_streamSummary = new QLabel;
    m_streamSummary->setWordWrap(true);
    m_streamSummary->setTextFormat(Qt::RichText);
    v->addWidget(m_streamSummary);
    auto *edit = ui::button(tr("Modifier les destinations et les clés…"), QStringLiteral("pen"));
    edit->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    v->addWidget(edit);
    connect(edit, &QPushButton::clicked, this, [] { emit AppEvents::instance()->studioStreamSettingsRequested(); });
    return box;
}

void SettingsPage::refreshStreaming()
{
    if (!m_streamSummary)
        return;
    const studio::StudioSettings s = studio::StudioSettings::load();
    QList<studio::StreamDestination> all;
    all << s.stream.primary();
    all.first().enabled = s.stream.primaryEnabled;
    all << s.stream.extraDestinations;
    QStringList lines;
    for (const studio::StreamDestination &d : all) {
        if (d.key.isEmpty() && !d.enabled)
            continue;
        const QString state = d.key.isEmpty() ? tr("aucune clé") : tr("clé enregistrée");
        lines << QStringLiteral("%1 <b>%2</b> — %3%4")
                     .arg(d.enabled ? QStringLiteral("●") : QStringLiteral("○"), d.displayName().toHtmlEscaped(), state,
                          d.enabled ? QString() : tr(" (désactivée)"));
    }
    m_streamSummary->setText(lines.isEmpty() ? tr("Aucune destination configurée.") : lines.join(QStringLiteral("<br>")));
}

// ---------------------------------------------------------------------------
// Programmes
// ---------------------------------------------------------------------------
QGroupBox *SettingsPage::buildFfmpeg()
{
    auto *ff = new QGroupBox(tr("FFMPEG"));
    auto *fv = new QVBoxLayout(ff);
    fv->setSpacing(10);
    m_ffmpegStatus = new QLabel;
    auto *statusRow = new QHBoxLayout;
    statusRow->addWidget(m_ffmpegStatus);
    statusRow->addStretch();
    fv->addLayout(statusRow);
    m_ffmpegVersion = ui::label(QString(), "Muted");
    m_ffmpegVersion->setWordWrap(true);
    m_ffmpegVersion->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fv->addWidget(m_ffmpegVersion);
    fv->addWidget(hint(tr("Utilisé pour lire, convertir, monter et diffuser. Il est cherché à côté de l'application, "
                          "puis dans le PATH. Vous pouvez aussi indiquer le dossier qui contient <b>ffmpeg</b> et "
                          "<b>ffprobe</b> :")));
    PathRow r = pathRow(tr("Détection automatique"), tr("Revenir à la détection automatique"));
    m_ffmpegDir = r.edit;
    fv->addLayout(r.layout);
    auto *download = ui::button(tr("Télécharger FFmpeg"), QStringLiteral("external"));
    download->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    fv->addWidget(download);

    connect(r.browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier contenant ffmpeg"), m_ffmpegDir->text());
        if (!dir.isEmpty())
            applyFfmpegDirectory(dir);
    });
    connect(r.reset, &QPushButton::clicked, this, [this] { applyFfmpegDirectory({}); });
    connect(m_ffmpegDir, &QLineEdit::editingFinished, this, [this] {
        if (QDir::fromNativeSeparators(m_ffmpegDir->text()) != ffmpeg::customDirectory())
            applyFfmpegDirectory(m_ffmpegDir->text());
    });
    connect(download, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://ffmpeg.org/download.html"))); });
    return ff;
}

QGroupBox *SettingsPage::buildYtDlp()
{
    auto *box = new QGroupBox(tr("YT-DLP (TÉLÉCHARGEUR WEB)"));
    auto *v = new QVBoxLayout(box);
    v->setSpacing(10);
    m_ytdlpStatus = new QLabel;
    m_ytdlpStatus->setWordWrap(true);
    v->addWidget(m_ytdlpStatus);
    v->addWidget(hint(tr("Récupère les vidéos de YouTube et d'autres sites. Le Téléchargeur web l'installe et le met "
                         "à jour tout seul ; indiquez un exécutable ici seulement pour utiliser votre propre copie :")));
    PathRow r = pathRow(tr("Détection automatique"), tr("Revenir à la détection automatique"));
    m_ytdlpPath = r.edit;
    v->addLayout(r.layout);
    auto apply = [this](const QString &path) {
        ytdlp::setCustomPath(path);
        refreshPrograms();
    };
    connect(r.browse, &QPushButton::clicked, this, [this, apply] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Exécutable yt-dlp"), m_ytdlpPath->text());
        if (!file.isEmpty())
            apply(file);
    });
    connect(r.reset, &QPushButton::clicked, this, [apply] { apply({}); });
    connect(m_ytdlpPath, &QLineEdit::editingFinished, this, [this, apply] {
        if (QDir::fromNativeSeparators(m_ytdlpPath->text().trimmed()) != ytdlp::customPath())
            apply(m_ytdlpPath->text());
    });
    return box;
}

QGroupBox *SettingsPage::buildLibreOffice()
{
    auto *box = new QGroupBox(tr("LIBREOFFICE (WORD VERS PDF)"));
    auto *v = new QVBoxLayout(box);
    v->setSpacing(10);
    m_officeStatus = new QLabel;
    m_officeStatus->setWordWrap(true);
    v->addWidget(m_officeStatus);
    v->addWidget(hint(tr("Convertit les documents Word, Excel et PowerPoint en PDF (Microsoft Word est aussi utilisé "
                         "s'il est installé). Indiquez <b>soffice</b> si LibreOffice n'est pas trouvé :")));
    PathRow r = pathRow(tr("Détection automatique"), tr("Revenir à la détection automatique"));
    m_officePath = r.edit;
    v->addLayout(r.layout);
    auto apply = [this](const QString &path) {
        docs::setCustomLibreOffice(QDir::fromNativeSeparators(path.trimmed()));
        refreshPrograms();
    };
    connect(r.browse, &QPushButton::clicked, this, [this, apply] {
#ifdef Q_OS_WIN
        const QString filter = tr("LibreOffice (soffice.exe soffice.com)");
#else
        const QString filter = tr("LibreOffice (soffice libreoffice)");
#endif
        const QString file = QFileDialog::getOpenFileName(this, tr("Programme LibreOffice"), m_officePath->text(), filter);
        if (!file.isEmpty())
            apply(file);
    });
    connect(r.reset, &QPushButton::clicked, this, [apply] { apply({}); });
    connect(m_officePath, &QLineEdit::editingFinished, this, [this, apply] {
        if (QDir::fromNativeSeparators(m_officePath->text().trimmed()) != docs::customLibreOffice())
            apply(m_officePath->text());
    });
    return box;
}

void SettingsPage::refreshPrograms()
{
    if (!m_ytdlpPath)
        return;
    m_ytdlpPath->setText(QDir::toNativeSeparators(ytdlp::customPath()));
    const QString yt = ytdlp::executable();
    if (!ytdlp::customPath().isEmpty() && yt != ytdlp::customPath())
        ui::setPillState(m_ytdlpStatus, "warn", tr("●  Le fichier indiqué n'est pas exécutable : détection automatique"));
    else if (yt.isEmpty())
        ui::setPillState(m_ytdlpStatus, "warn", tr("●  Pas encore installé (le Téléchargeur web le fera au premier usage)"));
    else
        ui::setPillState(m_ytdlpStatus, "ok", tr("●  %1").arg(QDir::toNativeSeparators(yt)));

    m_officePath->setText(QDir::toNativeSeparators(docs::customLibreOffice()));
    const QString lo = docs::libreOfficePath();
    if (!lo.isEmpty())
        ui::setPillState(m_officeStatus, "ok", tr("●  %1").arg(QDir::toNativeSeparators(lo)));
    else if (docs::wordAvailable())
        ui::setPillState(m_officeStatus, "ok", tr("●  LibreOffice absent, Microsoft Word sera utilisé"));
    else
        ui::setPillState(m_officeStatus, "warn", tr("●  LibreOffice introuvable (le moteur intégré gère les .docx simples)"));
}

// ---------------------------------------------------------------------------
// Dossiers
// ---------------------------------------------------------------------------
QGroupBox *SettingsPage::buildVault()
{
    auto *lib = new QGroupBox(tr("DÉPÔT DE MÉDIAS"));
    auto *lv = new QVBoxLayout(lib);
    lv->addWidget(hint(tr("Dossier où le dépôt enregistre vos vidéos, images et sons (rangés dans Vidéos, Images et "
                          "Audio). Tout fichier déposé dans ce dossier apparaît automatiquement dans Multitonic :")));
    auto *vaultRow = new QHBoxLayout;
    m_vaultDir = new QLineEdit;
    auto *vaultBrowse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    auto *vaultOpen = ui::iconButton(QStringLiteral("external"), tr("Ouvrir le dossier"));
    vaultRow->addWidget(m_vaultDir, 1);
    vaultRow->addWidget(vaultBrowse);
    vaultRow->addWidget(vaultOpen);
    lv->addLayout(vaultRow);

    auto addInfo = [lv, this](const QString &label, const QString &dir) {
        auto *row = new QHBoxLayout;
        auto *l = ui::label(QStringLiteral("%1 : %2").arg(label, QDir::toNativeSeparators(dir)), "Muted");
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *open = ui::iconButton(QStringLiteral("external"), tr("Ouvrir le dossier"));
        row->addWidget(l, 1);
        row->addWidget(open);
        lv->addLayout(row);
        connect(open, &QPushButton::clicked, this, [dir] {
            QDir().mkpath(dir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
    };
    addInfo(tr("Base de données et miniatures"), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    addInfo(tr("Programmes téléchargés (yt-dlp…)"), toolsDirectory());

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
    return lib;
}

// ---------------------------------------------------------------------------
// À propos
// ---------------------------------------------------------------------------
QGroupBox *SettingsPage::buildAbout()
{
    auto *about = new QGroupBox(tr("MULTITONIC"));
    auto *ah = new QHBoxLayout(about);
    ah->setSpacing(18);
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(64));
    logo->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    ah->addWidget(logo, 0, Qt::AlignTop);
    auto *at = new QVBoxLayout;
    at->addWidget(ui::label(QStringLiteral("Multitonic %1").arg(QStringLiteral(MULTITONIC_VERSION)), "SectionTitle"));
    QString text = tr("Boîte à outils multimédia écrite en C++ avec Qt %1. Les conversions sont assurées par FFmpeg.")
                       .arg(QString::fromLatin1(qVersion()));
    if (platform::isMobile())
        text = tr("Boîte à outils multimédia écrite en C++ avec Qt %1. Version mobile : les outils qui utilisent "
                  "FFmpeg restent disponibles sur ordinateur.")
                   .arg(QString::fromLatin1(qVersion()));
    auto *credits = ui::label(text, "Muted");
    credits->setWordWrap(true);
    at->addWidget(credits);
    QString secrets = secrets::available()
                          ? tr("Vos clés et mots de passe sont chiffrés avec le compte Windows (DPAPI).")
                          : tr("Vos clés et mots de passe restent dans les réglages de votre session.");
    auto *sec = ui::label(secrets, "Muted");
    sec->setWordWrap(true);
    at->addWidget(sec);
    ah->addLayout(at, 1);
    return about;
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
    refreshStreaming();
    if (!m_ffmpegDir) // téléphone : rubriques réservées à l'ordinateur absentes
        return;
    m_vaultDir->setText(QDir::toNativeSeparators(vault::directory()));
    m_ffmpegDir->setText(QDir::toNativeSeparators(ffmpeg::customDirectory()));
    refreshPrograms();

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
