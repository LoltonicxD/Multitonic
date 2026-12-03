#include "tools/converter/ConverterPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/ProcessPool.h"
#include "core/Ui.h"
#include "tools/converter/ConversionRunner.h"

#include <QApplication>
#include <algorithm>
#include <functional>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>

namespace mt {

namespace {

enum Column { ColFile, ColSource, ColOutput, ColState, ColumnCount };

using Scan = ConversionSettings::ScanMode;
using Method = ConversionSettings::FpsMethod;
using Quality = ConversionSettings::Quality;
using Speed = ConversionSettings::Speed;

QComboBox *combo(QWidget *parent = nullptr)
{
    auto *c = new QComboBox(parent);
    c->setMinimumContentsLength(14);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    return c;
}

void selectData(QComboBox *c, const QVariant &value)
{
    const int i = c->findData(value);
    if (i >= 0)
        c->setCurrentIndex(i);
}

QString quoteArg(const QString &a)
{
    if (a.isEmpty() || a.contains(QRegularExpression(QStringLiteral("[\\s\"'(),;:=]"))))
        return '"' + QString(a).replace('"', QStringLiteral("\\\"")) + '"';
    return a;
}

QStringList collectFiles(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                out << it.next();
        } else if (fi.isFile()) {
            out << fi.absoluteFilePath();
        }
    }
    return out;
}

struct Preset
{
    QString name;
    ConversionSettings settings;
};

QVector<Preset> presets()
{
    QVector<Preset> list;
    ConversionSettings s;

    s = {};
    s.targetHeight = 1080; s.scan = Scan::Progressive; s.audioBitrateKbps = 192;
    list.append({QObject::tr("YouTube / web — 1080p H.264"), s});

    s = {};
    s.targetHeight = 720; s.scan = Scan::Progressive; s.quality = Quality::Balanced;
    s.speed = Speed::Fast; s.audioBitrateKbps = 128;
    list.append({QObject::tr("Partage léger — 720p H.264"), s});

    s = {};
    s.targetHeight = 720; s.scan = Scan::Progressive; s.targetSizeMB = 24; s.audioBitrateKbps = 128;
    list.append({QObject::tr("Envoi léger — 25 Mo max (Discord, e-mail)"), s});

    s = {};
    s.container = "mkv"; s.videoCodec = "libx265"; s.speed = Speed::Slow;
    list.append({QObject::tr("Archivage compact — H.265"), s});

    s = {};
    s.container = "mov"; s.videoCodec = "prores_ks"; s.audioCodec = "pcm_s16le";
    list.append({QObject::tr("Montage — Apple ProRes 422"), s});

    s = {};
    s.container = "mkv"; s.scan = Scan::ProgressiveDouble; s.quality = Quality::Maximum;
    s.audioCodec = "copy";
    list.append({QObject::tr("Désentrelacer TV / DVD (50i → 50p)"), s});

    s = {};
    s.scan = Scan::Interlaced; s.frameRate = 25;
    s.targetHeight = 1080; s.videoCodec = "libx264"; s.quality = Quality::Maximum;
    list.append({QObject::tr("Diffusion — 1080i50 H.264"), s});

    s = {};
    s.frameRate = 60; s.fpsMethod = Method::Interpolate;
    list.append({QObject::tr("Fluidifier en 60 i/s (interpolation)"), s});

    s = {};
    s.container = "mp3"; s.videoCodec = "none"; s.audioCodec = "libmp3lame"; s.audioBitrateKbps = 320;
    list.append({QObject::tr("Extraire l'audio — MP3 320 kb/s"), s});
    return list;
}

QString stateText(int state)
{
    switch (state) {
    case 0: return QObject::tr("En attente");
    case 1: return QObject::tr("Analyse…");
    case 2: return QObject::tr("Conversion…");
    case 3: return QObject::tr("Terminé");
    case 4: return QObject::tr("Échec");
    case 5: return QObject::tr("Annulé");
    }
    return {};
}

} // namespace

ConverterPage::ConverterPage(QWidget *parent)
    : ToolPage(parent), m_probes(new ProcessPool(3, this)), m_runner(new ConversionRunner(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(18);
    root->addLayout(ui::pageHeader(
        QStringLiteral("convert"), theme::accentAlt, tr("Convertisseur de médias"),
        tr("Changez le codec, la résolution, le balayage (i ↔ p) et la cadence d'images. "
           "Glissez-déposez des fichiers ou des dossiers ici.")));

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    splitter->addWidget(buildQueuePanel());
    splitter->addWidget(buildSettingsPanel());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({820, 380});
    root->addWidget(splitter, 1);

    connect(m_runner, &ConversionRunner::progress, this, [this](double ratio, double speed, double eta) {
        if (m_currentJob < 0 || m_currentJob >= m_jobs.size())
            return;
        Job &job = m_jobs[m_currentJob];
        job.progress = ratio;
        QStringList parts;
        if (speed > 0)
            parts << QStringLiteral("×%1").arg(QLocale().toString(speed, 'f', 1));
        if (eta > 0)
            parts << tr("reste %1").arg(fmt::duration(eta));
        job.message = parts.join(QStringLiteral(" · "));
        updateRow(m_currentJob);
    });
    connect(m_runner, &ConversionRunner::finished, this, [this](bool ok, const QString &error) {
        if (m_currentJob >= 0 && m_currentJob < m_jobs.size()) {
            Job &job = m_jobs[m_currentJob];
            if (ok) {
                job.state = Job::Done;
                job.progress = 1;
                job.message.clear();
                if (m_addToLibrary->isChecked())
                    emit AppEvents::instance()->filesSentToTool(QStringLiteral("library"), {job.output});
            } else {
                job.state = error == tr("Annulée") ? Job::Canceled : Job::Failed;
                job.message = error;
            }
            updateRow(m_currentJob);
        }
        m_currentJob = -1;
        if (m_running)
            runNext();
    });
    connect(AppEvents::instance(), &AppEvents::ffmpegConfigurationChanged, this,
            &ConverterPage::detectEncoders);

    // Restaure les derniers réglages de destination.
    QSettings st;
    m_sameFolder->setChecked(st.value("converter/sameFolder", true).toBool());
    m_outputDir->setText(st.value("converter/outputDir",
                                  QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
                                      .filePath(QStringLiteral("Multitonic"))).toString());
    m_addToLibrary->setChecked(st.value("converter/addToLibrary", false).toBool());
    connect(m_addToLibrary, &QCheckBox::toggled, this,
            [](bool on) { QSettings().setValue("converter/addToLibrary", on); });
    const QByteArray saved = st.value("converter/settings").toByteArray();
    const int savedPreset = st.value("converter/preset", 1).toInt();
    if (!saved.isEmpty()) {
        applySettings(ConversionSettings::fromJson(QJsonDocument::fromJson(saved).object()));
        const QSignalBlocker block(m_preset);
        m_preset->setCurrentIndex(qBound(0, savedPreset, m_preset->count() - 1));
    } else {
        m_preset->setCurrentIndex(1);
    }
    updateEnabledState();
    refreshAll();
    detectEncoders();
}

// ---------------------------------------------------------------------------
// Construction de l'interface
// ---------------------------------------------------------------------------

QWidget *ConverterPage::buildQueuePanel()
{
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);

    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("File d'attente"), "SectionTitle"));
    top->addStretch();
    auto *add = ui::button(tr("Ajouter des fichiers"), QStringLiteral("plus"));
    auto *addFolder = ui::button(tr("Dossier"), QStringLiteral("folder"));
    m_removeButton = ui::iconButton(QStringLiteral("trash"), tr("Retirer la sélection"));
    m_clearButton = ui::iconButton(QStringLiteral("x"), tr("Vider la liste"));
    top->addWidget(add);
    top->addWidget(addFolder);
    top->addWidget(m_removeButton);
    top->addWidget(m_clearButton);
    v->addLayout(top);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("FICHIER"), tr("SOURCE"), tr("SORTIE"), tr("ÉTAT")});
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->setTextElideMode(Qt::ElideRight);
    m_table->verticalHeader()->setDefaultSectionSize(44);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setSectionResizeMode(ColFile, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColSource, QHeaderView::Interactive);
    m_table->setColumnWidth(ColSource, 175);
    m_table->horizontalHeader()->setSectionResizeMode(ColOutput, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColState, QHeaderView::Fixed);
    m_table->setColumnWidth(ColState, 140);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);

    m_emptyHint = new QWidget;
    auto *eh = new QVBoxLayout(m_emptyHint);
    eh->addStretch();
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(QStringLiteral("upload"), theme::textMuted, 40));
    icon->setAlignment(Qt::AlignCenter);
    eh->addWidget(icon);
    auto *hint = ui::label(tr("Déposez vos vidéos ici\nou cliquez sur « Ajouter des fichiers »"), "Muted");
    hint->setAlignment(Qt::AlignCenter);
    eh->addWidget(hint);
    eh->addStretch();

    v->addWidget(m_emptyHint, 1);
    v->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_summary = ui::label(QString(), "Muted");
    bottom->addWidget(m_summary, 1);
    m_openOutput = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    bottom->addWidget(m_openOutput);
    connect(m_openOutput, &QPushButton::clicked, this, [this] {
        for (int i = int(m_jobs.size()) - 1; i >= 0; --i)
            if (m_jobs.at(i).state == Job::Done) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_jobs.at(i).output).absolutePath()));
                return;
            }
    });
    m_stopButton = ui::button(tr("Arrêter"), QStringLiteral("stop"));
    m_stopButton->setProperty("danger", true);
    m_startButton = ui::button(tr("Lancer la conversion"), QStringLiteral("play"), true);
    m_startButton->setMinimumWidth(200);
    bottom->addWidget(m_stopButton);
    bottom->addWidget(m_startButton);
    v->addLayout(bottom);

    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Ajouter des médias"), QSettings().value("converter/lastOpenDir").toString(),
            tr("Médias (*.mp4 *.mkv *.mov *.avi *.webm *.mts *.m2ts *.ts *.mxf *.mpg *.mpeg *.vob *.wmv *.flv *.m4v *.3gp *.dv *.mp3 *.wav *.flac *.m4a *.aac *.ogg *.opus);;Tous les fichiers (*)"));
        if (!files.isEmpty()) {
            QSettings().setValue("converter/lastOpenDir", QFileInfo(files.first()).absolutePath());
            addFiles(files);
        }
    });
    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Ajouter un dossier"));
        if (!dir.isEmpty())
            addFiles({dir});
    });
    connect(m_removeButton, &QPushButton::clicked, this, &ConverterPage::removeSelected);
    connect(m_clearButton, &QPushButton::clicked, this, &ConverterPage::clearQueue);
    connect(m_startButton, &QPushButton::clicked, this, &ConverterPage::startQueue);
    connect(m_stopButton, &QPushButton::clicked, this, &ConverterPage::stopQueue);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        updateCommandPreview();
        updateEnabledState();
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const Job &job = m_jobs.at(row);
        const QString target = job.state == Job::Done ? job.output : job.input;
        QDesktopServices::openUrl(QUrl::fromLocalFile(target));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int row = m_table->rowAt(pos.y());
        if (row < 0)
            return;
        const Job job = m_jobs.at(row);
        QMenu menu(this);
        menu.addAction(icons::icon("play"), tr("Lire la source"), this, [job] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(job.input));
        });
        if (job.state == Job::Done) {
            menu.addAction(icons::icon("play"), tr("Lire le résultat"), this, [job] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(job.output));
            });
            menu.addAction(icons::icon("folder"), tr("Ouvrir le dossier de sortie"), this, [job] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(job.output).absolutePath()));
            });
            menu.addAction(icons::icon("film"), tr("Ajouter au dépôt de vidéos"), this, [job] {
                emit AppEvents::instance()->openToolRequested(QStringLiteral("library"), {job.output});
            });
        }
        if (!m_running) {
            menu.addSeparator();
            menu.addAction(icons::icon("trash"), tr("Retirer"), this, &ConverterPage::removeSelected);
        }
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });
    return panel;
}

QWidget *ConverterPage::buildSettingsPanel()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(360);

    m_settingsPanel = new QWidget;
    auto *v = new QVBoxLayout(m_settingsPanel);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);

    auto makeForm = [](QGroupBox *box) {
        auto *f = new QFormLayout(box);
        f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        f->setHorizontalSpacing(14);
        f->setVerticalSpacing(10);
        return f;
    };

    // --- Préréglage ---
    auto *presetBox = new QGroupBox(tr("PRÉRÉGLAGE"));
    auto *pf = makeForm(presetBox);
    m_preset = combo();
    m_preset->addItem(icons::icon("settings", theme::textMuted), tr("Personnalisé"));
    for (const Preset &p : presets())
        m_preset->addItem(icons::icon("sparkles", theme::accent), p.name);
    pf->addRow(tr("Profil"), m_preset);
    v->addWidget(presetBox);

    // --- Format & codecs ---
    auto *formatBox = new QGroupBox(tr("FORMAT ET CODEC VIDÉO"));
    auto *ff = makeForm(formatBox);
    m_container = combo();
    for (const Choice &c : conversion::containers())
        m_container->addItem(c.label, c.value);
    m_videoCodec = combo();
    for (const Choice &c : conversion::videoCodecs())
        m_videoCodec->addItem(c.label, c.value);
    m_quality = combo();
    m_quality->addItem(tr("Maximale (fichiers lourds)"), int(Quality::Maximum));
    m_quality->addItem(tr("Haute"), int(Quality::High));
    m_quality->addItem(tr("Équilibrée"), int(Quality::Balanced));
    m_quality->addItem(tr("Compacte (fichiers légers)"), int(Quality::Compact));
    m_quality->addItem(tr("Taille de fichier cible…"), 99);
    m_targetSize = new QDoubleSpinBox;
    m_targetSize->setRange(1, 100000);
    m_targetSize->setDecimals(0);
    m_targetSize->setValue(25);
    m_targetSize->setSuffix(tr(" Mo par fichier"));
    m_targetSize->setToolTip(tr("Le débit vidéo est calculé à partir de la durée pour viser cette taille."));
    m_speed = combo();
    m_speed->addItem(tr("Lente — meilleure compression"), int(Speed::Slow));
    m_speed->addItem(tr("Normale"), int(Speed::Medium));
    m_speed->addItem(tr("Rapide"), int(Speed::Fast));
    ff->addRow(tr("Conteneur"), m_container);
    ff->addRow(tr("Codec vidéo"), m_videoCodec);
    ff->addRow(tr("Qualité"), m_quality);
    ff->addRow(QString(), m_targetSize);
    ff->addRow(tr("Vitesse"), m_speed);
    v->addWidget(formatBox);

    // --- Image : résolution, balayage, cadence ---
    auto *imageBox = new QGroupBox(tr("IMAGE"));
    auto *imf = makeForm(imageBox);
    m_resolution = combo();
    m_resolution->addItem(tr("Identique à la source"), 0);
    m_resolution->addItem(tr("2160 — 4K UHD"), 2160);
    m_resolution->addItem(tr("1440 — QHD"), 1440);
    m_resolution->addItem(tr("1080 — Full HD"), 1080);
    m_resolution->addItem(tr("720 — HD"), 720);
    m_resolution->addItem(tr("576 — PAL / DVD"), 576);
    m_resolution->addItem(tr("480 — NTSC / DVD"), 480);
    m_resolution->addItem(tr("360 — basse définition"), 360);
    m_resolution->addItem(tr("Personnalisée…"), -1);
    m_resolution->setToolTip(tr("Hauteur de l'image en lignes. La largeur suit les proportions de la source."));

    m_customSizeRow = new QWidget;
    auto *cs = new QHBoxLayout(m_customSizeRow);
    cs->setContentsMargins(0, 0, 0, 0);
    m_customWidth = new QSpinBox;
    m_customHeight = new QSpinBox;
    for (QSpinBox *sb : {m_customWidth, m_customHeight}) {
        sb->setRange(16, 8192);
        sb->setSingleStep(2);
        sb->setSuffix(QStringLiteral(" px"));
    }
    m_customWidth->setValue(1920);
    m_customHeight->setValue(1080);
    cs->addWidget(m_customWidth, 1);
    cs->addWidget(ui::label(QStringLiteral("×"), "Muted"));
    cs->addWidget(m_customHeight, 1);

    m_scan = combo();
    m_scan->addItem(tr("Identique à la source"), int(Scan::Keep));
    m_scan->addItem(tr("Progressif (p) — désentrelacer"), int(Scan::Progressive));
    m_scan->addItem(tr("Progressif double cadence (50i → 50p)"), int(Scan::ProgressiveDouble));
    m_scan->addItem(tr("Entrelacé (i) — trame haute d'abord"), int(Scan::Interlaced));
    m_scan->setToolTip(tr("i = entrelacé (TV, caméscopes), p = progressif (web, écrans).\n"
                          "« Double cadence » crée une image par trame : plus fluide."));

    m_fps = combo();
    m_fps->addItem(tr("Identique à la source"), 0.0);
    for (double r : {23.976, 24.0, 25.0, 29.97, 30.0, 48.0, 50.0, 59.94, 60.0, 100.0, 120.0})
        m_fps->addItem(tr("%1 images/s").arg(fmt::rate(r)), r);
    m_fps->addItem(tr("Personnalisée…"), -1.0);
    m_customFps = new QDoubleSpinBox;
    m_customFps->setRange(1, 240);
    m_customFps->setDecimals(3);
    m_customFps->setValue(25);
    m_customFps->setSuffix(tr(" images/s"));
    m_fpsMethod = combo();
    m_fpsMethod->addItem(tr("Supprimer / dupliquer des images (rapide)"), int(Method::DropDuplicate));
    m_fpsMethod->addItem(tr("Fondu entre images"), int(Method::Blend));
    m_fpsMethod->addItem(tr("Interpolation de mouvement (fluide, lent)"), int(Method::Interpolate));
    m_fpsHint = ui::label(QString(), "Muted");
    m_fpsHint->setWordWrap(true);

    imf->addRow(tr("Résolution"), m_resolution);
    imf->addRow(QString(), m_customSizeRow);
    imf->addRow(tr("Balayage"), m_scan);
    imf->addRow(tr("Cadence"), m_fps);
    imf->addRow(QString(), m_customFps);
    imf->addRow(tr("Méthode"), m_fpsMethod);
    imf->addRow(QString(), m_fpsHint);
    v->addWidget(imageBox);

    // --- Audio ---
    auto *audioBox = new QGroupBox(tr("AUDIO"));
    auto *af = makeForm(audioBox);
    m_audioCodec = combo();
    for (const Choice &c : conversion::audioCodecs())
        m_audioCodec->addItem(c.label, c.value);
    m_audioBitrate = combo();
    for (int kb : {96, 128, 160, 192, 256, 320})
        m_audioBitrate->addItem(QStringLiteral("%1 kb/s").arg(kb), kb);
    af->addRow(tr("Codec audio"), m_audioCodec);
    af->addRow(tr("Débit"), m_audioBitrate);
    v->addWidget(audioBox);

    // --- Destination ---
    auto *destBox = new QGroupBox(tr("DESTINATION"));
    auto *dv = new QVBoxLayout(destBox);
    m_sameFolder = new QCheckBox(tr("À côté du fichier source"));
    m_addToLibrary = new QCheckBox(tr("Ajouter les fichiers convertis au dépôt de vidéos"));
    auto *dirRow = new QHBoxLayout;
    m_outputDir = new QLineEdit;
    m_browseOutput = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    dirRow->addWidget(m_outputDir, 1);
    dirRow->addWidget(m_browseOutput);
    dv->addWidget(m_sameFolder);
    dv->addLayout(dirRow);
    dv->addWidget(m_addToLibrary);
    v->addWidget(destBox);

    m_warnings = new QLabel;
    m_warnings->setObjectName(QStringLiteral("WarningBox"));
    m_warnings->setWordWrap(true);
    v->addSpacing(8);
    v->addWidget(m_warnings);

    auto *cmdBox = new QGroupBox(tr("COMMANDE FFMPEG"));
    auto *cv = new QVBoxLayout(cmdBox);
    m_command = new QPlainTextEdit;
    m_command->setObjectName(QStringLiteral("Command"));
    m_command->setReadOnly(true);
    m_command->setFixedHeight(110);
    cv->addWidget(m_command);
    v->addWidget(cmdBox);
    v->addStretch();

    scroll->setWidget(m_settingsPanel);

    // Toute modification relance l'aperçu et repasse en « Personnalisé ».
    for (QComboBox *c : {m_container, m_videoCodec, m_quality, m_speed, m_resolution, m_scan, m_fps,
                         m_fpsMethod, m_audioCodec, m_audioBitrate})
        connect(c, &QComboBox::currentIndexChanged, this, &ConverterPage::onSettingsChanged);
    for (QSpinBox *sb : {m_customWidth, m_customHeight})
        connect(sb, &QSpinBox::valueChanged, this, &ConverterPage::onSettingsChanged);
    connect(m_customFps, &QDoubleSpinBox::valueChanged, this, &ConverterPage::onSettingsChanged);
    connect(m_targetSize, &QDoubleSpinBox::valueChanged, this, &ConverterPage::onSettingsChanged);
    connect(m_preset, &QComboBox::currentIndexChanged, this, &ConverterPage::applyPreset);
    connect(m_sameFolder, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("converter/sameFolder", on);
        updateEnabledState();
        refreshAll();
    });
    connect(m_outputDir, &QLineEdit::editingFinished, this, [this] {
        QSettings().setValue("converter/outputDir", m_outputDir->text());
        refreshAll();
    });
    connect(m_browseOutput, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier de destination"),
                                                              m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            QSettings().setValue("converter/outputDir", m_outputDir->text());
            refreshAll();
        }
    });
    return scroll;
}

// ---------------------------------------------------------------------------
// Réglages
// ---------------------------------------------------------------------------

ConversionSettings ConverterPage::settings() const
{
    ConversionSettings s;
    s.container = m_container->currentData().toString();
    s.videoCodec = m_videoCodec->currentData().toString();
    const int q = m_quality->currentData().toInt();
    s.quality = q == 99 ? Quality::High : Quality(q);
    s.targetSizeMB = q == 99 ? m_targetSize->value() : 0;
    s.speed = Speed(m_speed->currentData().toInt());
    const int res = m_resolution->currentData().toInt();
    if (res == -1) {
        s.customWidth = m_customWidth->value() & ~1;
        s.targetHeight = m_customHeight->value() & ~1;
    } else {
        s.targetHeight = res;
    }
    s.scan = Scan(m_scan->currentData().toInt());
    const double fps = m_fps->currentData().toDouble();
    s.frameRate = fps < 0 ? m_customFps->value() : fps;
    s.fpsMethod = Method(m_fpsMethod->currentData().toInt());
    s.audioCodec = m_audioCodec->currentData().toString();
    s.audioBitrateKbps = m_audioBitrate->currentData().toInt();
    return s;
}

void ConverterPage::applySettings(const ConversionSettings &s)
{
    m_applyingPreset = true;
    selectData(m_container, s.container);
    selectData(m_videoCodec, s.videoCodec);
    if (s.targetSizeMB > 0) {
        selectData(m_quality, 99);
        m_targetSize->setValue(s.targetSizeMB);
    } else {
        selectData(m_quality, int(s.quality));
    }
    selectData(m_speed, int(s.speed));
    if (s.customWidth > 0) {
        selectData(m_resolution, -1);
        m_customWidth->setValue(s.customWidth);
        m_customHeight->setValue(s.targetHeight);
    } else {
        selectData(m_resolution, s.targetHeight);
    }
    selectData(m_scan, int(s.scan));
    const int fpsIndex = m_fps->findData(s.frameRate);
    if (fpsIndex >= 0) {
        m_fps->setCurrentIndex(fpsIndex);
    } else {
        selectData(m_fps, -1.0);
        m_customFps->setValue(s.frameRate);
    }
    selectData(m_fpsMethod, int(s.fpsMethod));
    selectData(m_audioCodec, s.audioCodec);
    selectData(m_audioBitrate, s.audioBitrateKbps);
    m_applyingPreset = false;
    onSettingsChanged();
}

void ConverterPage::applyPreset(int index)
{
    if (index <= 0)
        return;
    const auto list = presets();
    if (index - 1 < list.size())
        applySettings(list.at(index - 1).settings);
}

void ConverterPage::onSettingsChanged()
{
    if (m_applyingPreset)
        return;
    // Une retouche manuelle repasse le profil en « Personnalisé » si elle s'en écarte.
    if (m_preset->currentIndex() > 0) {
        const auto list = presets();
        const ConversionSettings p = list.at(m_preset->currentIndex() - 1).settings;
        const ConversionSettings c = settings();
        const bool same = p.container == c.container && p.videoCodec == c.videoCodec
            && p.audioCodec == c.audioCodec && p.targetHeight == c.targetHeight
            && p.customWidth == c.customWidth && p.scan == c.scan
            && qFuzzyCompare(p.frameRate + 1, c.frameRate + 1) && p.fpsMethod == c.fpsMethod
            && p.quality == c.quality && p.speed == c.speed
            && p.audioBitrateKbps == c.audioBitrateKbps
            && qFuzzyCompare(p.targetSizeMB + 1, c.targetSizeMB + 1);
        if (!same) {
            const QSignalBlocker block(m_preset);
            m_preset->setCurrentIndex(0);
        }
    }
    // Mémorise les réglages pour la prochaine ouverture.
    QSettings st;
    st.setValue("converter/settings", QJsonDocument(settings().toJson()).toJson(QJsonDocument::Compact));
    st.setValue("converter/preset", m_preset->currentIndex());
    updateEnabledState();
    refreshAll();
}

void ConverterPage::updateEnabledState()
{
    const ConversionSettings s = settings();
    const bool video = s.reencodesVideo();
    for (QWidget *w : {static_cast<QWidget *>(m_quality), static_cast<QWidget *>(m_speed),
                       static_cast<QWidget *>(m_resolution), static_cast<QWidget *>(m_scan),
                       static_cast<QWidget *>(m_fps), static_cast<QWidget *>(m_fpsMethod),
                       static_cast<QWidget *>(m_customSizeRow), static_cast<QWidget *>(m_customFps)})
        w->setEnabled(video);
    m_videoCodec->setEnabled(!s.isAudioOnlyContainer());
    m_customSizeRow->setVisible(m_resolution->currentData().toInt() == -1);
    m_customFps->setVisible(m_fps->currentData().toDouble() < 0);
    m_targetSize->setVisible(m_quality->currentData().toInt() == 99);
    m_targetSize->setEnabled(video);
    m_fpsMethod->setEnabled(video && s.frameRate > 0);
    const bool lossy = QStringList{"aac", "libmp3lame", "libopus", "ac3"}.contains(s.audioCodec);
    m_audioBitrate->setEnabled(lossy);
    m_outputDir->setEnabled(!m_sameFolder->isChecked());
    m_browseOutput->setEnabled(!m_sameFolder->isChecked());

    if (s.scan == Scan::Interlaced)
        m_fpsHint->setText(tr("En entrelacé, chaque image contient deux trames : 25 images/s = 50i."));
    else if (s.scan == Scan::ProgressiveDouble)
        m_fpsHint->setText(tr("Une image par trame : une source 50i devient 50p."));
    else
        m_fpsHint->clear();
    m_fpsHint->setVisible(!m_fpsHint->text().isEmpty());

    const bool hasJobs = !m_jobs.isEmpty();
    bool runnable = false;
    for (const Job &j : m_jobs)
        runnable |= j.state != Job::Done && j.state != Job::Probing;
    m_settingsPanel->setEnabled(!m_running);
    m_startButton->setEnabled(!m_running && runnable && ffmpeg::isAvailable());
    m_stopButton->setVisible(m_running);
    bool anyDone = false;
    for (const Job &j : m_jobs)
        anyDone |= j.state == Job::Done;
    m_openOutput->setVisible(anyDone && !m_running);
    m_removeButton->setEnabled(!m_running && !m_table->selectedItems().isEmpty());
    m_clearButton->setEnabled(!m_running && hasJobs);
    m_table->setVisible(hasJobs);
    m_emptyHint->setVisible(!hasJobs);
}

void ConverterPage::detectEncoders()
{
    const QString program = ffmpeg::ffmpegPath();
    if (program.isEmpty()) {
        updateEnabledState();
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        p->deleteLater();
        QSet<QString> available;
        for (const QString &line : out.split('\n')) {
            const QStringList parts = line.simplified().split(' ');
            if (parts.size() >= 2 && parts[0].size() == 6)
                available.insert(parts[1]);
        }
        if (available.isEmpty())
            return;
        for (QComboBox *c : {m_videoCodec, m_audioCodec}) {
            auto *model = qobject_cast<QStandardItemModel *>(c->model());
            for (int i = 0; i < c->count(); ++i) {
                const QString enc = c->itemData(i).toString();
                if (enc == QLatin1String("copy") || enc == QLatin1String("none"))
                    continue;
                const bool ok = available.contains(enc);
                model->item(i)->setEnabled(ok);
                model->item(i)->setToolTip(ok ? QString() : tr("Cet encodeur n'est pas inclus dans votre FFmpeg."));
            }
        }
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(program, {"-hide_banner", "-encoders"});
}

// ---------------------------------------------------------------------------
// File d'attente
// ---------------------------------------------------------------------------

void ConverterPage::openFiles(const QStringList &files)
{
    addFiles(files);
}

void ConverterPage::addFiles(const QStringList &paths)
{
    QSet<QString> existing;
    for (const Job &j : m_jobs)
        existing.insert(j.input);

    const QString ffprobe = ffmpeg::ffprobePath();
    for (const QString &file : collectFiles(paths)) {
        if (existing.contains(file))
            continue;
        existing.insert(file);
        Job job;
        job.input = file;
        job.state = ffprobe.isEmpty() ? Job::Waiting : Job::Probing;
        m_jobs.append(job);
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        for (int c = 0; c < ColumnCount - 1; ++c)
            m_table->setItem(row, c, new QTableWidgetItem);
        auto *bar = new QProgressBar;
        bar->setRange(0, 1000);
        bar->setTextVisible(true);
        auto *cell = new QWidget;
        auto *cl = new QVBoxLayout(cell);
        cl->setContentsMargins(4, 9, 8, 9);
        bar->setMinimumHeight(22);
        cl->addWidget(bar);
        m_table->setCellWidget(row, ColState, cell);
        updateRow(row);

        if (!ffprobe.isEmpty()) {
            m_probes->run(ffprobe, ffmpeg::probeArguments(file),
                          [this, file](int code, const QByteArray &out, const QByteArray &) {
                for (int i = 0; i < m_jobs.size(); ++i) {
                    Job &j = m_jobs[i];
                    if (j.input != file || j.state != Job::Probing)
                        continue;
                    j.info = code == 0 ? MediaInfo::fromProbeJson(out) : MediaInfo();
                    j.state = Job::Waiting;
                    if (!j.info.valid) {
                        j.state = Job::Failed;
                        j.message = tr("Fichier illisible ou non pris en charge");
                    }
                    refreshAll();
                    break;
                }
            });
        }
    }
    refreshAll();
}

void ConverterPage::removeSelected()
{
    if (m_running)
        return;
    QList<int> rows;
    for (const QModelIndex &idx : m_table->selectionModel()->selectedRows())
        rows << idx.row();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int r : rows) {
        m_jobs.removeAt(r);
        m_table->removeRow(r);
    }
    refreshAll();
}

void ConverterPage::clearQueue()
{
    if (m_running)
        return;
    m_jobs.clear();
    m_table->setRowCount(0);
    refreshAll();
}

QString ConverterPage::outputDirectory() const
{
    return QDir::fromNativeSeparators(m_outputDir->text().trimmed());
}

QString ConverterPage::outputPathFor(const Job &job, const QSet<QString> &reserved) const
{
    const ConversionSettings s = settings();
    const QString dir = m_sameFolder->isChecked() || outputDirectory().isEmpty()
        ? QFileInfo(job.input).absolutePath()
        : outputDirectory();
    const QString name = s.suggestedFileName(job.input, job.info);
    const QFileInfo base(QDir(dir).filePath(name));
    QString candidate = base.absoluteFilePath();
    int n = 2;
    while (QFileInfo::exists(candidate) || reserved.contains(candidate)
           || QFileInfo(candidate) == QFileInfo(job.input)) {
        candidate = QDir(dir).filePath(QStringLiteral("%1 (%2).%3")
                                           .arg(base.completeBaseName()).arg(n++).arg(base.suffix()));
    }
    return candidate;
}

void ConverterPage::refreshAll()
{
    // Recalcule les noms de sortie prévus pour les tâches non terminées.
    QSet<QString> reserved;
    for (const Job &j : m_jobs)
        if (j.state == Job::Done || j.state == Job::Running)
            reserved.insert(j.output);
    for (int i = 0; i < m_jobs.size(); ++i) {
        Job &j = m_jobs[i];
        if (j.state != Job::Done && j.state != Job::Running) {
            j.output = outputPathFor(j, reserved);
            reserved.insert(j.output);
        }
        updateRow(i);
    }

    int done = 0, failed = 0;
    double total = 0;
    for (const Job &j : m_jobs) {
        done += j.state == Job::Done;
        failed += j.state == Job::Failed;
        total += j.info.duration;
    }
    if (m_jobs.isEmpty())
        m_summary->setText(ffmpeg::isAvailable() ? tr("Aucun fichier")
                                                 : tr("⚠ FFmpeg introuvable — voir Paramètres"));
    else
        m_summary->setText(tr("%n fichier(s)", nullptr, int(m_jobs.size()))
                           + QStringLiteral(" · %1").arg(fmt::duration(total))
                           + (done ? tr(" · %1 terminé(s)").arg(done) : QString())
                           + (failed ? tr(" · %1 échec(s)").arg(failed) : QString()));

    // Avertissements basés sur la première source sélectionnée (ou la première de la liste).
    const int row = currentRow();
    const MediaInfo info = row >= 0 ? m_jobs.at(row).info : MediaInfo();
    const QStringList warnings = settings().warnings(info);
    m_warnings->setText(QStringLiteral("⚠  ") + warnings.join(QStringLiteral("\n⚠  ")));
    m_warnings->setVisible(!warnings.isEmpty());
    updateCommandPreview();
    updateEnabledState();
}

int ConverterPage::currentRow() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty())
        return rows.first().row();
    return m_jobs.isEmpty() ? -1 : 0;
}

void ConverterPage::updateCommandPreview()
{
    const int row = currentRow();
    const QString in = row >= 0 ? m_jobs.at(row).input : tr("entrée.mov");
    const QString out = row >= 0 ? m_jobs.at(row).output
                                 : settings().suggestedFileName(QStringLiteral("entrée.mov"));
    const MediaInfo info = row >= 0 ? m_jobs.at(row).info : MediaInfo();
    QStringList args = settings().buildArguments(QFileInfo(in).fileName(), QFileInfo(out).fileName(), info);
    for (QString &a : args)
        a = quoteArg(a);
    m_command->setPlainText(QStringLiteral("ffmpeg ") + args.join(' '));
}

void ConverterPage::updateRow(int row)
{
    if (row < 0 || row >= m_jobs.size() || row >= m_table->rowCount())
        return;
    const Job &j = m_jobs.at(row);
    const QFileInfo in(j.input);

    auto *file = m_table->item(row, ColFile);
    file->setText(in.fileName());
    file->setToolTip(QDir::toNativeSeparators(j.input));
    file->setIcon(icons::icon(j.info.hasVideo || !j.info.valid ? "film" : "play", theme::textMuted));

    auto *src = m_table->item(row, ColSource);
    src->setText(j.info.valid ? j.info.shortDescription() + QStringLiteral(" · ")
                                    + fmt::duration(j.info.duration)
                              : QStringLiteral("—"));
    src->setForeground(theme::textMuted);

    auto *out = m_table->item(row, ColOutput);
    out->setText(QFileInfo(j.output).fileName());
    out->setToolTip(QDir::toNativeSeparators(j.output));

    auto *cell = m_table->cellWidget(row, ColState);
    auto *bar = cell ? cell->findChild<QProgressBar *>() : nullptr;
    if (!bar)
        return;
    bar->setValue(int(j.progress * 1000));
    QString text = stateText(j.state);
    if (j.state == Job::Running)
        text = QStringLiteral("%1 %").arg(int(j.progress * 100));
    bar->setFormat(text);
    bar->setToolTip(j.state == Job::Failed || j.state == Job::Running ? j.message : QString());
    QString chunk;
    if (j.state == Job::Done)
        chunk = QStringLiteral("QProgressBar::chunk { background: %1; }").arg(theme::success.name());
    else if (j.state == Job::Failed || j.state == Job::Canceled)
        chunk = QStringLiteral("QProgressBar::chunk { background: %1; }").arg(theme::danger.name());
    if (j.state == Job::Failed || j.state == Job::Canceled)
        bar->setValue(1000);
    bar->setStyleSheet(chunk);
}

void ConverterPage::startQueue()
{
    if (m_running)
        return;
    if (!ffmpeg::isAvailable()) {
        emit AppEvents::instance()->statusMessage(tr("FFmpeg est introuvable : configurez-le dans les Paramètres."));
        return;
    }
    // Les tâches en échec ou annulées sont relancées ; les terminées sont conservées.
    for (Job &j : m_jobs) {
        if ((j.state == Job::Failed && j.info.valid) || j.state == Job::Canceled) {
            j.state = Job::Waiting;
            j.progress = 0;
            j.message.clear();
        }
    }
    refreshAll();
    setRunning(true);
    updateEnabledState();
    runNext();
}

void ConverterPage::setRunning(bool running)
{
    m_running = running;
    AppEvents::instance()->setConversionRunning(running);
}

void ConverterPage::stopQueue()
{
    setRunning(false);
    m_runner->cancel();
    updateEnabledState();
}

void ConverterPage::runNext()
{
    int next = -1;
    for (int i = 0; i < m_jobs.size(); ++i) {
        if (m_jobs.at(i).state == Job::Waiting) {
            next = i;
            break;
        }
    }
    if (next < 0) {
        setRunning(false);
        refreshAll();
        int done = 0;
        for (const Job &j : m_jobs)
            done += j.state == Job::Done;
        emit AppEvents::instance()->statusMessage(tr("Conversion terminée : %1 fichier(s) prêt(s).").arg(done));
        QApplication::alert(window());
        return;
    }

    Job &job = m_jobs[next];
    QDir().mkpath(QFileInfo(job.output).absolutePath());
    job.state = Job::Running;
    job.progress = 0;
    job.message.clear();
    m_currentJob = next;
    updateRow(next);
    m_table->scrollToItem(m_table->item(next, 0));
    const ConversionSettings s = settings();
    m_runner->start(s.buildArguments(job.input, job.output, job.info), job.info.duration, job.output);
}

// ---------------------------------------------------------------------------
// Glisser-déposer
// ---------------------------------------------------------------------------

void ConverterPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() && !m_running)
        event->acceptProposedAction();
}

void ConverterPage::dropEvent(QDropEvent *event)
{
    QStringList files;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile())
            files << url.toLocalFile();
    addFiles(files);
    event->acceptProposedAction();
}

} // namespace mt
