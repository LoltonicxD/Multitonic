#include "tools/editor/ExportDialog.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/converter/ConversionRunner.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

namespace mt::editor {

ExportDialog::ExportDialog(const EditProject &project, const QString &suggestedName, QWidget *parent)
    : QDialog(parent), m_project(project), m_runner(new ConversionRunner(this))
{
    setWindowTitle(tr("Exporter la vidéo"));
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 18);
    root->setSpacing(14);
    root->addLayout(ui::pageHeader(QStringLiteral("download"), theme::accentAlt, tr("Exporter"),
                                   tr("Le montage est rendu en un seul fichier vidéo par FFmpeg.")));

    m_stack = new QStackedWidget;
    root->addWidget(m_stack);

    // ----- Réglages -----
    auto *settingsPage = new QWidget;
    auto *form = new QFormLayout(settingsPage);
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(10);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    QSettings st;
    auto *fileRow = new QHBoxLayout;
    m_file = new QLineEdit;
    const QString dir = st.value("editor/exportDir", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).toString();
    const QString container = st.value("editor/exportContainer", "mp4").toString();
    m_file->setText(QDir(dir).filePath(suggestedName + '.' + container));
    auto *browse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    fileRow->addWidget(m_file, 1);
    fileRow->addWidget(browse);
    form->addRow(tr("Fichier"), fileRow);

    m_resolution = new QComboBox;
    for (const int h : {720, 1080, 1440, 2160}) {
        const QSize s = m_project.frameSize(h);
        const QString name = h == 2160 ? QStringLiteral("4K") : QStringLiteral("%1p").arg(h);
        m_resolution->addItem(QStringLiteral("%1 — %2 × %3").arg(name).arg(s.width()).arg(s.height()), h);
    }
    m_resolution->setCurrentIndex(std::max(0, m_resolution->findData(st.value("editor/exportHeight", 1080).toInt())));
    form->addRow(tr("Résolution"), m_resolution);

    m_fps = new QComboBox;
    m_fps->addItem(tr("Comme le projet (%1 i/s)").arg(fmt::rate(m_project.fps)), 0.0);
    for (const double f : {24.0, 25.0, 30.0, 50.0, 60.0})
        m_fps->addItem(QStringLiteral("%1 i/s").arg(fmt::rate(f)), f);
    form->addRow(tr("Cadence"), m_fps);

    m_codec = new QComboBox;
    m_codec->addItem(tr("H.264 — compatible partout"), "libx264");
    m_codec->addItem(tr("H.265 / HEVC — fichier plus léger"), "libx265");
    m_codec->addItem(tr("H.264 NVIDIA (NVENC) — rapide"), "h264_nvenc");
    m_codec->setCurrentIndex(std::max(0, m_codec->findData(st.value("editor/exportCodec", "libx264").toString())));
    form->addRow(tr("Codec"), m_codec);

    m_quality = new QComboBox;
    m_quality->addItem(tr("Maximale"), int(ExportSettings::Quality::Maximum));
    m_quality->addItem(tr("Haute (recommandée)"), int(ExportSettings::Quality::High));
    m_quality->addItem(tr("Équilibrée"), int(ExportSettings::Quality::Balanced));
    m_quality->addItem(tr("Compacte"), int(ExportSettings::Quality::Compact));
    m_quality->setCurrentIndex(std::max(0, m_quality->findData(st.value("editor/exportQuality", 1).toInt())));
    form->addRow(tr("Qualité"), m_quality);

    m_container = new QComboBox;
    m_container->addItem(QStringLiteral("MP4"), "mp4");
    m_container->addItem(QStringLiteral("MOV"), "mov");
    m_container->addItem(QStringLiteral("MKV"), "mkv");
    m_container->setCurrentIndex(std::max(0, m_container->findData(container)));
    form->addRow(tr("Format"), m_container);

    m_addToLibrary = new QCheckBox(tr("Ajouter la vidéo au dépôt de médias"));
    m_addToLibrary->setChecked(st.value("editor/exportToLibrary", true).toBool());
    form->addRow(QString(), m_addToLibrary);
    m_summary = ui::label(QString(), "Muted");
    m_summary->setWordWrap(true);
    form->addRow(QString(), m_summary);
    m_stack->addWidget(settingsPage);

    // ----- Progression -----
    auto *progressPage = new QWidget;
    auto *pv = new QVBoxLayout(progressPage);
    pv->setContentsMargins(0, 10, 0, 10);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(10);
    m_status = ui::label(QString());
    m_status->setWordWrap(true);
    pv->addWidget(m_status);
    pv->addWidget(m_progress);
    pv->addStretch();
    m_stack->addWidget(progressPage);

    // ----- Boutons -----
    auto *buttons = new QHBoxLayout;
    m_openFolder = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    m_play = ui::button(tr("Lire"), QStringLiteral("play"));
    m_openFolder->hide();
    m_play->hide();
    buttons->addWidget(m_openFolder);
    buttons->addWidget(m_play);
    buttons->addStretch();
    m_cancelButton = ui::button(tr("Annuler"));
    m_exportButton = ui::button(tr("Exporter"), QStringLiteral("download"), true);
    buttons->addWidget(m_cancelButton);
    buttons->addWidget(m_exportButton);
    root->addLayout(buttons);

    connect(browse, &QPushButton::clicked, this, [this] {
        const QString ext = m_container->currentData().toString();
        const QString f = QFileDialog::getSaveFileName(this, tr("Exporter la vidéo"), m_file->text(),
                                                       tr("Vidéo (*.%1)").arg(ext));
        if (!f.isEmpty())
            m_file->setText(QFileInfo(f).suffix().isEmpty() ? f + '.' + ext : f);
    });
    connect(m_container, &QComboBox::currentIndexChanged, this, [this] {
        const QFileInfo fi(m_file->text());
        m_file->setText(QDir(fi.absolutePath()).filePath(fi.completeBaseName() + '.' + m_container->currentData().toString()));
    });
    for (QComboBox *c : {m_resolution, m_fps, m_codec, m_quality})
        connect(c, &QComboBox::currentIndexChanged, this, &ExportDialog::updateSummary);
    connect(m_exportButton, &QPushButton::clicked, this, &ExportDialog::start);
    connect(m_cancelButton, &QPushButton::clicked, this, &ExportDialog::reject);
    connect(m_openFolder, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_output).absolutePath()));
    });
    connect(m_play, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(m_output)); });
    connect(m_runner, &ConversionRunner::progress, this, [this](double ratio, double speed, double eta) {
        m_progress->setValue(int(ratio * 1000));
        QStringList parts{tr("Export en cours… %1 %").arg(int(ratio * 100))};
        if (speed > 0)
            parts << QStringLiteral("×%1").arg(QLocale().toString(speed, 'f', 1));
        if (eta > 0)
            parts << tr("reste %1").arg(fmt::duration(eta));
        m_status->setText(parts.join(QStringLiteral(" · ")));
    });
    connect(m_runner, &ConversionRunner::finished, this, &ExportDialog::finish);

    detectEncoders();
    updateSummary();
}

ExportDialog::~ExportDialog()
{
    if (m_runner->isRunning())
        AppEvents::instance()->setConversionRunning(false);
}

ExportSettings ExportDialog::settings() const
{
    ExportSettings s;
    s.shortSide = m_resolution->currentData().toInt();
    s.fps = m_fps->currentData().toDouble();
    s.videoCodec = m_codec->currentData().toString();
    s.quality = ExportSettings::Quality(m_quality->currentData().toInt());
    s.container = m_container->currentData().toString();
    return s;
}

void ExportDialog::updateSummary()
{
    const ExportSettings s = settings();
    const QSize size = m_project.frameSize(s.shortSide);
    m_summary->setText(tr("%1 × %2, %3 i/s, durée %4.")
                           .arg(size.width())
                           .arg(size.height())
                           .arg(fmt::rate(s.fps > 0 ? s.fps : m_project.fps))
                           .arg(fmt::duration(m_project.videoDuration())));
}

void ExportDialog::detectEncoders()
{
    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty())
        return;
    QProcess p;
    p.start(program, {"-hide_banner", "-encoders"});
    if (!p.waitForFinished(5000))
        return;
    const QString out = QString::fromUtf8(p.readAllStandardOutput());
    auto *model = qobject_cast<QStandardItemModel *>(m_codec->model());
    for (int i = 0; i < m_codec->count(); ++i) {
        const QString enc = m_codec->itemData(i).toString();
        const bool ok = out.contains(QLatin1Char(' ') + enc + QLatin1Char(' '));
        model->item(i)->setEnabled(ok);
        model->item(i)->setToolTip(ok ? QString() : tr("Cet encodeur n'est pas inclus dans votre FFmpeg."));
        if (!ok && m_codec->currentIndex() == i)
            m_codec->setCurrentIndex(0);
    }
}

void ExportDialog::start()
{
    if (m_project.video.isEmpty()) {
        QMessageBox::information(this, tr("Rien à exporter"), tr("Ajoutez au moins un clip à la timeline."));
        return;
    }
    if (!ffmpeg::isAvailable()) {
        QMessageBox::warning(this, tr("FFmpeg introuvable"), tr("Indiquez le dossier de FFmpeg dans les Paramètres."));
        return;
    }
    QString out = m_file->text().trimmed();
    if (out.isEmpty())
        return;
    if (QFileInfo(out).suffix().isEmpty())
        out += '.' + m_container->currentData().toString();
    const QFileInfo fi(out);
    if (!QDir().mkpath(fi.absolutePath())) {
        QMessageBox::warning(this, tr("Dossier invalide"), tr("Impossible de créer le dossier %1.").arg(fi.absolutePath()));
        return;
    }
    if (fi.exists()
        && QMessageBox::question(this, tr("Remplacer ?"), tr("%1 existe déjà. Le remplacer ?").arg(fi.fileName()))
               != QMessageBox::Yes)
        return;
    for (const VideoClip &c : m_project.video)
        if (!QFileInfo::exists(c.path)) {
            QMessageBox::warning(this, tr("Fichier manquant"), tr("Ce média est introuvable :\n%1").arg(c.path));
            return;
        }

    QSettings st;
    const ExportSettings s = settings();
    st.setValue("editor/exportDir", fi.absolutePath());
    st.setValue("editor/exportHeight", s.shortSide);
    st.setValue("editor/exportCodec", s.videoCodec);
    st.setValue("editor/exportQuality", int(s.quality));
    st.setValue("editor/exportContainer", s.container);
    st.setValue("editor/exportToLibrary", m_addToLibrary->isChecked());

    m_work = std::make_unique<QTemporaryDir>();
    if (!m_work->isValid()) {
        QMessageBox::warning(this, tr("Export impossible"), tr("Impossible de créer un dossier temporaire."));
        return;
    }
    m_stack->setCurrentIndex(1);
    m_exportButton->setEnabled(false);
    m_status->setText(tr("Préparation (couleurs, textes)…"));
    QCoreApplication::processEvents();

    double duration = 0;
    QString error;
    const QStringList args = render::exportArguments(m_project, s, m_work->path(), fi.absoluteFilePath(), &duration, &error);
    if (args.isEmpty()) {
        finish(false, error);
        return;
    }
    m_output = fi.absoluteFilePath();
    m_cancelButton->setText(tr("Annuler l'export"));
    AppEvents::instance()->setConversionRunning(true);
    m_runner->setWorkingDirectory(m_work->path());
    m_runner->start(args, duration, m_output);
}

void ExportDialog::finish(bool ok, const QString &error)
{
    AppEvents::instance()->setConversionRunning(false);
    m_work.reset();
    m_exportButton->hide();
    m_cancelButton->setText(tr("Fermer"));
    if (ok) {
        m_progress->setValue(1000);
        m_status->setText(tr("✓  Vidéo exportée : %1").arg(QDir::toNativeSeparators(m_output)));
        m_openFolder->show();
        m_play->show();
        if (m_addToLibrary->isChecked())
            emit AppEvents::instance()->filesSentToTool(QStringLiteral("library"), {m_output});
        emit AppEvents::instance()->statusMessage(tr("Export terminé : %1").arg(QFileInfo(m_output).fileName()));
    } else {
        m_status->setText(error == tr("Annulée") ? tr("Export annulé.") : tr("L'export a échoué :\n%1").arg(error));
        m_exportButton->show();
        m_exportButton->setEnabled(true);
        m_exportButton->setText(tr("Réessayer"));
        m_stack->setCurrentIndex(error == tr("Annulée") ? 0 : 1);
        if (error != tr("Annulée")) {
            // Retour aux réglages au prochain essai.
            disconnect(m_exportButton, nullptr, this, nullptr);
            connect(m_exportButton, &QPushButton::clicked, this, [this] {
                m_stack->setCurrentIndex(0);
                m_exportButton->setText(tr("Exporter"));
                disconnect(m_exportButton, nullptr, this, nullptr);
                connect(m_exportButton, &QPushButton::clicked, this, &ExportDialog::start);
            });
        }
    }
}

void ExportDialog::reject()
{
    if (m_runner->isRunning()) {
        if (QMessageBox::question(this, tr("Annuler l'export ?"), tr("L'export en cours sera arrêté."))
            != QMessageBox::Yes)
            return;
        m_runner->cancel();
        return;
    }
    QDialog::reject();
}

} // namespace mt::editor
