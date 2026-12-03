#include "app/SettingsPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Ui.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QProcess>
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
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(28, 24, 28, 24);
    v->setSpacing(14);
    v->addLayout(ui::pageHeader(QStringLiteral("settings"), theme::textMuted, tr("Paramètres"),
                                tr("Configurez FFmpeg et l'emplacement de votre dépôt de vidéos.")));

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
    auto *lib = new QGroupBox(tr("DÉPÔT DE VIDÉOS"));
    auto *lv = new QVBoxLayout(lib);
    auto *lh = ui::label(tr("Dossier où sont copiées les vidéos lorsque l'option « Copier dans le dossier du dépôt » est active :"), "Muted");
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
            QSettings().setValue("library/vaultDir", QDir::fromNativeSeparators(dir));
        }
    });
    connect(m_vaultDir, &QLineEdit::editingFinished, this, [this] {
        QSettings().setValue("library/vaultDir", QDir::fromNativeSeparators(m_vaultDir->text().trimmed()));
    });
    connect(vaultOpen, &QPushButton::clicked, this, [this] {
        const QString dir = QDir::fromNativeSeparators(m_vaultDir->text());
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    refresh();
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
    QString vault = QSettings().value("library/vaultDir").toString();
    if (vault.isEmpty())
        vault = QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).filePath("Multitonic");
    m_vaultDir->setText(QDir::toNativeSeparators(vault));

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
