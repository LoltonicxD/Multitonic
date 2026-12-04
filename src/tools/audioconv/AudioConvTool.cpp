#include "tools/audioconv/AudioConvTool.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/ProcessPool.h"
#include "core/Ui.h"
#include "tools/converter/ConversionRunner.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QThread>
#include <QUrl>

namespace mt {

namespace {

enum Column { ColFile, ColSource, ColProgress, ColState, ColumnCount };

const QStringList kExtensions = {
    "mp3", "wav", "flac", "m4a", "aac", "ogg", "oga", "opus", "wma", "aif", "aiff", "alac", "ape", "wv",
    "ac3", "eac3", "dts", "amr", "mka", "caf", "mp2", "mpc", "tta", "au",
    // Vidéos : la piste son est extraite.
    "mp4", "mkv", "mov", "avi", "webm", "m4v", "flv", "wmv", "mts", "m2ts", "ts", "mpg", "mpeg", "3gp", "vob"};

bool isMediaFile(const QString &path)
{
    return kExtensions.contains(QFileInfo(path).suffix().toLower());
}

QString defaultOutputDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral("Multitonic")));
}

QString sourceLabel(const MediaInfo &info)
{
    if (!info.valid)
        return QStringLiteral("—");
    QStringList parts;
    if (!info.audioCodec.isEmpty())
        parts << prettyCodecName(info.audioCodec);
    if (info.sampleRate > 0)
        parts << QStringLiteral("%1 kHz").arg(QLocale().toString(info.sampleRate / 1000.0, 'g', 3));
    if (info.duration > 0)
        parts << fmt::duration(info.duration);
    return parts.join(QStringLiteral(" · "));
}

} // namespace

QString AudioConvTool::name() const
{
    return QObject::tr("Convertisseur audio");
}

QString AudioConvTool::description() const
{
    return QObject::tr("Convertissez vos musiques et l'audio de vos vidéos en MP3, AAC, Opus, FLAC ou WAV, par lots.");
}

ToolPage *AudioConvTool::createPage(QWidget *parent)
{
    return new AudioConvPage(parent);
}

AudioConvPage::AudioConvPage(QWidget *parent) : ToolPage(parent), m_probes(new ProcessPool(3, this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(18);
    root->addLayout(ui::pageHeader(QStringLiteral("utilities/audio-convert"), QColor(0x34, 0xD3, 0x99),
                                   tr("Convertisseur audio"),
                                   tr("MP3, AAC, Opus, FLAC, WAV… Glissez des fichiers audio ou vidéo (l'audio en est "
                                      "extrait), ou des dossiers entiers.")));
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    splitter->addWidget(buildQueue());
    splitter->addWidget(buildSettings());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({820, 360});
    root->addWidget(splitter, 1);

    const int parallel = qBound(1, QThread::idealThreadCount() / 2, 4);
    for (int i = 0; i < parallel; ++i) {
        auto *runner = new ConversionRunner(this);
        m_runners << runner;
        m_runnerJob << -1;
        connect(runner, &ConversionRunner::progress, this, [this, i](double ratio, double, double) {
            const int row = m_runnerJob.at(i);
            if (row < 0)
                return;
            m_jobs[row].progress = ratio;
            updateRow(row);
        });
        connect(runner, &ConversionRunner::finished, this, [this, i](bool ok, const QString &error) {
            const int row = m_runnerJob.at(i);
            m_runnerJob[i] = -1;
            if (row >= 0) {
                Job &job = m_jobs[row];
                if (ok) {
                    job.state = Job::Done;
                    job.progress = 1;
                    job.message.clear();
                } else {
                    job.state = error == tr("Annulée") ? Job::Canceled : Job::Failed;
                    job.message = error;
                }
                updateRow(row);
            }
            schedule();
        });
    }

    // Réglages mémorisés.
    QSettings st;
    const audioconv::Settings s = audioconv::Settings::fromJson(
        QJsonDocument::fromJson(st.value("audioconv/settings").toByteArray()).object());
    m_format->setCurrentIndex(qMax(0, m_format->findData(s.format)));
    updateSettingsState();
    const int bitrateKey = s.bitrateKbps > 0 ? s.bitrateKbps : -(s.vbrQuality + 1);
    m_bitrate->setCurrentIndex(qMax(0, m_bitrate->findData(bitrateKey)));
    m_bitDepth->setCurrentIndex(qMax(0, m_bitDepth->findData(s.bitDepth)));
    m_sampleRate->setCurrentIndex(qMax(0, m_sampleRate->findData(s.sampleRate)));
    m_channels->setCurrentIndex(qMax(0, m_channels->findData(s.channels)));
    m_normalize->setChecked(s.normalize);
    m_metadata->setChecked(s.keepMetadata);
    m_cover->setChecked(s.keepCover);
    m_sameFolder->setChecked(st.value("audioconv/sameFolder", false).toBool());
    m_outputDir->setText(st.value("audioconv/outputDir", defaultOutputDir()).toString());
    m_loading = false;
    updateSettingsState();
    updateSummary();
}

QWidget *AudioConvPage::buildQueue()
{
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("Fichiers"), "SectionTitle"));
    top->addStretch();
    auto *add = ui::button(tr("Ajouter des fichiers"), QStringLiteral("plus"));
    auto *addFolder = ui::button(tr("Dossier"), QStringLiteral("folder"));
    auto *remove = ui::iconButton(QStringLiteral("trash"), tr("Retirer la sélection"));
    auto *clear = ui::iconButton(QStringLiteral("x"), tr("Vider la liste"));
    top->addWidget(add);
    top->addWidget(addFolder);
    top->addWidget(remove);
    top->addWidget(clear);
    v->addLayout(top);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("FICHIER"), tr("SOURCE"), tr("PROGRESSION"), tr("ÉTAT")});
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setDefaultSectionSize(40);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setSectionResizeMode(ColFile, QHeaderView::Stretch);
    m_table->setColumnWidth(ColSource, 190);
    m_table->setColumnWidth(ColProgress, 130);
    m_table->setColumnWidth(ColState, 130);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);

    m_emptyHint = new QWidget;
    auto *eh = new QVBoxLayout(m_emptyHint);
    eh->addStretch();
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(QStringLiteral("utilities/audio-convert"), theme::textMuted, 40));
    icon->setAlignment(Qt::AlignCenter);
    eh->addWidget(icon);
    auto *hint = ui::label(tr("Déposez vos fichiers audio ou vidéo ici\nou cliquez sur « Ajouter des fichiers »"), "Muted");
    hint->setAlignment(Qt::AlignCenter);
    eh->addWidget(hint);
    eh->addStretch();
    v->addWidget(m_emptyHint, 1);
    v->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_summary = ui::label(QString(), "Muted");
    bottom->addWidget(m_summary, 1);
    auto *open = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    m_stopButton = ui::button(tr("Arrêter"), QStringLiteral("stop"));
    m_stopButton->setProperty("danger", true);
    m_startButton = ui::button(tr("Convertir"), QStringLiteral("play"), true);
    m_startButton->setMinimumWidth(170);
    bottom->addWidget(open);
    bottom->addWidget(m_stopButton);
    bottom->addWidget(m_startButton);
    v->addLayout(bottom);

    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Ajouter des fichiers"), QSettings().value("audioconv/lastOpenDir").toString(),
            tr("Audio et vidéo (%1);;Tous les fichiers (*)").arg(QStringLiteral("*.") + kExtensions.join(QStringLiteral(" *."))));
        if (!files.isEmpty()) {
            QSettings().setValue("audioconv/lastOpenDir", QFileInfo(files.first()).absolutePath());
            addFiles(files);
        }
    });
    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Ajouter un dossier"));
        if (!dir.isEmpty())
            addFiles({dir});
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (m_running)
            return;
        QList<int> rows;
        for (const QModelIndex &i : m_table->selectionModel()->selectedRows())
            rows << i.row();
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        for (int r : rows) {
            m_jobs.removeAt(r);
            m_table->removeRow(r);
        }
        updateSummary();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (m_running)
            return;
        m_jobs.clear();
        m_table->setRowCount(0);
        updateSummary();
    });
    connect(open, &QPushButton::clicked, this, [this] {
        for (int i = int(m_jobs.size()) - 1; i >= 0; --i)
            if (m_jobs.at(i).state == Job::Done) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_jobs.at(i).output).absolutePath()));
                return;
            }
        QDir().mkpath(outputDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(outputDir()));
    });
    connect(m_startButton, &QPushButton::clicked, this, &AudioConvPage::start);
    connect(m_stopButton, &QPushButton::clicked, this, &AudioConvPage::stop);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const Job &job = m_jobs.at(row);
        QDesktopServices::openUrl(QUrl::fromLocalFile(job.state == Job::Done ? job.output : job.input));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int row = m_table->rowAt(pos.y());
        if (row < 0)
            return;
        const Job job = m_jobs.at(row);
        QMenu menu(this);
        menu.addAction(icons::icon("play"), tr("Écouter la source"), this,
                       [job] { QDesktopServices::openUrl(QUrl::fromLocalFile(job.input)); });
        if (job.state == Job::Done) {
            menu.addAction(icons::icon("play"), tr("Écouter le résultat"), this,
                           [job] { QDesktopServices::openUrl(QUrl::fromLocalFile(job.output)); });
            menu.addAction(icons::icon("folder"), tr("Ouvrir le dossier"), this, [job] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(job.output).absolutePath()));
            });
            menu.addAction(icons::icon("music"), tr("Ouvrir dans le studio audio"), this, [job] {
                emit AppEvents::instance()->openToolRequested(QStringLiteral("audio"), {job.output});
            });
        }
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });
    return panel;
}

QWidget *AudioConvPage::buildSettings()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(330);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);
    auto makeForm = [](QGroupBox *box) {
        auto *f = new QFormLayout(box);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        f->setHorizontalSpacing(14);
        f->setVerticalSpacing(10);
        return f;
    };

    auto *fmtBox = new QGroupBox(tr("FORMAT DE SORTIE"));
    auto *ff = makeForm(fmtBox);
    m_format = new QComboBox;
    for (const audioconv::Format &f : audioconv::formats())
        m_format->addItem(f.label, f.id);
    m_bitrate = new QComboBox;
    m_bitrateLabel = new QLabel(tr("Qualité"));
    m_bitDepth = new QComboBox;
    m_bitDepth->addItem(tr("16 bits (CD)"), 16);
    m_bitDepth->addItem(tr("24 bits (studio)"), 24);
    m_bitDepthLabel = new QLabel(tr("Résolution"));
    ff->addRow(tr("Format"), m_format);
    ff->addRow(m_bitrateLabel, m_bitrate);
    ff->addRow(m_bitDepthLabel, m_bitDepth);
    m_hint = ui::label(QString(), "Muted");
    m_hint->setWordWrap(true);
    ff->addRow(m_hint);
    v->addWidget(fmtBox);

    auto *audioBox = new QGroupBox(tr("SON"));
    auto *af = makeForm(audioBox);
    m_sampleRate = new QComboBox;
    m_sampleRate->addItem(tr("Identique à la source"), 0);
    for (int r : {22050, 32000, 44100, 48000, 96000})
        m_sampleRate->addItem(QStringLiteral("%1 Hz").arg(QLocale().toString(r)), r);
    m_channels = new QComboBox;
    m_channels->addItem(tr("Identiques à la source"), 0);
    m_channels->addItem(tr("Stéréo"), 2);
    m_channels->addItem(tr("Mono"), 1);
    m_normalize = new QCheckBox(tr("Harmoniser le volume (−16 LUFS)"));
    m_normalize->setToolTip(tr("Tous les fichiers sortent avec un volume perçu identique (norme EBU R128), "
                               "pratique pour une playlist."));
    af->addRow(tr("Fréquence"), m_sampleRate);
    af->addRow(tr("Canaux"), m_channels);
    af->addRow(QString(), m_normalize);
    v->addWidget(audioBox);

    auto *tagBox = new QGroupBox(tr("INFORMATIONS"));
    auto *tv = new QVBoxLayout(tagBox);
    m_metadata = new QCheckBox(tr("Conserver titre, artiste, album…"));
    m_cover = new QCheckBox(tr("Conserver la pochette"));
    tv->addWidget(m_metadata);
    tv->addWidget(m_cover);
    v->addWidget(tagBox);

    auto *destBox = new QGroupBox(tr("DESTINATION"));
    auto *dv = new QVBoxLayout(destBox);
    m_sameFolder = new QCheckBox(tr("À côté du fichier source"));
    auto *dirRow = new QHBoxLayout;
    m_outputDir = new QLineEdit;
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    dirRow->addWidget(m_outputDir, 1);
    dirRow->addWidget(browse);
    dv->addWidget(m_sameFolder);
    dv->addLayout(dirRow);
    v->addWidget(destBox);
    v->addStretch();
    scroll->setWidget(w);

    connect(m_format, &QComboBox::currentIndexChanged, this, [this] {
        updateSettingsState();
        saveSettings();
    });
    for (QComboBox *c : {m_bitrate, m_bitDepth, m_sampleRate, m_channels})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            updateSettingsState();
            saveSettings();
        });
    for (QCheckBox *c : {m_normalize, m_metadata, m_cover})
        connect(c, &QCheckBox::toggled, this, [this] { saveSettings(); });
    connect(m_sameFolder, &QCheckBox::toggled, this, [this](bool on) {
        m_outputDir->setEnabled(!on);
        QSettings().setValue("audioconv/sameFolder", on);
    });
    connect(m_outputDir, &QLineEdit::editingFinished, this,
            [this] { QSettings().setValue("audioconv/outputDir", m_outputDir->text()); });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier de destination"), m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            m_sameFolder->setChecked(false);
            QSettings().setValue("audioconv/outputDir", m_outputDir->text());
        }
    });
    return scroll;
}

void AudioConvPage::updateSettingsState()
{
    const audioconv::Format f = audioconv::format(m_format->currentData().toString());
    // Liste des débits selon le format.
    const QVariant previous = m_bitrate->currentData();
    {
        const QSignalBlocker block(m_bitrate);
        m_bitrate->clear();
        if (f.id == QLatin1String("mp3")) {
            m_bitrate->addItem(tr("VBR V0 — excellente (≈ 245 kb/s)"), -1);
            m_bitrate->addItem(tr("VBR V2 — très bonne (≈ 190 kb/s)"), -3);
            for (int kb : {320, 256, 192, 160, 128, 96, 64})
                m_bitrate->addItem(tr("%1 kb/s constant").arg(kb), kb);
        } else if (f.id == QLatin1String("opus")) {
            for (int kb : {256, 192, 160, 128, 96, 64, 32})
                m_bitrate->addItem(QStringLiteral("%1 kb/s").arg(kb), kb);
        } else if (!f.lossless) {
            for (int kb : {320, 256, 192, 160, 128, 96})
                m_bitrate->addItem(QStringLiteral("%1 kb/s").arg(kb), kb);
        }
        int idx = m_bitrate->findData(previous);
        if (idx < 0)
            idx = m_bitrate->findData(f.id == QLatin1String("opus") ? 160 : 256);
        if (idx < 0)
            idx = m_bitrate->findData(192);
        m_bitrate->setCurrentIndex(qMax(0, idx));
    }
    m_bitrate->setVisible(!f.lossless);
    m_bitrateLabel->setVisible(!f.lossless);
    const bool pcm = f.codec == QLatin1String("pcm");
    m_bitDepth->setVisible(pcm);
    m_bitDepthLabel->setVisible(pcm);
    m_cover->setEnabled(f.cover);
    QString hint;
    if (f.id == QLatin1String("mp3"))
        hint = tr("Le plus compatible : voitures, enceintes, téléphones. 192 kb/s suffit pour l'écoute, "
                  "320 kb/s ou V0 pour garder un maximum de détails.");
    else if (f.id == QLatin1String("m4a"))
        hint = tr("Meilleure qualité que le MP3 à débit égal, lu par tous les appareils Apple et Android.");
    else if (f.id == QLatin1String("opus"))
        hint = tr("Le plus efficace : excellent dès 128 kb/s. Moins compatible avec les anciens lecteurs.");
    else if (f.id == QLatin1String("flac") || f.id == QLatin1String("alac"))
        hint = tr("Sans perte : qualité identique à la source, environ deux fois plus léger que le WAV. "
                  "Convertir un MP3 en FLAC ne rajoute pas de qualité.");
    else if (pcm)
        hint = tr("Non compressé, idéal pour le montage ou la gravure de CD. Fichiers volumineux.");
    m_hint->setText(hint);
    m_outputDir->setEnabled(!m_sameFolder->isChecked());
}

audioconv::Settings AudioConvPage::settings() const
{
    audioconv::Settings s;
    s.format = m_format->currentData().toString();
    const int b = m_bitrate->currentData().toInt();
    if (b < 0) {
        s.bitrateKbps = 0;
        s.vbrQuality = -b - 1;
    } else {
        s.bitrateKbps = b;
    }
    s.bitDepth = m_bitDepth->currentData().toInt();
    s.sampleRate = m_sampleRate->currentData().toInt();
    s.channels = m_channels->currentData().toInt();
    s.normalize = m_normalize->isChecked();
    s.keepMetadata = m_metadata->isChecked();
    s.keepCover = m_cover->isChecked();
    return s;
}

void AudioConvPage::saveSettings() const
{
    if (m_loading)
        return;
    QSettings().setValue("audioconv/settings", QJsonDocument(settings().toJson()).toJson(QJsonDocument::Compact));
}

QString AudioConvPage::outputDir() const
{
    QString dir = QDir::fromNativeSeparators(m_outputDir->text().trimmed());
    return dir.isEmpty() ? QDir::fromNativeSeparators(defaultOutputDir()) : dir;
}

// ---------------------------------------------------------------------------
// File
// ---------------------------------------------------------------------------

void AudioConvPage::openFiles(const QStringList &files)
{
    addFiles(files);
}

void AudioConvPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void AudioConvPage::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &u : event->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    addFiles(paths);
}

void AudioConvPage::addFiles(const QStringList &paths)
{
    QStringList files;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                if (isMediaFile(f))
                    files << f;
            }
        } else if (fi.isFile()) {
            files << fi.absoluteFilePath();
        }
    }
    for (const QString &f : files) {
        bool known = false;
        for (const Job &j : m_jobs)
            known = known || j.input == f;
        if (known)
            continue;
        Job job;
        job.input = f;
        m_jobs.push_back(job);
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto *name = new QTableWidgetItem(QFileInfo(f).fileName());
        name->setToolTip(QDir::toNativeSeparators(f));
        m_table->setItem(row, ColFile, name);
        m_table->setItem(row, ColSource, new QTableWidgetItem(tr("Analyse…")));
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

        const QString ffprobe = ffmpeg::ffprobePath();
        if (ffprobe.isEmpty()) {
            m_jobs[row].state = Job::Waiting;
            updateRow(row);
            continue;
        }
        m_probes->run(ffprobe, ffmpeg::probeArguments(f), [this, f](int code, const QByteArray &out, const QByteArray &) {
            for (int i = 0; i < m_jobs.size(); ++i) {
                Job &job = m_jobs[i];
                if (job.input != f || job.state != Job::Probing)
                    continue;
                job.info = code == 0 ? MediaInfo::fromProbeJson(out) : MediaInfo();
                if (!job.info.valid || !job.info.hasAudio) {
                    job.state = Job::Failed;
                    job.message = tr("Aucune piste audio");
                } else {
                    job.state = Job::Waiting;
                }
                updateRow(i);
                if (m_running)
                    schedule();
                break;
            }
        });
    }
    updateSummary();
}

void AudioConvPage::updateRow(int row)
{
    const Job &job = m_jobs.at(row);
    m_table->item(row, ColSource)->setText(job.state == Job::Probing ? tr("Analyse…") : sourceLabel(job.info));
    if (auto *holder = m_table->cellWidget(row, ColProgress))
        if (auto *bar = holder->findChild<QProgressBar *>())
            bar->setValue(int(job.progress * 1000));
    QString state;
    QColor color = theme::textMuted;
    switch (job.state) {
    case Job::Probing: state = tr("Analyse…"); break;
    case Job::Waiting: state = tr("Prêt"); break;
    case Job::Running: state = QStringLiteral("%1 %").arg(int(job.progress * 100)); color = theme::text; break;
    case Job::Done: state = tr("Terminé"); color = theme::success; break;
    case Job::Failed: state = tr("Échec"); color = theme::danger; break;
    case Job::Canceled: state = tr("Annulé"); break;
    }
    QTableWidgetItem *it = m_table->item(row, ColState);
    it->setText(state);
    it->setForeground(color);
    it->setToolTip(job.message);
    if (job.state == Job::Done)
        m_table->item(row, ColFile)->setToolTip(QDir::toNativeSeparators(job.output));
    updateSummary();
}

void AudioConvPage::updateSummary()
{
    const bool empty = m_jobs.isEmpty();
    m_emptyHint->setVisible(empty);
    m_table->setVisible(!empty);
    int done = 0, failed = 0, ready = 0;
    for (const Job &j : m_jobs) {
        done += j.state == Job::Done;
        failed += j.state == Job::Failed;
        ready += j.state == Job::Waiting || j.state == Job::Probing;
    }
    QStringList parts;
    parts << tr("%n fichier(s)", nullptr, int(m_jobs.size()));
    if (done)
        parts << tr("%n converti(s)", nullptr, done);
    if (failed)
        parts << tr("%n en échec", nullptr, failed);
    m_summary->setText(empty ? QString() : parts.join(QStringLiteral(" · ")));
    m_startButton->setEnabled(!m_running && ready > 0);
    m_stopButton->setEnabled(m_running);
}

void AudioConvPage::start()
{
    if (ffmpeg::ffmpegPath().isEmpty()) {
        m_summary->setText(tr("FFmpeg est introuvable : indiquez son dossier dans les Paramètres."));
        return;
    }
    if (!m_sameFolder->isChecked() && !QDir().mkpath(outputDir())) {
        m_summary->setText(tr("Le dossier de destination est inaccessible."));
        return;
    }
    m_running = true;
    AppEvents::instance()->setConversionRunning(true);
    schedule();
}

void AudioConvPage::schedule()
{
    if (!m_running) {
        updateSummary();
        return;
    }
    const audioconv::Settings s = settings();
    const audioconv::Format f = audioconv::format(s.format);
    for (int r = 0; r < m_runners.size(); ++r) {
        if (m_runnerJob.at(r) >= 0)
            continue;
        int next = -1;
        for (int i = 0; i < m_jobs.size(); ++i)
            if (m_jobs.at(i).state == Job::Waiting) {
                next = i;
                break;
            }
        if (next < 0)
            break;
        Job &job = m_jobs[next];
        QStringList reserved;
        for (const Job &j : m_jobs)
            if (!j.output.isEmpty() && (j.state == Job::Running || j.state == Job::Done))
                reserved << j.output;
        job.output = audioconv::outputPath(job.input, m_sameFolder->isChecked() ? QString() : outputDir(),
                                           f.extension, reserved);
        job.state = Job::Running;
        job.progress = 0;
        job.message.clear();
        m_runnerJob[r] = next;
        updateRow(next);
        m_runners[r]->start(audioconv::buildArguments(s, job.input, job.output, job.info.sampleRate),
                            job.info.duration, job.output);
    }
    bool busy = false;
    for (int j : m_runnerJob)
        busy = busy || j >= 0;
    if (!busy) {
        m_running = false;
        AppEvents::instance()->setConversionRunning(false);
    }
    updateSummary();
}

void AudioConvPage::stop()
{
    m_running = false;
    for (ConversionRunner *r : m_runners)
        r->cancel();
    AppEvents::instance()->setConversionRunning(false);
    updateSummary();
}

} // namespace mt
