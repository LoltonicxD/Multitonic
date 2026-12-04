#include "tools/downloader/VideoPanel.h"

#include "core/AppEvents.h"
#include "core/Download.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>

namespace mt {

namespace {

enum Column { ColTitle, ColFormat, ColProgress, ColState, ColumnCount };

QString formatLabel(const ytdlp::Options &o)
{
    if (o.kind == ytdlp::Kind::Video)
        return o.maxHeight > 0 ? QStringLiteral("MP4 · %1p").arg(o.maxHeight) : QObject::tr("MP4 · max");
    const QString fmt = o.audioFormat.toUpper();
    if (o.audioFormat == QLatin1String("flac") || o.audioFormat == QLatin1String("wav"))
        return fmt;
    return o.audioKbps > 0 ? QStringLiteral("%1 · %2 kb/s").arg(fmt).arg(o.audioKbps)
                           : QObject::tr("%1 · VBR max").arg(fmt);
}

QString defaultOutputDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral("Multitonic")));
}

QFrame *card()
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("Card"));
    return f;
}

} // namespace

VideoPanel::VideoPanel(QWidget *parent)
    : QWidget(parent), m_installer(new FileDownload(this)), m_net(new QNetworkAccessManager(this))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 8, 0, 0);
    root->setSpacing(12);

    auto *notice = new QLabel(tr("Téléchargez uniquement des contenus dont vous avez les droits : vos propres vidéos, "
                                 "des œuvres sous licence libre ou avec l'accord de l'auteur. Respectez les conditions "
                                 "d'utilisation des sites."));
    notice->setObjectName(QStringLiteral("WarningBox"));
    notice->setWordWrap(true);
    root->addWidget(notice);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);

    auto *left = new QWidget;
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(12);
    lv->addWidget(buildSourceCard());
    lv->addWidget(buildQueueCard(), 1);
    splitter->addWidget(left);
    splitter->addWidget(buildOptionsCard());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({760, 380});
    root->addWidget(splitter, 1);

    connect(m_installer, &FileDownload::progress, this, [this](qint64 r, qint64 t) {
        m_toolStatus->setText(t > 0 ? tr("Installation de yt-dlp… %1 %").arg(r * 100 / t)
                                    : tr("Installation de yt-dlp… %1").arg(fmt::size(r)));
    });
    connect(m_installer, &FileDownload::finished, this, [this](const QString &path) {
        QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner | QFileDevice::ExeUser
                                        | QFileDevice::ExeGroup | QFileDevice::ExeOther);
        refreshTool();
        if (!m_jobs.isEmpty() && m_current < 0)
            runNext();
    });
    connect(m_installer, &FileDownload::failed, this, [this](const QString &msg) {
        m_installButton->setEnabled(true);
        ui::setPillState(m_toolStatus, "error", msg);
    });

    // Réglages mémorisés.
    QSettings st;
    st.beginGroup(QStringLiteral("downloader"));
    (st.value("mode").toString() == QLatin1String("audio") ? m_audioMode : m_videoMode)->setChecked(true);
    m_quality->setCurrentIndex(qMax(0, m_quality->findData(st.value("maxHeight", 1080).toInt())));
    m_h264->setChecked(st.value("h264", true).toBool());
    m_audioFormat->setCurrentIndex(qMax(0, m_audioFormat->findData(st.value("audioFormat", "mp3").toString())));
    m_audioBitrate->setCurrentIndex(qMax(0, m_audioBitrate->findData(st.value("audioKbps", 320).toInt())));
    m_thumbnail->setChecked(st.value("thumbnail", true).toBool());
    m_metadata->setChecked(st.value("metadata", true).toBool());
    m_subtitles->setChecked(st.value("subtitles", false).toBool());
    m_cookies->setCurrentIndex(qMax(0, m_cookies->findData(st.value("cookies").toString())));
    const QString dir = st.value("outputDir").toString();
    m_outputDir->setText(dir.isEmpty() ? defaultOutputDir() : dir);
    m_addToLibrary->setChecked(st.value("addToLibrary", false).toBool());
    st.endGroup();
    m_loading = false;
    updateOptionsState();
    refreshTool();
}

VideoPanel::~VideoPanel()
{
    for (QProcess *p : {m_process.data(), m_infoProcess.data()}) {
        if (p) {
            p->disconnect(this);
            p->kill();
            p->waitForFinished(2000);
        }
    }
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

QWidget *VideoPanel::buildSourceCard()
{
    auto *c = card();
    auto *v = new QVBoxLayout(c);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);

    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("Liens à télécharger"), "SectionTitle"));
    top->addStretch();
    m_toolStatus = new QLabel;
    top->addWidget(m_toolStatus);
    m_installButton = ui::button(tr("Installer yt-dlp"), QStringLiteral("download"));
    m_installButton->setToolTip(tr("Télécharge yt-dlp (≈ 15 Mo) depuis github.com/yt-dlp. "
                                   "Il est rangé dans le dossier de Multitonic et sert à lire les pages vidéo."));
    m_updateButton = ui::iconButton(QStringLiteral("refresh"), tr("Mettre à jour yt-dlp (à faire si un site ne fonctionne plus)"));
    top->addWidget(m_installButton);
    top->addWidget(m_updateButton);
    v->addLayout(top);

    m_urls = new QPlainTextEdit;
    m_urls->setPlaceholderText(tr("Collez un ou plusieurs liens (un par ligne) : YouTube, Vimeo, Dailymotion, "
                                  "SoundCloud, Twitch, X, Instagram…"));
    m_urls->setFixedHeight(76);
    v->addWidget(m_urls);

    auto *actions = new QHBoxLayout;
    auto *paste = ui::button(tr("Coller"), QStringLiteral("copy"));
    m_analyzeButton = ui::button(tr("Aperçu"), QStringLiteral("search"));
    m_analyzeButton->setToolTip(tr("Affiche le titre, la durée et les qualités disponibles du premier lien."));
    auto *add = ui::button(tr("Télécharger"), QStringLiteral("download"), true);
    add->setMinimumWidth(170);
    actions->addWidget(paste);
    actions->addWidget(m_analyzeButton);
    actions->addStretch();
    actions->addWidget(add);
    v->addLayout(actions);

    m_infoBox = new QWidget;
    auto *ih = new QHBoxLayout(m_infoBox);
    ih->setContentsMargins(0, 4, 0, 0);
    ih->setSpacing(12);
    m_thumb = new QLabel;
    m_thumb->setFixedSize(160, 90);
    m_thumb->setAlignment(Qt::AlignCenter);
    m_thumb->setStyleSheet(QStringLiteral("background: rgba(%1,0.12); border-radius: 8px;").arg(theme::rgb(theme::accent)));
    ih->addWidget(m_thumb);
    auto *texts = new QVBoxLayout;
    m_infoTitle = ui::label(QString(), "SectionTitle");
    m_infoTitle->setWordWrap(true);
    m_infoDetails = ui::label(QString(), "Muted");
    m_infoDetails->setWordWrap(true);
    texts->addWidget(m_infoTitle);
    texts->addWidget(m_infoDetails);
    texts->addStretch();
    ih->addLayout(texts, 1);
    m_infoBox->hide();
    v->addWidget(m_infoBox);

    connect(paste, &QPushButton::clicked, this, [this] {
        const QString text = QApplication::clipboard()->text().trimmed();
        if (text.isEmpty())
            return;
        QString current = m_urls->toPlainText().trimmed();
        m_urls->setPlainText(current.isEmpty() ? text : current + '\n' + text);
    });
    connect(m_analyzeButton, &QPushButton::clicked, this, &VideoPanel::analyze);
    connect(add, &QPushButton::clicked, this, &VideoPanel::enqueue);
    connect(m_installButton, &QPushButton::clicked, this, &VideoPanel::installTool);
    connect(m_updateButton, &QPushButton::clicked, this, &VideoPanel::updateTool);
    return c;
}

QWidget *VideoPanel::buildOptionsCard()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(340);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);

    auto makeForm = [](QWidget *box) {
        auto *f = new QFormLayout(box);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        f->setHorizontalSpacing(14);
        f->setVerticalSpacing(10);
        return f;
    };

    auto *formatBox = new QGroupBox(tr("FORMAT"));
    auto *fv = new QVBoxLayout(formatBox);
    auto *modes = new QHBoxLayout;
    m_videoMode = new QRadioButton(tr("Vidéo MP4"));
    m_audioMode = new QRadioButton(tr("Audio seul (MP3…)"));
    auto *group = new QButtonGroup(this);
    group->addButton(m_videoMode);
    group->addButton(m_audioMode);
    modes->addWidget(m_videoMode);
    modes->addWidget(m_audioMode);
    modes->addStretch();
    fv->addLayout(modes);

    m_videoOptions = new QWidget;
    auto *vf = makeForm(m_videoOptions);
    vf->setContentsMargins(0, 6, 0, 0);
    m_quality = new QComboBox;
    m_quality->addItem(tr("Meilleure disponible"), 0);
    for (int h : {2160, 1440, 1080, 720, 480, 360, 240})
        m_quality->addItem(h >= 2160 ? tr("%1p (4K)").arg(h) : QStringLiteral("%1p").arg(h), h);
    m_quality->setToolTip(tr("Hauteur maximale : la meilleure qualité jusqu'à cette valeur est choisie."));
    m_h264 = new QCheckBox(tr("Compatibilité maximale (H.264 + AAC)"));
    m_h264->setToolTip(tr("Lisible partout et dans le montage vidéo. Sur YouTube, le H.264 s'arrête au 1080p : "
                          "décochez pour obtenir la 1440p ou la 4K (VP9 / AV1)."));
    m_subtitles = new QCheckBox(tr("Intégrer les sous-titres (français, anglais)"));
    vf->addRow(tr("Qualité"), m_quality);
    vf->addRow(QString(), m_h264);
    vf->addRow(QString(), m_subtitles);
    fv->addWidget(m_videoOptions);

    m_audioOptions = new QWidget;
    auto *af = makeForm(m_audioOptions);
    af->setContentsMargins(0, 6, 0, 0);
    m_audioFormat = new QComboBox;
    m_audioFormat->addItem(QStringLiteral("MP3"), QStringLiteral("mp3"));
    m_audioFormat->addItem(QStringLiteral("M4A (AAC)"), QStringLiteral("m4a"));
    m_audioFormat->addItem(QStringLiteral("Opus"), QStringLiteral("opus"));
    m_audioFormat->addItem(tr("FLAC (sans perte)"), QStringLiteral("flac"));
    m_audioFormat->addItem(tr("WAV (non compressé)"), QStringLiteral("wav"));
    m_audioBitrate = new QComboBox;
    for (int kb : {320, 256, 192, 160, 128, 96})
        m_audioBitrate->addItem(QStringLiteral("%1 kb/s").arg(kb), kb);
    m_audioBitrate->addItem(tr("Meilleure (VBR)"), 0);
    m_audioBitrate->setToolTip(tr("Le son d'origine des sites est souvent autour de 128–160 kb/s : "
                                  "un débit plus élevé n'ajoute pas de qualité mais évite d'en perdre."));
    af->addRow(tr("Format"), m_audioFormat);
    af->addRow(tr("Débit"), m_audioBitrate);
    fv->addWidget(m_audioOptions);
    v->addWidget(formatBox);

    auto *moreBox = new QGroupBox(tr("OPTIONS"));
    auto *mf = makeForm(moreBox);
    m_playlist = new QCheckBox(tr("Télécharger toute la playlist"));
    m_playlist->setToolTip(tr("Si le lien pointe vers une vidéo d'une playlist, seule la vidéo est téléchargée "
                              "quand cette case est décochée."));
    m_thumbnail = new QCheckBox(tr("Intégrer la miniature (pochette)"));
    m_metadata = new QCheckBox(tr("Intégrer titre, auteur et chapitres"));
    m_cookies = new QComboBox;
    m_cookies->addItem(tr("Aucun"), QString());
    m_cookies->addItem(QStringLiteral("Chrome"), QStringLiteral("chrome"));
    m_cookies->addItem(QStringLiteral("Edge"), QStringLiteral("edge"));
    m_cookies->addItem(QStringLiteral("Firefox"), QStringLiteral("firefox"));
    m_cookies->addItem(QStringLiteral("Brave"), QStringLiteral("brave"));
    m_cookies->addItem(QStringLiteral("Opera"), QStringLiteral("opera"));
    m_cookies->setToolTip(tr("Utilise votre session du navigateur pour les vidéos qui demandent d'être connecté. "
                             "Fermez le navigateur avant de lancer le téléchargement."));
    mf->addRow(QString(), m_playlist);
    mf->addRow(QString(), m_thumbnail);
    mf->addRow(QString(), m_metadata);
    mf->addRow(tr("Cookies"), m_cookies);
    v->addWidget(moreBox);

    auto *destBox = new QGroupBox(tr("DESTINATION"));
    auto *dv = new QVBoxLayout(destBox);
    auto *dirRow = new QHBoxLayout;
    m_outputDir = new QLineEdit;
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    dirRow->addWidget(m_outputDir, 1);
    dirRow->addWidget(browse);
    dv->addLayout(dirRow);
    m_addToLibrary = new QCheckBox(tr("Ajouter les vidéos au dépôt de vidéos"));
    dv->addWidget(m_addToLibrary);
    v->addWidget(destBox);
    v->addStretch();
    scroll->setWidget(w);

    connect(m_videoMode, &QRadioButton::toggled, this, [this] {
        updateOptionsState();
        saveOptions();
    });
    for (QComboBox *c : {m_quality, m_audioFormat, m_audioBitrate, m_cookies})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            updateOptionsState();
            saveOptions();
        });
    for (QCheckBox *c : {m_h264, m_thumbnail, m_metadata, m_subtitles, m_addToLibrary})
        connect(c, &QCheckBox::toggled, this, [this] { saveOptions(); });
    connect(m_outputDir, &QLineEdit::editingFinished, this, [this] { saveOptions(); });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier de destination"), m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            saveOptions();
        }
    });
    return scroll;
}

QWidget *VideoPanel::buildQueueCard()
{
    auto *c = card();
    auto *v = new QVBoxLayout(c);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("Téléchargements"), "SectionTitle"));
    top->addStretch();
    auto *clear = ui::iconButton(QStringLiteral("x"), tr("Retirer les téléchargements terminés"));
    top->addWidget(clear);
    v->addLayout(top);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("TITRE"), tr("FORMAT"), tr("PROGRESSION"), tr("ÉTAT")});
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setDefaultSectionSize(40);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    m_table->setColumnWidth(ColFormat, 120);
    m_table->setColumnWidth(ColProgress, 150);
    m_table->setColumnWidth(ColState, 190);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_summary = ui::label(QString(), "Muted");
    bottom->addWidget(m_summary, 1);
    auto *open = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    m_stopButton = ui::button(tr("Arrêter"), QStringLiteral("stop"));
    m_stopButton->setProperty("danger", true);
    m_stopButton->setEnabled(false);
    bottom->addWidget(open);
    bottom->addWidget(m_stopButton);
    v->addLayout(bottom);

    connect(open, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_outputDir->text());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir->text()));
    });
    connect(m_stopButton, &QPushButton::clicked, this, &VideoPanel::stopAll);
    connect(clear, &QPushButton::clicked, this, [this] {
        for (int i = int(m_jobs.size()) - 1; i >= 0; --i) {
            if (i == m_current || m_jobs.at(i).state == Job::Waiting)
                continue;
            m_jobs.removeAt(i);
            m_table->removeRow(i);
            if (m_current > i)
                --m_current;
        }
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const Job &job = m_jobs.at(row);
        if (!job.files.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(job.files.last()));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int row = m_table->rowAt(pos.y());
        if (row < 0)
            return;
        const Job job = m_jobs.at(row);
        QMenu menu(this);
        if (!job.files.isEmpty()) {
            const QString file = job.files.last();
            menu.addAction(icons::icon("play"), tr("Ouvrir"), this,
                           [file] { QDesktopServices::openUrl(QUrl::fromLocalFile(file)); });
            menu.addAction(icons::icon("folder"), tr("Ouvrir le dossier"), this, [file] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
            });
            if (job.options.kind == ytdlp::Kind::Video)
                menu.addAction(icons::icon("clapperboard"), tr("Ouvrir dans le montage vidéo"), this, [job] {
                    emit AppEvents::instance()->openToolRequested(QStringLiteral("editor"), job.files);
                });
            else
                menu.addAction(icons::icon("music"), tr("Ouvrir dans le studio audio"), this, [job] {
                    emit AppEvents::instance()->openToolRequested(QStringLiteral("audio"), job.files);
                });
        }
        menu.addAction(icons::icon("copy"), tr("Copier le lien"), this,
                       [job] { QApplication::clipboard()->setText(job.url); });
        if (job.state == Job::Failed || job.state == Job::Canceled)
            menu.addAction(icons::icon("refresh"), tr("Réessayer"), this, [this, row] {
                m_jobs[row].state = Job::Waiting;
                m_jobs[row].message.clear();
                m_jobs[row].progress = 0;
                updateRow(row);
                if (m_current < 0)
                    runNext();
            });
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });
    return c;
}

void VideoPanel::updateOptionsState()
{
    const bool video = m_videoMode->isChecked();
    m_videoOptions->setVisible(video);
    m_audioOptions->setVisible(!video);
    const QString fmt = m_audioFormat->currentData().toString();
    m_audioBitrate->setEnabled(fmt != QLatin1String("flac") && fmt != QLatin1String("wav"));
    m_thumbnail->setEnabled(video || fmt != QLatin1String("wav"));
    m_addToLibrary->setEnabled(video);
}

void VideoPanel::saveOptions() const
{
    if (m_loading)
        return;
    QSettings st;
    st.beginGroup(QStringLiteral("downloader"));
    st.setValue("mode", m_videoMode->isChecked() ? "video" : "audio");
    st.setValue("maxHeight", m_quality->currentData());
    st.setValue("h264", m_h264->isChecked());
    st.setValue("audioFormat", m_audioFormat->currentData());
    st.setValue("audioKbps", m_audioBitrate->currentData());
    st.setValue("thumbnail", m_thumbnail->isChecked());
    st.setValue("metadata", m_metadata->isChecked());
    st.setValue("subtitles", m_subtitles->isChecked());
    st.setValue("cookies", m_cookies->currentData());
    st.setValue("outputDir", m_outputDir->text());
    st.setValue("addToLibrary", m_addToLibrary->isChecked());
}

ytdlp::Options VideoPanel::options() const
{
    ytdlp::Options o;
    o.kind = m_videoMode->isChecked() ? ytdlp::Kind::Video : ytdlp::Kind::Audio;
    o.maxHeight = m_quality->currentData().toInt();
    o.preferH264 = m_h264->isChecked();
    o.audioFormat = m_audioFormat->currentData().toString();
    o.audioKbps = m_audioBitrate->currentData().toInt();
    o.outputDir = QDir::fromNativeSeparators(m_outputDir->text().trimmed());
    if (o.outputDir.isEmpty())
        o.outputDir = QDir::fromNativeSeparators(defaultOutputDir());
    o.playlist = m_playlist->isChecked();
    o.embedThumbnail = m_thumbnail->isChecked();
    o.embedMetadata = m_metadata->isChecked();
    o.subtitles = m_subtitles->isChecked();
    o.cookiesBrowser = m_cookies->currentData().toString();
    o.ffmpegLocation = ffmpeg::ffmpegPath();
    return o;
}

// ---------------------------------------------------------------------------
// yt-dlp
// ---------------------------------------------------------------------------

void VideoPanel::refreshTool()
{
    const QString exe = ytdlp::executable();
    m_installButton->setVisible(exe.isEmpty());
    m_installButton->setEnabled(!m_installer->isRunning());
    m_updateButton->setVisible(!exe.isEmpty());
    if (exe.isEmpty()) {
        ui::setPillState(m_toolStatus, "warn", tr("yt-dlp à installer"));
        return;
    }
    ui::setPillState(m_toolStatus, "ok", tr("yt-dlp prêt"));
    auto *p = new QProcess(this);
    p->setEnvironment(ytdlp::environment());
    connect(p, &QProcess::finished, this, [this, p](int code) {
        const QString version = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        p->deleteLater();
        if (code == 0 && !version.isEmpty())
            ui::setPillState(m_toolStatus, "ok", tr("yt-dlp %1").arg(version));
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(exe, {QStringLiteral("--version")});
}

void VideoPanel::installTool()
{
    m_installButton->setEnabled(false);
    ui::setPillState(m_toolStatus, "warn", tr("Installation de yt-dlp…"));
    m_installer->start(ytdlp::downloadUrl(), ytdlp::installedPath(), 1024 * 1024);
}

void VideoPanel::updateTool()
{
    const QString exe = ytdlp::executable();
    if (exe.isEmpty() || m_current >= 0)
        return;
    m_updateButton->setEnabled(false);
    ui::setPillState(m_toolStatus, "warn", tr("Mise à jour de yt-dlp…"));
    auto *p = new QProcess(this);
    p->setEnvironment(ytdlp::environment());
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::finished, this, [this, p, exe](int code) {
        const QString out = QString::fromUtf8(p->readAll());
        p->deleteLater();
        m_updateButton->setEnabled(true);
        if (code != 0 && exe != ytdlp::installedPath()) {
            // Copie système (gestionnaire de paquets) : on installe la nôtre à la place.
            installTool();
            return;
        }
        refreshTool();
        const QString last = out.trimmed().split('\n').last();
        emit AppEvents::instance()->statusMessage(last);
        m_toolStatus->setToolTip(out.trimmed());
    });
    p->start(exe, {QStringLiteral("-U")});
}

void VideoPanel::analyze()
{
    const QStringList urls = ytdlp::splitUrls(m_urls->toPlainText());
    if (urls.isEmpty()) {
        m_urls->setFocus();
        return;
    }
    const QString exe = ytdlp::executable();
    if (exe.isEmpty()) {
        installTool();
        return;
    }
    if (m_infoProcess) {
        m_infoProcess->disconnect(this);
        m_infoProcess->kill();
    }
    m_infoBox->show();
    m_thumb->setPixmap(icons::pixmap(QStringLiteral("search"), theme::textMuted, 28));
    m_infoTitle->setText(tr("Lecture de la page…"));
    m_infoDetails->setText(urls.first());
    m_analyzeButton->setEnabled(false);

    auto *p = new QProcess(this);
    m_infoProcess = p;
    p->setEnvironment(ytdlp::environment());
    connect(p, &QProcess::finished, this, [this, p](int code) {
        const QByteArray out = p->readAllStandardOutput();
        const QString err = QString::fromUtf8(p->readAllStandardError());
        p->deleteLater();
        m_analyzeButton->setEnabled(true);
        const ytdlp::Info info = ytdlp::parseInfo(out);
        if (code != 0 || !info.valid) {
            m_thumb->setPixmap(icons::pixmap(QStringLiteral("alert"), theme::danger, 28));
            m_infoTitle->setText(tr("Impossible de lire ce lien"));
            m_infoDetails->setText(ytdlp::friendlyError(err));
            return;
        }
        showInfo(info);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_analyzeButton->setEnabled(true);
        m_infoTitle->setText(tr("yt-dlp n'a pas pu démarrer"));
        p->deleteLater();
    });
    p->start(exe, ytdlp::infoArguments(urls.first(), m_playlist->isChecked()));
}

void VideoPanel::showInfo(const ytdlp::Info &info)
{
    m_infoTitle->setText(info.title.isEmpty() ? tr("(sans titre)") : info.title);
    QStringList details;
    if (!info.uploader.isEmpty())
        details << info.uploader;
    if (!info.extractor.isEmpty())
        details << info.extractor;
    if (info.playlist)
        details << tr("Playlist de %n élément(s)", nullptr, info.entries);
    if (info.duration > 0)
        details << fmt::duration(info.duration);
    if (!info.heights.isEmpty())
        details << tr("jusqu'à %1p").arg(info.heights.first());
    else if (info.hasAudioOnly)
        details << tr("audio seulement");
    m_infoDetails->setText(details.join(QStringLiteral(" · ")));
    if (info.playlist && !m_playlist->isChecked())
        m_infoDetails->setText(m_infoDetails->text() + '\n'
                               + tr("Cochez « Télécharger toute la playlist » pour tout récupérer."));
    m_thumb->setPixmap(icons::pixmap(QStringLiteral("image"), theme::textMuted, 28));
    if (info.thumbnail.isEmpty())
        return;
    QNetworkRequest req{QUrl(info.thumbnail)};
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        QImage img;
        if (!img.loadFromData(reply->readAll()))
            return;
        const QPixmap pm = QPixmap::fromImage(img.scaled(m_thumb->size(), Qt::KeepAspectRatioByExpanding,
                                                         Qt::SmoothTransformation));
        m_thumb->setPixmap(pm.copy((pm.width() - m_thumb->width()) / 2, (pm.height() - m_thumb->height()) / 2,
                                   m_thumb->width(), m_thumb->height()));
    });
}

// ---------------------------------------------------------------------------
// File de téléchargement
// ---------------------------------------------------------------------------

void VideoPanel::addUrls(const QStringList &urls)
{
    const ytdlp::Options o = options();
    for (const QString &url : urls) {
        Job job;
        job.url = url;
        job.options = o;
        m_jobs.push_back(job);
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, ColTitle, new QTableWidgetItem(url));
        m_table->setItem(row, ColFormat, new QTableWidgetItem(formatLabel(o)));
        auto *bar = new QProgressBar;
        bar->setRange(0, 1000);
        bar->setTextVisible(false);
        bar->setFixedHeight(8);
        auto *holder = new QWidget;
        auto *hl = new QHBoxLayout(holder);
        hl->setContentsMargins(4, 0, 12, 0);
        hl->addWidget(bar);
        m_table->setCellWidget(row, ColProgress, holder);
        m_table->setItem(row, ColState, new QTableWidgetItem);
        updateRow(row);
    }
    if (m_current < 0)
        runNext();
}

void VideoPanel::enqueue()
{
    const QStringList urls = ytdlp::splitUrls(m_urls->toPlainText());
    if (urls.isEmpty()) {
        m_urls->setFocus();
        return;
    }
    QDir().mkpath(options().outputDir);
    addUrls(urls);
    m_urls->clear();
}

void VideoPanel::updateRow(int row)
{
    if (row < 0 || row >= m_jobs.size())
        return;
    const Job &job = m_jobs.at(row);
    m_table->item(row, ColTitle)->setText(job.title.isEmpty() ? job.url : job.title);
    m_table->item(row, ColTitle)->setToolTip(job.url);
    if (auto *holder = m_table->cellWidget(row, ColProgress))
        if (auto *bar = holder->findChild<QProgressBar *>())
            bar->setValue(int(job.progress * 1000));
    QString state;
    QColor color = theme::textMuted;
    switch (job.state) {
    case Job::Waiting: state = tr("En attente"); break;
    case Job::Running: state = job.message.isEmpty() ? tr("Préparation…") : job.message; color = theme::text; break;
    case Job::Done: state = tr("Terminé"); color = theme::success; break;
    case Job::Failed: state = tr("Échec"); color = theme::danger; break;
    case Job::Canceled: state = tr("Annulé"); break;
    }
    QTableWidgetItem *it = m_table->item(row, ColState);
    it->setText(state);
    it->setForeground(color);
    it->setToolTip(job.state == Job::Failed ? job.message : QString());

    int done = 0, failed = 0, waiting = 0;
    for (const Job &j : m_jobs) {
        done += j.state == Job::Done;
        failed += j.state == Job::Failed;
        waiting += j.state == Job::Waiting || j.state == Job::Running;
    }
    QStringList parts;
    if (waiting)
        parts << tr("%n en cours ou en attente", nullptr, waiting);
    if (done)
        parts << tr("%n terminé(s)", nullptr, done);
    if (failed)
        parts << tr("%n en échec", nullptr, failed);
    m_summary->setText(parts.join(QStringLiteral(" · ")));
    m_stopButton->setEnabled(m_current >= 0);
}

void VideoPanel::runNext()
{
    m_current = -1;
    int next = -1;
    for (int i = 0; i < m_jobs.size(); ++i)
        if (m_jobs.at(i).state == Job::Waiting) {
            next = i;
            break;
        }
    if (next < 0) {
        m_stopButton->setEnabled(false);
        return;
    }
    const QString exe = ytdlp::executable();
    if (exe.isEmpty()) {
        if (!m_installer->isRunning())
            installTool();
        return; // reprend quand yt-dlp est installé
    }
    m_current = next;
    Job &job = m_jobs[next];
    job.state = Job::Running;
    job.progress = 0;
    job.part = 0;
    job.lastDownloaded = 0;
    job.files.clear();
    job.message = tr("Connexion…");
    updateRow(next);
    m_stdoutBuffer.clear();
    m_stderr.clear();

    auto *p = new QProcess(this);
    m_process = p;
    p->setEnvironment(ytdlp::environment());
    QDir().mkpath(job.options.outputDir);
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        if (p != m_process || m_current < 0)
            return;
        m_stdoutBuffer += p->readAllStandardOutput();
        int nl;
        Job &job = m_jobs[m_current];
        bool changed = false;
        while ((nl = m_stdoutBuffer.indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(m_stdoutBuffer.left(nl)).trimmed();
            m_stdoutBuffer.remove(0, nl + 1);
            const ytdlp::Progress pr = ytdlp::parseProgressLine(line);
            if (pr.valid) {
                if (pr.downloaded + 1024 * 1024 < job.lastDownloaded)
                    ++job.part; // vidéo puis audio : nouvelle partie
                job.lastDownloaded = pr.downloaded;
                const double r = pr.ratio();
                if (r >= 0)
                    job.progress = r;
                QStringList parts;
                parts << (r >= 0 ? QStringLiteral("%1 %").arg(int(r * 100)) : fmt::size(pr.downloaded));
                if (pr.speed > 0)
                    parts << fmt::size(qint64(pr.speed)) + tr("/s");
                if (pr.eta > 0)
                    parts << fmt::duration(pr.eta);
                if (job.part > 0)
                    parts.prepend(tr("partie %1").arg(job.part + 1));
                job.message = parts.join(QStringLiteral(" · "));
                changed = true;
                continue;
            }
            const QString title = ytdlp::parseTag(line, QStringLiteral("mt-title"));
            if (!title.isEmpty()) {
                job.title = title;
                job.message = tr("Téléchargement…");
                changed = true;
                continue;
            }
            const QString file = ytdlp::parseTag(line, QStringLiteral("mt-file"));
            if (!file.isEmpty()) {
                job.files << QDir::fromNativeSeparators(file);
                job.message = tr("Finalisation…");
                changed = true;
                continue;
            }
            if (line.startsWith(QLatin1String("[Merger]")) || line.startsWith(QLatin1String("[ExtractAudio]"))
                || line.startsWith(QLatin1String("[VideoRemuxer]")) || line.startsWith(QLatin1String("[EmbedThumbnail]"))) {
                job.message = tr("Assemblage avec FFmpeg…");
                changed = true;
            }
        }
        if (changed)
            updateRow(m_current);
    });
    connect(p, &QProcess::readyReadStandardError, this, [this, p] {
        m_stderr += p->readAllStandardError();
        if (m_stderr.size() > 128 * 1024)
            m_stderr = m_stderr.right(64 * 1024);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || p != m_process)
            return;
        Job &job = m_jobs[m_current];
        job.state = Job::Failed;
        job.message = tr("yt-dlp n'a pas pu démarrer : %1").arg(p->errorString());
        updateRow(m_current);
        p->deleteLater();
        runNext();
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        if (p != m_process)
            return;
        p->deleteLater();
        const int row = m_current;
        Job &job = m_jobs[row];
        if (job.state == Job::Canceled) {
            // déjà marqué
        } else if (status == QProcess::NormalExit && code == 0) {
            job.state = Job::Done;
            job.progress = 1;
            job.message.clear();
            if (job.options.kind == ytdlp::Kind::Video && m_addToLibrary->isChecked() && !job.files.isEmpty())
                emit AppEvents::instance()->filesSentToTool(QStringLiteral("library"), job.files);
        } else {
            job.state = Job::Failed;
            job.message = ytdlp::friendlyError(QString::fromUtf8(m_stderr));
        }
        updateRow(row);
        runNext();
    });
    p->start(exe, ytdlp::downloadArguments(job.options, job.url));
}

void VideoPanel::stopAll()
{
    for (int i = 0; i < m_jobs.size(); ++i) {
        if (m_jobs.at(i).state == Job::Waiting || i == m_current) {
            m_jobs[i].state = Job::Canceled;
            updateRow(i);
        }
    }
    if (m_process)
        m_process->kill();
}

} // namespace mt
