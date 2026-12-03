#include "tools/audio/AudioPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/MediaInfo.h"
#include "core/Ui.h"
#include "tools/audio/AudioDialogs.h"
#include "tools/audio/AudioEngine.h"
#include "tools/audio/AudioIO.h"
#include "tools/audio/TrackView.h"
#include "tools/audio/WaveformCache.h"

#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStandardPaths>
#include <QToolButton>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

namespace mt::audio {

namespace {

constexpr int kMaxHistory = 100;
const QColor kAccent(0x2D, 0xD4, 0xBF);

QToolButton *toolButton(const QString &icon, const QString &tip, bool checkable = false)
{
    auto *b = new QToolButton;
    b->setIcon(checkable ? icons::stateful(icon, theme::text, theme::onAccent) : icons::icon(icon, theme::text));
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setAutoRaise(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setFixedSize(34, 32);
    return b;
}

QToolButton *menuButton(const QString &icon, const QString &text, QMenu *menu)
{
    auto *b = new QToolButton;
    b->setIcon(icons::icon(icon, theme::text));
    b->setIconSize(QSize(16, 16));
    b->setText(text);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setPopupMode(QToolButton::InstantPopup);
    b->setMenu(menu);
    b->setAutoRaise(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setMinimumHeight(32);
    return b;
}

QFrame *separator()
{
    auto *f = new QFrame;
    f->setFrameShape(QFrame::VLine);
    f->setFixedWidth(1);
    f->setStyleSheet(QStringLiteral("background:%1;border:none;").arg(theme::border.name()));
    f->setFixedHeight(24);
    return f;
}

QFrame *panel()
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("EditorPanel"));
    return f;
}

int probeRate(const QString &path)
{
    const QString probe = ffmpeg::ffprobePath();
    if (probe.isEmpty())
        return 0;
    QProcess p;
    p.start(probe, ffmpeg::probeArguments(path));
    if (!p.waitForFinished(20000))
        return 0;
    return MediaInfo::fromProbeJson(p.readAllStandardOutput()).sampleRate;
}

QString projectFilter()
{
    return QObject::tr("Projet audio Multitonic (*.mtaudio)");
}

} // namespace

AudioPage::AudioPage(QWidget *parent) : ToolPage(parent), m_engine(new AudioEngine(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    m_project.rate = prefs::defaultRate();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 14);
    root->setSpacing(10);

    QHBoxLayout *header = ui::pageHeader(QStringLiteral("audio-wave"), kAccent, tr("Studio audio"), QString(), &m_subtitle);
    auto *newButton = ui::iconButton(QStringLiteral("file-plus"), tr("Nouveau projet (Ctrl+N)"));
    auto *openButton = ui::iconButton(QStringLiteral("folder"), tr("Ouvrir un projet audio (Ctrl+O)"));
    auto *saveButton = ui::iconButton(QStringLiteral("save"), tr("Enregistrer le projet (Ctrl+S)"));
    m_undoButton = ui::iconButton(QStringLiteral("undo"), tr("Annuler (Ctrl+Z)"));
    m_redoButton = ui::iconButton(QStringLiteral("redo"), tr("Rétablir (Ctrl+Y)"));
    auto *importButton = ui::button(tr("Importer"), QStringLiteral("upload"));
    importButton->setToolTip(tr("Importer des sons ou le son de vidéos (Ctrl+Maj+I)"));
    auto *exportButton = ui::button(tr("Exporter"), QStringLiteral("download"), true);
    exportButton->setToolTip(tr("Exporter en WAV, MP3, FLAC, OGG, Opus, M4A… (Ctrl+Maj+E)"));
    for (QWidget *w : std::initializer_list<QWidget *>{newButton, openButton, saveButton})
        header->addWidget(w, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_undoButton, 0, Qt::AlignVCenter);
    header->addWidget(m_redoButton, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(importButton, 0, Qt::AlignVCenter);
    header->addWidget(exportButton, 0, Qt::AlignVCenter);
    root->addLayout(header);
    connect(newButton, &QPushButton::clicked, this, &AudioPage::newProject);
    connect(openButton, &QPushButton::clicked, this, &AudioPage::openProject);
    connect(saveButton, &QPushButton::clicked, this, [this] { saveProject(); });
    connect(m_undoButton, &QPushButton::clicked, this, &AudioPage::undo);
    connect(m_redoButton, &QPushButton::clicked, this, &AudioPage::redo);
    connect(importButton, &QPushButton::clicked, this, &AudioPage::importFiles);
    connect(exportButton, &QPushButton::clicked, this, &AudioPage::exportAudio);

    m_tracks = new TrackArea;
    root->addWidget(buildToolbar());

    auto *trackPanel = panel();
    auto *tv = new QVBoxLayout(trackPanel);
    tv->setContentsMargins(1, 1, 1, 1);
    tv->addWidget(m_tracks);
    root->addWidget(trackPanel, 1);
    root->addWidget(buildStatusBar());

    m_tracks->setProject(&m_project);
    m_tracks->setTool(TrackArea::Tool::Select);
    connect(m_tracks, &TrackArea::selectionChanged, this, &AudioPage::updateSelectionFields);
    connect(m_tracks, &TrackArea::seekRequested, this, &AudioPage::seek);
    connect(m_tracks, &TrackArea::trackEdited, this, [this](const QString &what) { commit(what); });
    connect(m_tracks, &TrackArea::trackMenuRequested, this, &AudioPage::showTrackMenu);
    connect(m_tracks, &TrackArea::trackRemoveRequested, this, &AudioPage::removeTrack);

    // ----- Moteur -----
    connect(m_engine, &AudioEngine::positionChanged, this, [this](qint64 pos) {
        m_tracks->setPlayhead(pos, true);
        m_timecode->setText(formatTime(double(pos) / m_project.rate));
    });
    connect(m_engine, &AudioEngine::playbackStarted, this, [this] {
        m_playButton->setIcon(icons::icon(QStringLiteral("pause"), theme::text));
    });
    connect(m_engine, &AudioEngine::playbackStopped, this, [this] {
        m_playButton->setIcon(icons::icon(QStringLiteral("play"), theme::text));
        if (!m_engine->isRecording())
            m_tracks->clearPlayhead();
        m_playMeter->reset();
        m_timecode->setText(formatTime(double(cursor()) / m_project.rate));
    });
    connect(m_engine, &AudioEngine::outputLevels, m_playMeter, &LevelMeter::setLevels);
    connect(m_engine, &AudioEngine::inputLevels, m_recordMeter, &LevelMeter::setLevels);
    connect(m_engine, &AudioEngine::recordingGrew, this, [this] {
        if (m_recordTrackId.isEmpty())
            return;
        if (Track *t = m_project.find(m_recordTrackId)) {
            const qint64 recorded = t->length();
            const qint64 pos = m_recordStart + qint64(double(recorded) * m_project.rate / std::max(1, m_engine->recordingRate()));
            m_tracks->setPlayhead(pos, true);
            m_timecode->setText(formatTime(double(pos) / m_project.rate));
            m_tracks->update();
        }
    });
    connect(m_engine, &AudioEngine::problem, this, [](const QString &msg) { emit AppEvents::instance()->statusMessage(msg); });

    setupShortcuts();
    resetHistory();
    refresh();
}

AudioPage::~AudioPage()
{
    m_engine->stop();
    m_engine->stopRecording();
}

// ---------------------------------------------------------------------------
// Construction de l'interface
// ---------------------------------------------------------------------------

QWidget *AudioPage::buildToolbar()
{
    auto *f = panel();
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(10, 6, 10, 6);
    v->setSpacing(4);

    // Ligne 1 : transport, vitesse, volume général, vumètres
    auto *row1 = new QHBoxLayout;
    row1->setSpacing(2);
    auto *home = toolButton(QStringLiteral("skip-back"), tr("Aller au début (Début)"));
    m_playButton = toolButton(QStringLiteral("play"), tr("Lecture / pause (Espace)"));
    auto *stop = toolButton(QStringLiteral("stop"), tr("Arrêter"));
    m_recordButton = toolButton(QStringLiteral("audio-record"), tr("Enregistrer dans une nouvelle piste (R)"));
    m_recordButton->setIcon(icons::icon(QStringLiteral("audio-record"), theme::danger));
    auto *end = toolButton(QStringLiteral("skip-forward"), tr("Aller à la fin (Fin)"));
    m_loopButton = toolButton(QStringLiteral("audio-loop"), tr("Lecture en boucle (L)"), true);
    for (QWidget *w : std::initializer_list<QWidget *>{home, m_playButton, stop, m_recordButton, end, m_loopButton})
        row1->addWidget(w);
    connect(home, &QToolButton::clicked, this, [this] {
        m_tracks->setSelection(0, 0);
        m_tracks->scrollToSample(0);
        seek(0);
    });
    connect(end, &QToolButton::clicked, this, [this] {
        const qint64 len = m_project.length();
        m_tracks->setSelection(len, len);
        seek(len);
    });
    connect(m_playButton, &QToolButton::clicked, this, &AudioPage::togglePlay);
    connect(stop, &QToolButton::clicked, this, &AudioPage::stopAll);
    connect(m_recordButton, &QToolButton::clicked, this, &AudioPage::toggleRecord);

    row1->addSpacing(8);
    row1->addWidget(separator());
    row1->addSpacing(8);
    row1->addWidget(ui::label(tr("Vitesse"), "Muted"));
    m_speedCombo = new QComboBox;
    for (double s : {0.5, 0.75, 1.0, 1.25, 1.5, 2.0})
        m_speedCombo->addItem(QStringLiteral("×%1").arg(QLocale().toString(s)), s);
    m_speedCombo->setCurrentIndex(2);
    m_speedCombo->setToolTip(tr("Vitesse de lecture (n'affecte pas le son exporté)"));
    row1->addWidget(m_speedCombo);
    connect(m_speedCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_engine->setSpeed(m_speedCombo->currentData().toDouble());
        if (m_engine->isPlaying())
            play();
    });
    row1->addSpacing(8);
    auto *vol = new QLabel;
    vol->setPixmap(icons::pixmap(QStringLiteral("volume"), theme::textMuted, 16));
    row1->addWidget(vol);
    m_masterSlider = new QSlider(Qt::Horizontal);
    m_masterSlider->setRange(-40, 12);
    m_masterSlider->setValue(int(std::lround(m_engine->masterGain())));
    m_masterSlider->setFixedWidth(110);
    m_masterSlider->setToolTip(tr("Volume d'écoute : %1 dB").arg(m_masterSlider->value()));
    row1->addWidget(m_masterSlider);
    connect(m_masterSlider, &QSlider::valueChanged, this, [this](int db) {
        m_engine->setMasterGain(db);
        m_masterSlider->setToolTip(tr("Volume d'écoute : %1 dB").arg(db));
    });
    connect(m_masterSlider, &QSlider::sliderReleased, this, [this] {
        if (m_engine->isPlaying())
            play();
    });
    row1->addStretch();

    auto meterBlock = [&](const QString &icon, const QString &tip, LevelMeter *&meter) {
        auto *ic = new QLabel;
        ic->setPixmap(icons::pixmap(icon, theme::textMuted, 16));
        ic->setToolTip(tip);
        meter = new LevelMeter;
        meter->setToolTip(tip);
        meter->setFixedWidth(190);
        row1->addWidget(ic);
        row1->addWidget(meter);
    };
    meterBlock(QStringLiteral("audio-headphones"), tr("Niveau de lecture (cliquez pour effacer le voyant d'écrêtage)"), m_playMeter);
    row1->addSpacing(10);
    meterBlock(QStringLiteral("audio-mic"),
               tr("Niveau du micro : cliquez pour l'écouter sans enregistrer (réglage du gain d'entrée)"), m_recordMeter);
    connect(m_recordMeter, &LevelMeter::clicked, this, [this] {
        if (m_engine->isRecording())
            return;
        if (m_engine->isMonitoring())
            m_engine->stopMonitoring();
        else
            m_engine->startMonitoring();
    });
    auto *settings = toolButton(QStringLiteral("settings"), tr("Réglages audio : périphériques, enregistrement"));
    row1->addSpacing(6);
    row1->addWidget(settings);
    connect(settings, &QToolButton::clicked, this, [this] {
        AudioSettingsDialog dlg(m_engine, this);
        dlg.exec();
    });
    v->addLayout(row1);

    // Ligne 2 : outils, édition, zoom, menus
    auto *row2 = new QHBoxLayout;
    row2->setSpacing(2);
    m_selectTool = toolButton(QStringLiteral("audio-cursor"), tr("Outil sélection (F1)"), true);
    m_moveTool = toolButton(QStringLiteral("audio-move"), tr("Outil déplacement dans le temps (F5)"), true);
    m_selectTool->setChecked(true);
    row2->addWidget(m_selectTool);
    row2->addWidget(m_moveTool);
    connect(m_selectTool, &QToolButton::clicked, this, [this] {
        m_selectTool->setChecked(true);
        m_moveTool->setChecked(false);
        m_tracks->setTool(TrackArea::Tool::Select);
    });
    connect(m_moveTool, &QToolButton::clicked, this, [this] {
        m_moveTool->setChecked(true);
        m_selectTool->setChecked(false);
        m_tracks->setTool(TrackArea::Tool::Move);
    });
    row2->addSpacing(6);
    row2->addWidget(separator());
    row2->addSpacing(6);

    struct Action
    {
        const char *icon;
        QString tip;
        void (AudioPage::*slot)();
    };
    const Action edits[] = {
        {"scissors", tr("Couper (Ctrl+X)"), &AudioPage::cut},
        {"copy", tr("Copier (Ctrl+C)"), &AudioPage::copy},
        {"audio-paste", tr("Coller (Ctrl+V)"), &AudioPage::paste},
        {"trash", tr("Supprimer la sélection (Suppr)"), &AudioPage::deleteSelection},
        {"audio-silence", tr("Remplacer par du silence (Ctrl+L)"), &AudioPage::silenceSelection},
        {"audio-trim", tr("Rogner : garder seulement la sélection (Ctrl+T)"), &AudioPage::trimSelection},
        {"audio-split", tr("Déplacer la sélection vers une nouvelle piste (Ctrl+Alt+I)"), &AudioPage::splitNew},
    };
    for (const Action &a : edits) {
        auto *b = toolButton(QString::fromLatin1(a.icon), a.tip);
        connect(b, &QToolButton::clicked, this, a.slot);
        row2->addWidget(b);
    }
    row2->addSpacing(6);
    row2->addWidget(separator());
    row2->addSpacing(6);
    auto *zin = toolButton(QStringLiteral("zoom-in"), tr("Zoom avant (Ctrl+1, ou Ctrl+molette)"));
    auto *zout = toolButton(QStringLiteral("zoom-out"), tr("Zoom arrière (Ctrl+3)"));
    auto *zsel = toolButton(QStringLiteral("audio-zoomsel"), tr("Zoomer sur la sélection (Ctrl+E)"));
    auto *zfit = toolButton(QStringLiteral("audio-fit"), tr("Tout afficher (Ctrl+F)"));
    for (QToolButton *b : {zin, zout, zsel, zfit})
        row2->addWidget(b);
    connect(zin, &QToolButton::clicked, m_tracks, [this] { m_tracks->zoomIn(); });
    connect(zout, &QToolButton::clicked, m_tracks, [this] { m_tracks->zoomOut(); });
    connect(zsel, &QToolButton::clicked, m_tracks, [this] { m_tracks->zoomToSelection(); });
    connect(zfit, &QToolButton::clicked, m_tracks, [this] { m_tracks->zoomToFit(); });
    row2->addSpacing(6);
    row2->addWidget(separator());
    row2->addSpacing(6);

    row2->addWidget(menuButton(QStringLiteral("sparkles"), tr("Effets"), buildEffectsMenu(false)));
    row2->addWidget(menuButton(QStringLiteral("audio-wand"), tr("Générer"), buildEffectsMenu(true)));
    row2->addWidget(menuButton(QStringLiteral("audio-spectrum"), tr("Analyser"), buildAnalyzeMenu()));
    row2->addWidget(menuButton(QStringLiteral("sliders"), tr("Pistes"), buildTracksMenu()));
    row2->addWidget(menuButton(QStringLiteral("audio-marker"), tr("Marqueurs"), buildLabelsMenu()));
    row2->addStretch();
    v->addLayout(row2);
    return f;
}

QWidget *AudioPage::buildStatusBar()
{
    auto *f = panel();
    auto *h = new QHBoxLayout(f);
    h->setContentsMargins(12, 6, 12, 6);
    h->setSpacing(8);
    h->addWidget(ui::label(tr("Fréquence du projet"), "Muted"));
    m_rateCombo = new QComboBox;
    for (int r : {8000, 11025, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000})
        m_rateCombo->addItem(QStringLiteral("%1 Hz").arg(r), r);
    m_rateCombo->setToolTip(tr("Fréquence d'échantillonnage : changer la valeur rééchantillonne toutes les pistes"));
    h->addWidget(m_rateCombo);
    connect(m_rateCombo, &QComboBox::activated, this, [this] {
        const int rate = m_rateCombo->currentData().toInt();
        if (rate == m_project.rate)
            return;
        stopAll();
        if (m_project.tracks.empty()) {
            m_project.rate = rate;
            commit(tr("Fréquence du projet"));
            return;
        }
        Project work = m_project;
        runBusy(this, tr("Rééchantillonnage…"), [&](std::atomic<double> &, std::atomic<bool> &) { edit::resampleProject(work, rate); });
        const double r = double(rate) / m_project.rate;
        m_project = std::move(work);
        m_tracks->setSelection(qint64(m_tracks->selectionStart() * r), qint64(m_tracks->selectionEnd() * r));
        m_tracks->setSamplesPerPixel(m_tracks->samplesPerPixel() * r);
        commit(tr("Rééchantillonner le projet"));
    });

    h->addSpacing(16);
    h->addWidget(ui::label(tr("Sélection"), "Muted"));
    m_selStartEdit = new QLineEdit;
    m_selEndEdit = new QLineEdit;
    for (QLineEdit *e : {m_selStartEdit, m_selEndEdit}) {
        e->setFixedWidth(104);
        e->setAlignment(Qt::AlignCenter);
        e->setToolTip(tr("Saisissez un temps (ex. 1:23.500) puis Entrée"));
    }
    h->addWidget(m_selStartEdit);
    h->addWidget(ui::label(QStringLiteral("→"), "Muted"));
    h->addWidget(m_selEndEdit);
    m_selLength = ui::label(QString(), "Muted");
    h->addWidget(m_selLength);
    auto applyEdits = [this] {
        const double a = parseTime(m_selStartEdit->text()), b = parseTime(m_selEndEdit->text());
        if (a < 0 || b < 0) {
            updateSelectionFields();
            return;
        }
        m_tracks->setSelection(qint64(std::llround(a * m_project.rate)), qint64(std::llround(b * m_project.rate)));
    };
    connect(m_selStartEdit, &QLineEdit::editingFinished, this, applyEdits);
    connect(m_selEndEdit, &QLineEdit::editingFinished, this, applyEdits);
    h->addStretch();
    m_timecode = ui::label(formatTime(0), "Timecode");
    QFont tf = m_timecode->font();
    tf.setPointSizeF(tf.pointSizeF() * 1.5);
    tf.setBold(true);
    tf.setFamilies({QStringLiteral("Consolas"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("monospace")});
    m_timecode->setFont(tf);
    m_timecode->setToolTip(tr("Position"));
    h->addWidget(m_timecode);
    return f;
}

QMenu *AudioPage::buildEffectsMenu(bool generators)
{
    auto *menu = new QMenu(this);
    if (!generators) {
        QAction *repeat = menu->addAction(icons::icon(QStringLiteral("refresh")), tr("Répéter le dernier effet (Ctrl+R)"),
                                          this, &AudioPage::repeatLastEffect);
        connect(menu, &QMenu::aboutToShow, this, [this, repeat] {
            const fx::Effect *e = fx::find(m_lastEffect);
            repeat->setEnabled(e != nullptr);
            repeat->setText(e ? tr("Répéter « %1 » (Ctrl+R)").arg(e->name) : tr("Répéter le dernier effet (Ctrl+R)"));
        });
        menu->addSeparator();
        // Raccourcis vers les effets les plus courants
        for (const char *id : {"amplify", "normalize", "fadein", "fadeout", "noisereduction", "graphiceq", "compressor"}) {
            const fx::Effect *e = fx::find(QLatin1String(id));
            menu->addAction(e->name + (e->params.isEmpty() ? QString() : QStringLiteral("…")), this, [this, e] { runEffect(*e); });
        }
        menu->addSeparator();
        fx::Category current = fx::Category::Generator;
        QMenu *sub = nullptr;
        for (const fx::Effect &e : fx::effects()) {
            if (e.generator)
                continue;
            if (!sub || e.category != current) {
                current = e.category;
                sub = menu->addMenu(fx::categoryName(current));
            }
            const fx::Effect *ptr = &e;
            QAction *a = sub->addAction(e.name + (e.params.isEmpty() && !e.needsNoiseProfile ? QString() : QStringLiteral("…")),
                                        this, [this, ptr] { runEffect(*ptr); });
            a->setToolTip(e.description);
        }
        menu->setToolTipsVisible(true);
    } else {
        for (const fx::Effect &e : fx::effects()) {
            if (!e.generator)
                continue;
            const fx::Effect *ptr = &e;
            QAction *a = menu->addAction(e.name + QStringLiteral("…"), this, [this, ptr] { runEffect(*ptr); });
            a->setToolTip(e.description);
        }
        menu->addSeparator();
        menu->addAction(tr("Insérer du silence au curseur…"), this, [this] {
            bool ok = false;
            const double s = QInputDialog::getDouble(this, tr("Insérer du silence"), tr("Durée (secondes)"), 1, 0.001, 3600, 3, &ok);
            if (!ok)
                return;
            edit::insertSilence(m_project, cursor(), qint64(std::llround(s * m_project.rate)));
            commit(tr("Insérer du silence"));
        });
        menu->setToolTipsVisible(true);
    }
    return menu;
}

QMenu *AudioPage::buildAnalyzeMenu()
{
    auto *menu = new QMenu(this);
    menu->addAction(icons::icon(QStringLiteral("audio-spectrum")), tr("Spectre de fréquences…"), this, [this] {
        QString scope;
        const Buffer b = analysisBuffer(&scope);
        if (b.isEmpty())
            return;
        SpectrumDialog dlg(b, this);
        dlg.exec();
    });
    menu->addAction(icons::icon(QStringLiteral("sliders")), tr("Mesures : crête, RMS, sonie (LUFS)…"), this, [this] {
        QString scope;
        const Buffer b = analysisBuffer(&scope);
        if (b.isEmpty())
            return;
        StatsDialog dlg(b, scope, this);
        dlg.exec();
    });
    menu->addSeparator();
    menu->addAction(tr("Marquer les écrêtages"), this, &AudioPage::labelClipping);
    menu->addAction(tr("Marquer les silences"), this, &AudioPage::labelSilences);
    return menu;
}

QMenu *AudioPage::buildTracksMenu()
{
    auto *menu = new QMenu(this);
    menu->addAction(icons::icon(QStringLiteral("plus")), tr("Nouvelle piste mono"), this, [this] { addEmptyTrack(1); });
    menu->addAction(icons::icon(QStringLiteral("plus")), tr("Nouvelle piste stéréo"), this, [this] { addEmptyTrack(2); });
    menu->addSeparator();
    menu->addAction(tr("Dupliquer la sélection dans une nouvelle piste (Ctrl+D)"), this, &AudioPage::duplicateSelection);
    menu->addAction(tr("Mixer et rendre dans une nouvelle piste"), this, [this] {
        if (m_project.selectedTracks().empty()) {
            emit AppEvents::instance()->statusMessage(tr("Sélectionnez les pistes à mixer (Ctrl+clic pour en ajouter)."));
            return;
        }
        Project work = m_project;
        runBusy(this, tr("Mixage…"), [&](std::atomic<double> &, std::atomic<bool> &) { edit::mixAndRender(work); });
        m_project = std::move(work);
        commit(tr("Mixer et rendre"));
    });
    menu->addAction(tr("Séparer la stéréo en deux pistes mono"), this, [this] {
        edit::splitStereo(m_project);
        commit(tr("Séparer la stéréo"));
    });
    menu->addAction(tr("Fusionner deux pistes mono en stéréo"), this, [this] {
        if (m_project.selectedTracks().size() != 2) {
            emit AppEvents::instance()->statusMessage(tr("Sélectionnez exactement deux pistes mono (gauche puis droite)."));
            return;
        }
        edit::makeStereo(m_project);
        commit(tr("Fusionner en stéréo"));
    });
    menu->addAction(tr("Convertir en mono"), this, [this] {
        edit::convertToMono(m_project);
        commit(tr("Convertir en mono"));
    });
    menu->addSeparator();
    QMenu *view = menu->addMenu(tr("Affichage des pistes sélectionnées"));
    view->addAction(tr("Forme d'onde"), this, [this] { setView(Track::View::Waveform); });
    view->addAction(tr("Forme d'onde (dB)"), this, [this] { setView(Track::View::WaveformDb); });
    view->addAction(tr("Spectrogramme"), this, [this] { setView(Track::View::Spectrogram); });
    QMenu *align = menu->addMenu(tr("Aligner"));
    align->addAction(tr("Au début du projet"), this, [this] {
        for (int i : m_project.selectedTracks())
            m_project.tracks[size_t(i)].offset = 0;
        commit(tr("Aligner au début"));
    });
    align->addAction(tr("Sur le curseur"), this, [this] {
        for (int i : m_project.selectedTracks())
            m_project.tracks[size_t(i)].offset = cursor();
        commit(tr("Aligner sur le curseur"));
    });
    align->addAction(tr("Retirer le silence du début"), this, [this] {
        for (int i : m_project.selectedTracks())
            edit::trimLeadingSilence(m_project.tracks[size_t(i)]);
        commit(tr("Retirer le silence du début"));
    });
    menu->addSeparator();
    menu->addAction(tr("Sélectionner toutes les pistes"), this, [this] {
        for (Track &t : m_project.tracks)
            t.selected = true;
        refresh();
    });
    menu->addAction(icons::icon(QStringLiteral("trash"), theme::danger), tr("Supprimer les pistes sélectionnées"), this, [this] {
        std::vector<int> sel = m_project.selectedTracks();
        if (sel.empty())
            return;
        for (auto it = sel.rbegin(); it != sel.rend(); ++it)
            m_project.tracks.erase(m_project.tracks.begin() + *it);
        commit(tr("Supprimer des pistes"));
    });
    return menu;
}

QMenu *AudioPage::buildLabelsMenu()
{
    auto *menu = new QMenu(this);
    menu->addAction(icons::icon(QStringLiteral("plus")), tr("Ajouter un marqueur (Ctrl+B)"), this, &AudioPage::addLabel);
    menu->addAction(tr("Gérer les marqueurs…"), this, &AudioPage::manageLabels);
    menu->addSeparator();
    menu->addAction(tr("Aller au marqueur suivant (Tab)"), this, [this] {
        for (const Label &l : m_project.labels)
            if (l.start > cursor()) {
                m_tracks->setSelection(l.start, l.end);
                seek(l.start);
                return;
            }
    });
    menu->addAction(tr("Aller au marqueur précédent (Maj+Tab)"), this, [this] {
        for (auto it = m_project.labels.rbegin(); it != m_project.labels.rend(); ++it)
            if (it->start < cursor()) {
                m_tracks->setSelection(it->start, it->end);
                seek(it->start);
                return;
            }
    });
    menu->addSeparator();
    menu->addAction(icons::icon(QStringLiteral("trash"), theme::danger), tr("Supprimer tous les marqueurs"), this, [this] {
        if (m_project.labels.empty())
            return;
        m_project.labels.clear();
        commit(tr("Supprimer les marqueurs"));
    });
    return menu;
}

void AudioPage::setupShortcuts()
{
    auto add = [this](const QKeySequence &seq, auto fn) {
        auto *s = new QShortcut(seq, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, fn);
    };
    add(QKeySequence(Qt::Key_Space), [this] { togglePlay(); });
    add(QKeySequence(Qt::Key_R), [this] { toggleRecord(); });
    add(QKeySequence(Qt::Key_L), [this] { m_loopButton->toggle(); });
    add(QKeySequence(Qt::Key_Home), [this] { m_tracks->setSelection(0, 0); m_tracks->scrollToSample(0); seek(0); });
    add(QKeySequence(Qt::Key_End), [this] { const qint64 l = m_project.length(); m_tracks->setSelection(l, l); seek(l); });
    add(QKeySequence::Undo, [this] { undo(); });
    add(QKeySequence::Redo, [this] { redo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { redo(); });
    add(QKeySequence::Cut, [this] { cut(); });
    add(QKeySequence::Copy, [this] { copy(); });
    add(QKeySequence::Paste, [this] { paste(); });
    add(QKeySequence(Qt::Key_Delete), [this] { deleteSelection(); });
    add(QKeySequence(Qt::Key_Backspace), [this] { deleteSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_L), [this] { silenceSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_T), [this] { trimSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_D), [this] { duplicateSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_I), [this] { splitNew(); });
    add(QKeySequence::SelectAll, [this] { selectAll(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_1), [this] { m_tracks->zoomIn(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_3), [this] { m_tracks->zoomOut(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_E), [this] { m_tracks->zoomToSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_F), [this] { m_tracks->zoomToFit(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_B), [this] { addLabel(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_R), [this] { repeatLastEffect(); });
    add(QKeySequence::New, [this] { newProject(); });
    add(QKeySequence::Open, [this] { openProject(); });
    add(QKeySequence::Save, [this] { saveProject(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { saveProject(true); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), [this] { importFiles(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [this] { exportAudio(); });
    add(QKeySequence(Qt::Key_F1), [this] { m_selectTool->click(); });
    add(QKeySequence(Qt::Key_F5), [this] { m_moveTool->click(); });
    add(QKeySequence(Qt::Key_Escape), [this] { stopAll(); });
}

// ---------------------------------------------------------------------------
// Historique et projet
// ---------------------------------------------------------------------------

void AudioPage::resetHistory()
{
    m_history = {m_project};
    m_historyLabels = {QString()};
    m_historyIndex = 0;
    m_savedIndex = 0;
}

void AudioPage::commit(const QString &description)
{
    m_history.resize(size_t(m_historyIndex + 1));
    m_historyLabels.resize(size_t(m_historyIndex + 1));
    m_history.push_back(m_project);
    m_historyLabels.push_back(description);
    ++m_historyIndex;
    if (int(m_history.size()) > kMaxHistory) {
        m_history.erase(m_history.begin());
        m_historyLabels.erase(m_historyLabels.begin());
        --m_historyIndex;
        --m_savedIndex; // peut devenir négatif : l'état enregistré n'est plus atteignable
    }
    refresh();
}

void AudioPage::undo()
{
    if (m_engine->isRecording() || m_historyIndex <= 0)
        return;
    const QString what = m_historyLabels[size_t(m_historyIndex)];
    --m_historyIndex;
    m_project = m_history[size_t(m_historyIndex)];
    refresh();
    emit AppEvents::instance()->statusMessage(tr("Annulé : %1").arg(what));
}

void AudioPage::redo()
{
    if (m_engine->isRecording() || m_historyIndex + 1 >= int(m_history.size()))
        return;
    ++m_historyIndex;
    m_project = m_history[size_t(m_historyIndex)];
    refresh();
    emit AppEvents::instance()->statusMessage(tr("Rétabli : %1").arg(m_historyLabels[size_t(m_historyIndex)]));
}

void AudioPage::refresh()
{
    m_tracks->refresh();
    const bool canUndo = m_historyIndex > 0, canRedo = m_historyIndex + 1 < int(m_history.size());
    m_undoButton->setEnabled(canUndo);
    m_redoButton->setEnabled(canRedo);
    m_undoButton->setToolTip(canUndo ? tr("Annuler « %1 » (Ctrl+Z)").arg(m_historyLabels[size_t(m_historyIndex)]) : tr("Annuler (Ctrl+Z)"));
    m_redoButton->setToolTip(canRedo ? tr("Rétablir « %1 » (Ctrl+Y)").arg(m_historyLabels[size_t(m_historyIndex + 1)])
                                     : tr("Rétablir (Ctrl+Y)"));
    {
        const QSignalBlocker b(m_rateCombo);
        int idx = m_rateCombo->findData(m_project.rate);
        if (idx < 0) {
            m_rateCombo->addItem(QStringLiteral("%1 Hz").arg(m_project.rate), m_project.rate);
            idx = m_rateCombo->count() - 1;
        }
        m_rateCombo->setCurrentIndex(idx);
    }
    updateTitle();
    updateSelectionFields();
    waveform::purge();
}

void AudioPage::updateTitle()
{
    const QString name = m_projectPath.isEmpty() ? tr("Projet sans titre") : QFileInfo(m_projectPath).completeBaseName();
    const bool dirty = m_historyIndex != m_savedIndex;
    const int n = int(m_project.tracks.size());
    m_subtitle->setText(name + (dirty ? tr(" (modifié)") : QString()) + QStringLiteral(" · ") +
                        (n > 1 ? tr("%1 pistes").arg(n) : tr("%1 piste").arg(n)) +
                        QStringLiteral(" · %1 kHz").arg(QLocale().toString(m_project.rate / 1000.0)) +
                        (m_project.length() > 0 ? QStringLiteral(" · ") + formatTime(m_project.seconds(), 1) : QString()));
}

void AudioPage::updateSelectionFields()
{
    const double rate = m_project.rate;
    const qint64 a = m_tracks->selectionStart(), b = m_tracks->selectionEnd();
    if (!m_selStartEdit->hasFocus())
        m_selStartEdit->setText(formatTime(a / rate));
    if (!m_selEndEdit->hasFocus())
        m_selEndEdit->setText(formatTime(b / rate));
    m_selLength->setText(b > a ? tr("durée %1").arg(formatTime((b - a) / rate)) : tr("curseur"));
    if (!m_engine->isPlaying() && !m_engine->isRecording())
        m_timecode->setText(formatTime(a / rate));
}

bool AudioPage::confirmDiscard()
{
    if (m_historyIndex == m_savedIndex || m_project.tracks.empty())
        return true;
    const auto answer = QMessageBox::question(this, tr("Projet modifié"),
                                              tr("Le projet audio a été modifié. Voulez-vous l'enregistrer ?"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Cancel)
        return false;
    if (answer == QMessageBox::Save)
        return saveProject();
    return true;
}

void AudioPage::newProject()
{
    stopAll();
    if (!confirmDiscard())
        return;
    m_project = Project();
    m_project.rate = prefs::defaultRate();
    m_projectPath.clear();
    m_tracks->setSelection(0, 0);
    resetHistory();
    refresh();
    m_tracks->zoomToFit();
}

void AudioPage::openProject()
{
    stopAll();
    if (!confirmDiscard())
        return;
    const QString dir = QSettings().value("audio/projectDir", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(this, tr("Ouvrir un projet audio"), dir, projectFilter());
    if (path.isEmpty())
        return;
    Project p;
    QString error;
    bool ok = false;
    runBusy(this, tr("Ouverture du projet…"), [&](std::atomic<double> &, std::atomic<bool> &) { ok = loadProject(p, path, &error); });
    if (!ok) {
        QMessageBox::warning(this, tr("Ouverture impossible"), error);
        return;
    }
    m_project = std::move(p);
    m_projectPath = path;
    QSettings().setValue("audio/projectDir", QFileInfo(path).absolutePath());
    m_tracks->setSelection(0, 0);
    resetHistory();
    refresh();
    m_tracks->zoomToFit();
}

bool AudioPage::saveProject(bool saveAs)
{
    QString path = m_projectPath;
    if (path.isEmpty() || saveAs) {
        const QString dir = QSettings().value("audio/projectDir", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
        path = QFileDialog::getSaveFileName(this, tr("Enregistrer le projet audio"),
                                            QDir(dir).filePath(tr("projet-audio") + ".mtaudio"), projectFilter());
        if (path.isEmpty())
            return false;
        if (!path.endsWith(QLatin1String(".mtaudio"), Qt::CaseInsensitive))
            path += QStringLiteral(".mtaudio");
    }
    QString error;
    bool ok = false;
    const Project snapshot = m_project;
    runBusy(this, tr("Enregistrement du projet…"), [&](std::atomic<double> &, std::atomic<bool> &) { ok = audio::saveProject(snapshot, path, &error); });
    if (!ok) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), error);
        return false;
    }
    m_projectPath = path;
    m_savedIndex = m_historyIndex;
    QSettings().setValue("audio/projectDir", QFileInfo(path).absolutePath());
    updateTitle();
    emit AppEvents::instance()->statusMessage(tr("Projet enregistré : %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

// ---------------------------------------------------------------------------
// Import / export
// ---------------------------------------------------------------------------

void AudioPage::openFiles(const QStringList &files)
{
    importPaths(files);
}

void AudioPage::importFiles()
{
    const QString dir = QSettings().value("audio/importDir", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Importer des sons"), dir, io::importFilter());
    if (files.isEmpty())
        return;
    QSettings().setValue("audio/importDir", QFileInfo(files.first()).absolutePath());
    importPaths(files);
}

void AudioPage::importPaths(const QStringList &paths)
{
    for (const QString &path : paths) {
        if (path.endsWith(QLatin1String(".mtaudio"), Qt::CaseInsensitive)) {
            if (!confirmDiscard())
                return;
            Project p;
            QString error;
            if (!loadProject(p, path, &error)) {
                QMessageBox::warning(this, tr("Ouverture impossible"), error);
                continue;
            }
            m_project = std::move(p);
            m_projectPath = path;
            resetHistory();
            refresh();
            m_tracks->zoomToFit();
            continue;
        }
        Buffer b;
        QString error;
        bool ok = false;
        const bool first = m_project.tracks.empty();
        int rate = m_project.rate;
        const bool done = runBusy(this, tr("Import de « %1 »…").arg(QFileInfo(path).fileName()),
                                  [&](std::atomic<double> &progress, std::atomic<bool> &cancel) {
                                      // Un projet vide adopte la fréquence du premier fichier (pas de rééchantillonnage).
                                      if (first)
                                          if (const int native = probeRate(path); native >= 8000 && native <= 384000)
                                              rate = native;
                                      ok = io::importFile(path, rate, b, &error, [&](double p) {
                                          progress = p;
                                          return !cancel.load();
                                      });
                                  }, true);
        if (!done)
            return;
        if (!ok) {
            QMessageBox::warning(this, tr("Import impossible"), error.isEmpty() ? tr("Impossible de lire « %1 ».").arg(path) : error);
            continue;
        }
        if (first)
            m_project.rate = rate;
        importBuffer(QFileInfo(path).completeBaseName(), b, 0);
        if (first)
            m_tracks->zoomToFit();
    }
}

void AudioPage::importBuffer(const QString &name, const Buffer &b, qint64 offset)
{
    Buffer data = b;
    if (b.rate != m_project.rate && !m_project.tracks.empty())
        data = dsp::convertRate(b, m_project.rate);
    else if (m_project.tracks.empty())
        m_project.rate = b.rate;
    for (Track &t : m_project.tracks)
        t.selected = false;
    Track t = edit::makeTrack(name, data, int(m_project.tracks.size()));
    t.offset = offset;
    m_project.tracks.push_back(std::move(t));
    commit(tr("Importer « %1 »").arg(name));
}

void AudioPage::exportAudio()
{
    if (m_project.length() == 0) {
        emit AppEvents::instance()->statusMessage(tr("Rien à exporter : importez ou enregistrez d'abord du son."));
        return;
    }
    stopAll();
    ExportDialog dlg(m_tracks->hasSelection(), !m_project.labels.empty(), m_project.seconds(), m_project.rate, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const ExportRequest req = dlg.request();

    struct Job
    {
        qint64 start, end;
        QString path;
        QString title;
    };
    std::vector<Job> jobs;
    if (req.perLabel) {
        const QFileInfo fi(req.path);
        const io::Format *f = io::format(req.options.format);
        for (size_t i = 0; i < m_project.labels.size(); ++i) {
            const Label &l = m_project.labels[i];
            const qint64 end = l.end > l.start ? l.end
                                               : (i + 1 < m_project.labels.size() ? m_project.labels[i + 1].start : m_project.length());
            if (end <= l.start)
                continue;
            QString safe = l.text;
            safe.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
            const QString name = QStringLiteral("%1-%2%3.%4").arg(fi.completeBaseName()).arg(i + 1, 2, 10, QChar('0'))
                                     .arg(safe.isEmpty() ? QString() : QStringLiteral("-") + safe, f ? f->extension : fi.suffix());
            jobs.push_back({l.start, end, fi.absoluteDir().filePath(name), l.text});
        }
    } else if (req.selectionOnly) {
        jobs.push_back({m_tracks->selectionStart(), m_tracks->selectionEnd(), req.path, QString()});
    } else {
        jobs.push_back({0, m_project.length(), req.path, QString()});
    }
    if (jobs.empty())
        return;

    QString error;
    bool ok = true;
    const Project snapshot = m_project;
    const bool done = runBusy(this, tr("Export en cours…"), [&](std::atomic<double> &progress, std::atomic<bool> &cancel) {
        for (size_t j = 0; j < jobs.size() && ok; ++j) {
            const Job &job = jobs[j];
            const Buffer mix = edit::mix(snapshot, job.start, job.end, false, 2);
            io::ExportOptions o = req.options;
            if (!job.title.isEmpty() && o.title.isEmpty())
                o.title = job.title;
            if (req.perLabel && o.track.isEmpty())
                o.track = QString::number(j + 1);
            ok = io::exportFile(mix, o, job.path, &error, [&](double p) {
                progress = (double(j) + p) / double(jobs.size());
                return !cancel.load();
            });
        }
    }, true);
    if (!done)
        return;
    if (!ok) {
        QMessageBox::warning(this, tr("Export impossible"), error);
        return;
    }
    emit AppEvents::instance()->statusMessage(
        jobs.size() > 1 ? tr("%n fichier(s) exporté(s) dans %1", nullptr, int(jobs.size())).arg(QDir::toNativeSeparators(QFileInfo(jobs.front().path).absolutePath()))
                        : tr("Exporté : %1").arg(QDir::toNativeSeparators(jobs.front().path)));
}

// ---------------------------------------------------------------------------
// Édition
// ---------------------------------------------------------------------------

qint64 AudioPage::cursor() const
{
    return m_tracks->selectionStart();
}

bool AudioPage::requireSelection(bool needsTime)
{
    if (m_project.selectedTracks().empty()) {
        emit AppEvents::instance()->statusMessage(tr("Sélectionnez d'abord une zone : cliquez-glissez sur une piste."));
        return false;
    }
    if (needsTime && !m_tracks->hasSelection()) {
        emit AppEvents::instance()->statusMessage(tr("Sélectionnez une durée : cliquez-glissez sur la forme d'onde."));
        return false;
    }
    return true;
}

void AudioPage::cut()
{
    if (!requireSelection())
        return;
    stopAll();
    const qint64 a = m_tracks->selectionStart();
    edit::cut(m_project, a, m_tracks->selectionEnd(), &m_clipboard);
    m_tracks->setSelection(a, a);
    commit(tr("Couper"));
}

void AudioPage::copy()
{
    if (!requireSelection())
        return;
    m_clipboard = edit::copy(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd());
    emit AppEvents::instance()->statusMessage(tr("Copié : %1").arg(formatTime(double(m_clipboard.length()) / m_project.rate)));
}

void AudioPage::paste()
{
    if (m_clipboard.isEmpty()) {
        emit AppEvents::instance()->statusMessage(tr("Le presse-papiers est vide."));
        return;
    }
    stopAll();
    const qint64 a = m_tracks->selectionStart();
    const qint64 len = edit::paste(m_project, a, m_tracks->selectionEnd(), m_clipboard);
    m_tracks->setSelection(a, a + len);
    commit(tr("Coller"));
}

void AudioPage::deleteSelection()
{
    if (!requireSelection())
        return;
    stopAll();
    const qint64 a = m_tracks->selectionStart();
    edit::remove(m_project, a, m_tracks->selectionEnd());
    m_tracks->setSelection(a, a);
    commit(tr("Supprimer"));
}

void AudioPage::silenceSelection()
{
    if (!requireSelection())
        return;
    edit::silence(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd());
    commit(tr("Silence"));
}

void AudioPage::trimSelection()
{
    if (!requireSelection())
        return;
    edit::trim(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd());
    commit(tr("Rogner"));
}

void AudioPage::duplicateSelection()
{
    if (!requireSelection())
        return;
    edit::duplicate(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd());
    commit(tr("Dupliquer"));
}

void AudioPage::splitNew()
{
    if (!requireSelection())
        return;
    edit::splitToNewTrack(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd());
    commit(tr("Séparer vers une nouvelle piste"));
}

void AudioPage::selectAll()
{
    for (Track &t : m_project.tracks)
        t.selected = true;
    m_tracks->refresh();
    m_tracks->setSelection(0, m_project.length());
}

void AudioPage::runEffect(const fx::Effect &effect)
{
    stopAll();
    if (effect.generator) {
        if (m_project.selectedTracks().empty()) {
            // Pas de piste choisie : le son généré va dans une nouvelle piste.
            for (Track &t : m_project.tracks)
                t.selected = false;
            Track t = edit::makeTrack(effect.name, Buffer::silence(m_project.rate, 1, 0), int(m_project.tracks.size()));
            t.offset = cursor();
            m_project.tracks.push_back(std::move(t));
            m_tracks->refresh();
        }
    } else {
        if (m_project.tracks.empty()) {
            emit AppEvents::instance()->statusMessage(tr("Importez ou enregistrez d'abord du son."));
            return;
        }
        if (m_project.selectedTracks().empty())
            for (Track &t : m_project.tracks)
                t.selected = true;
        if (!m_tracks->hasSelection()) {
            // Aucune durée sélectionnée : l'effet s'applique à toutes les pistes choisies, en entier.
            qint64 a = -1, b = 0;
            for (int i : m_project.selectedTracks()) {
                const Track &t = m_project.tracks[size_t(i)];
                a = a < 0 ? t.offset : std::min(a, t.offset);
                b = std::max(b, t.end());
            }
            m_tracks->setSelection(std::max<qint64>(0, a), b);
        }
        m_tracks->refresh();
    }

    const qint64 start = m_tracks->selectionStart(), end = m_tracks->selectionEnd();
    fx::Context ctx;
    ctx.rate = m_project.rate;
    ctx.channels = 1;
    ctx.selectionFrames = end - start;
    ctx.noise = &m_noiseProfile;
    fx::Values values = EffectDialog::lastValues(effect);
    if (!effect.params.isEmpty() || effect.needsNoiseProfile) {
        // Aperçu : les 6 premières secondes de la sélection (pistes choisies mixées).
        const qint64 previewEnd = std::min(end, start + qint64(6.0 * m_project.rate));
        Buffer preview = edit::mix(m_project, start, previewEnd, true, 2);
        bool anyStereo = false;
        for (int i : m_project.selectedTracks())
            anyStereo |= m_project.tracks[size_t(i)].channelCount() > 1;
        if (!anyStereo)
            dsp::toMono(preview);
        auto noiseSel = [this] {
            Buffer b = edit::mix(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd(), true, 1);
            return b;
        };
        EffectDialog dlg(effect, preview, ctx, m_engine, &m_noiseProfile, noiseSel, this);
        if (dlg.exec() != QDialog::Accepted) {
            refresh();
            return;
        }
        values = dlg.values();
    }
    if (effect.needsNoiseProfile && !m_noiseProfile.isValid()) {
        QMessageBox::information(this, effect.name,
                                 tr("Prenez d'abord un profil de bruit : sélectionnez un passage où l'on n'entend que le bruit, "
                                    "ouvrez « Réduction de bruit » et cliquez « Prendre le profil »."));
        return;
    }
    applyEffect(effect.id, values);
}

bool AudioPage::applyEffect(const QString &id, const fx::Values &values)
{
    const fx::Effect *effect = fx::find(id);
    if (!effect)
        return false;
    const qint64 start = m_tracks->selectionStart(), end = m_tracks->selectionEnd();
    Project work = m_project;
    fx::Values v = fx::defaults(*effect);
    for (auto it = values.begin(); it != values.end(); ++it)
        v.insert(it.key(), it.value());
    fx::Context ctx;
    ctx.rate = work.rate;
    ctx.selectionFrames = end - start;
    ctx.noise = &m_noiseProfile;
    qint64 newEnd = end;
    runBusy(this, tr("%1…").arg(effect->name), [&](std::atomic<double> &, std::atomic<bool> &) {
        if (effect->generator) {
            for (int i : work.selectedTracks()) {
                Track &t = work.tracks[size_t(i)];
                fx::Context c = ctx;
                c.channels = std::max(1, t.channelCount());
                Buffer g = effect->apply(Buffer(), v, c);
                g.rate = work.rate;
                edit::replace(t, start, end, g);
                newEnd = start + g.frames();
            }
            return;
        }
        bool measured = false;
        edit::apply(work, start, end, [&](const Buffer &in) {
            Buffer out = effect->apply(in, v, ctx);
            out.rate = in.rate;
            if (!measured) {
                newEnd = end + (out.frames() - in.frames());
                measured = true;
            }
            return out;
        });
    });
    m_project = std::move(work);
    m_tracks->setSelection(start, std::max(start, newEnd));
    m_lastEffect = id;
    m_lastValues = v;
    commit(effect->name);
    return true;
}

void AudioPage::repeatLastEffect()
{
    if (m_lastEffect.isEmpty())
        return;
    if (!fx::find(m_lastEffect)->generator && !requireSelection())
        return;
    applyEffect(m_lastEffect, m_lastValues);
}

// ---------------------------------------------------------------------------
// Pistes
// ---------------------------------------------------------------------------

void AudioPage::showTrackMenu(int index, const QPoint &global)
{
    if (index < 0 || index >= int(m_project.tracks.size()))
        return;
    QMenu menu(this);
    Track &t = m_project.tracks[size_t(index)];
    const QString id = t.id;
    auto withTrack = [this, id](auto fn) {
        return [this, id, fn] {
            if (Track *tr = m_project.find(id))
                fn(*tr);
        };
    };
    menu.addAction(tr("Renommer…"), this, withTrack([this](Track &tr) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QObject::tr("Renommer la piste"), QObject::tr("Nom"), QLineEdit::Normal, tr.name, &ok);
        if (ok && !name.trimmed().isEmpty()) {
            tr.name = name.trimmed();
            commit(QObject::tr("Renommer la piste"));
        }
    }));
    QMenu *color = menu.addMenu(tr("Couleur"));
    for (int c = 0; c < 8; ++c) {
        QPixmap pm(14, 14);
        pm.fill(Project::trackColor(c));
        color->addAction(QIcon(pm), QString(), this, withTrack([this, c](Track &tr) {
            tr.color = Project::trackColor(c);
            commit(QObject::tr("Couleur de la piste"));
        }));
    }
    QMenu *view = menu.addMenu(tr("Affichage"));
    const std::pair<Track::View, QString> views[] = {{Track::View::Waveform, tr("Forme d'onde")},
                                                     {Track::View::WaveformDb, tr("Forme d'onde (dB)")},
                                                     {Track::View::Spectrogram, tr("Spectrogramme")}};
    for (const auto &[mode, label] : views) {
        QAction *a = view->addAction(label, this, withTrack([this, mode = mode](Track &tr) {
            tr.view = mode;
            refresh();
        }));
        a->setCheckable(true);
        a->setChecked(t.view == mode);
    }
    QMenu *height = menu.addMenu(tr("Hauteur"));
    for (const auto &[h, label] : {std::pair<int, QString>{80, tr("Compacte")}, {130, tr("Normale")}, {220, tr("Grande")}, {340, tr("Très grande")}})
        height->addAction(label, this, withTrack([this, h = h](Track &tr) {
            tr.height = h;
            refresh();
        }));
    menu.addSeparator();
    if (index > 0)
        menu.addAction(tr("Monter"), this, [this, index] {
            std::swap(m_project.tracks[size_t(index)], m_project.tracks[size_t(index - 1)]);
            commit(tr("Monter la piste"));
        });
    if (index + 1 < int(m_project.tracks.size()))
        menu.addAction(tr("Descendre"), this, [this, index] {
            std::swap(m_project.tracks[size_t(index)], m_project.tracks[size_t(index + 1)]);
            commit(tr("Descendre la piste"));
        });
    menu.addAction(tr("Dupliquer la piste"), this, withTrack([this, index](Track &tr) {
        Track copy = tr;
        copy.id = Project::newId();
        copy.name = tr.name + QObject::tr(" (copie)");
        copy.selected = false;
        m_project.tracks.insert(m_project.tracks.begin() + index + 1, copy);
        commit(QObject::tr("Dupliquer la piste"));
    }));
    if (t.channelCount() > 1) {
        menu.addAction(tr("Séparer la stéréo en deux pistes mono"), this, [this, index] {
            for (size_t i = 0; i < m_project.tracks.size(); ++i)
                m_project.tracks[i].selected = int(i) == index;
            edit::splitStereo(m_project);
            commit(tr("Séparer la stéréo"));
        });
        menu.addAction(tr("Convertir en mono"), this, [this, index] {
            for (size_t i = 0; i < m_project.tracks.size(); ++i)
                m_project.tracks[i].selected = int(i) == index;
            edit::convertToMono(m_project);
            commit(tr("Convertir en mono"));
        });
    }
    menu.addAction(tr("Aligner au début du projet"), this, withTrack([this](Track &tr) {
        tr.offset = 0;
        commit(QObject::tr("Aligner au début"));
    }));
    menu.addAction(tr("Aligner sur le curseur"), this, withTrack([this](Track &tr) {
        tr.offset = cursor();
        commit(QObject::tr("Aligner sur le curseur"));
    }));
    menu.addSeparator();
    menu.addAction(icons::icon(QStringLiteral("trash"), theme::danger), tr("Supprimer la piste"), this, [this, index] { removeTrack(index); });
    menu.exec(global);
}

void AudioPage::removeTrack(int index)
{
    if (index < 0 || index >= int(m_project.tracks.size()))
        return;
    stopAll();
    const QString name = m_project.tracks[size_t(index)].name;
    m_project.tracks.erase(m_project.tracks.begin() + index);
    commit(tr("Supprimer la piste « %1 »").arg(name));
}

void AudioPage::addEmptyTrack(int channels)
{
    for (Track &t : m_project.tracks)
        t.selected = false;
    Track t = edit::makeTrack(channels > 1 ? tr("Piste stéréo") : tr("Piste mono"), Buffer::silence(m_project.rate, channels, 0),
                              int(m_project.tracks.size()));
    t.height = channels > 1 ? 150 : 110;
    m_project.tracks.push_back(std::move(t));
    commit(tr("Nouvelle piste"));
}

void AudioPage::setView(Track::View view)
{
    for (int i : m_project.selectedTracks())
        m_project.tracks[size_t(i)].view = view;
    refresh();
}

// ---------------------------------------------------------------------------
// Marqueurs et analyse
// ---------------------------------------------------------------------------

void AudioPage::addLabel()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Ajouter un marqueur"), tr("Nom du marqueur"), QLineEdit::Normal,
                                               tr("Marqueur %1").arg(m_project.labels.size() + 1), &ok);
    if (!ok)
        return;
    Label l;
    l.start = m_tracks->selectionStart();
    l.end = m_tracks->selectionEnd();
    l.text = text.trimmed();
    m_project.labels.push_back(l);
    std::sort(m_project.labels.begin(), m_project.labels.end(), [](const Label &a, const Label &b) { return a.start < b.start; });
    commit(tr("Ajouter un marqueur"));
}

void AudioPage::manageLabels()
{
    LabelsDialog dlg(m_project.labels, m_project.rate, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const std::vector<Label> labels = dlg.labels();
    const int jump = dlg.jumpTo();
    bool changed = labels.size() != m_project.labels.size();
    for (size_t i = 0; !changed && i < labels.size(); ++i)
        changed = labels[i].text != m_project.labels[i].text || labels[i].start != m_project.labels[i].start ||
                  labels[i].end != m_project.labels[i].end;
    if (changed) {
        m_project.labels = labels;
        commit(tr("Modifier les marqueurs"));
    }
    if (jump >= 0 && jump < int(m_project.labels.size())) {
        const Label &l = m_project.labels[size_t(jump)];
        m_tracks->setSelection(l.start, l.end);
        m_tracks->scrollToSample(std::max<qint64>(0, l.start - qint64(m_tracks->samplesPerPixel() * 40)));
        seek(l.start);
    }
}

Buffer AudioPage::analysisBuffer(QString *scope) const
{
    if (m_project.length() == 0) {
        emit AppEvents::instance()->statusMessage(tr("Rien à analyser : importez ou enregistrez d'abord du son."));
        return {};
    }
    const bool sel = m_tracks->hasSelection() && !m_project.selectedTracks().empty();
    if (scope)
        *scope = sel ? tr("Sélection : %1 (pistes choisies, mixées)").arg(formatTime(double(m_tracks->selectionEnd() - m_tracks->selectionStart()) / m_project.rate))
                     : tr("Tout le projet (mixage de lecture)");
    return sel ? edit::mix(m_project, m_tracks->selectionStart(), m_tracks->selectionEnd(), true, 2)
               : edit::mix(m_project, 0, m_project.length(), false, 2);
}

void AudioPage::labelClipping()
{
    const Buffer b = edit::mix(m_project, 0, m_project.length(), false, 2);
    const qint64 gap = m_project.rate / 10;
    qint64 last = -gap * 2;
    int count = 0;
    for (qint64 i = 0; i < b.frames(); ++i) {
        const bool clip = std::abs(b.ch[0][size_t(i)]) >= 0.999f || std::abs(b.ch[1][size_t(i)]) >= 0.999f;
        if (!clip)
            continue;
        if (i - last > gap) {
            m_project.labels.push_back({i, i, tr("Écrêtage")});
            ++count;
        } else if (!m_project.labels.empty()) {
            m_project.labels.back().end = i;
        }
        last = i;
    }
    std::sort(m_project.labels.begin(), m_project.labels.end(), [](const Label &a, const Label &b2) { return a.start < b2.start; });
    if (count)
        commit(tr("Marquer les écrêtages"));
    emit AppEvents::instance()->statusMessage(count ? tr("%n zone(s) écrêtée(s) marquée(s).", nullptr, count) : tr("Aucun écrêtage détecté."));
}

void AudioPage::labelSilences()
{
    const Buffer b = edit::mix(m_project, 0, m_project.length(), false, 1);
    const float thr = float(dsp::dbToGain(-45));
    const qint64 minLen = m_project.rate; // 1 s
    qint64 runStart = -1;
    int count = 0;
    for (qint64 i = 0; i <= b.frames(); ++i) {
        const bool quiet = i < b.frames() && std::abs(b.ch[0][size_t(i)]) < thr;
        if (quiet && runStart < 0)
            runStart = i;
        if (!quiet && runStart >= 0) {
            if (i - runStart >= minLen) {
                m_project.labels.push_back({runStart, i, tr("Silence")});
                ++count;
            }
            runStart = -1;
        }
    }
    std::sort(m_project.labels.begin(), m_project.labels.end(), [](const Label &a, const Label &b2) { return a.start < b2.start; });
    if (count)
        commit(tr("Marquer les silences"));
    emit AppEvents::instance()->statusMessage(count ? tr("%n silence(s) de plus d'une seconde marqué(s).", nullptr, count)
                                                    : tr("Aucun silence de plus d'une seconde."));
}

// ---------------------------------------------------------------------------
// Lecture et enregistrement
// ---------------------------------------------------------------------------

void AudioPage::togglePlay()
{
    if (m_engine->isRecording()) {
        finishRecording();
        return;
    }
    if (m_engine->isPlaying()) {
        // Pause : le curseur reste là où on s'est arrêté.
        const qint64 pos = m_engine->position();
        m_engine->stop();
        if (!m_tracks->hasSelection())
            m_tracks->setSelection(pos, pos);
        return;
    }
    play();
}

void AudioPage::play(bool)
{
    if (m_project.length() == 0)
        return;
    qint64 from = m_tracks->selectionStart();
    qint64 to = m_tracks->hasSelection() ? m_tracks->selectionEnd() : -1;
    if (m_engine->isPlaying() && !m_tracks->hasSelection())
        from = m_engine->position();
    if (from >= m_project.length())
        from = 0;
    const bool loop = m_loopButton->isChecked();
    if (loop && to < 0)
        to = m_project.length();
    m_playStart = from;
    m_engine->play(m_project, from, to, loop);
}

void AudioPage::stopAll()
{
    if (m_engine->isRecording())
        finishRecording();
    m_engine->stop();
}

void AudioPage::seek(qint64 sample)
{
    m_timecode->setText(formatTime(double(sample) / m_project.rate));
    if (m_engine->isPlaying() && !m_engine->isRecording()) {
        m_engine->play(m_project, sample, m_loopButton->isChecked() && m_tracks->hasSelection() ? m_tracks->selectionEnd() : -1,
                       m_loopButton->isChecked());
    }
}

void AudioPage::toggleRecord()
{
    if (m_engine->isRecording())
        finishRecording();
    else
        startRecording();
}

void AudioPage::startRecording()
{
    m_engine->stop();
    m_engine->stopMonitoring();
    QString error;
    if (!m_engine->startRecording(m_project.rate, prefs::recordChannels(), &error)) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), error);
        return;
    }
    m_recordStart = m_tracks->selectionStart();
    // Les autres pistes jouent pendant la prise (re-recording).
    if (prefs::playOthersWhileRecording() && m_project.length() > m_recordStart)
        m_engine->play(m_project, m_recordStart, -1, false);

    for (Track &t : m_project.tracks)
        t.selected = false;
    Track t = edit::makeTrack(tr("Enregistrement %1").arg(++m_recordCount), Buffer::silence(m_project.rate, 1, 0), int(m_project.tracks.size()));
    t.channels.clear();
    for (const auto &c : m_engine->recordedChannels())
        t.channels.push_back(c); // partagés : la forme d'onde se dessine pendant la prise
    t.height = t.channelCount() > 1 ? 150 : 110;
    t.offset = m_recordStart;
    m_recordTrackId = t.id;
    m_project.tracks.push_back(std::move(t));
    m_tracks->setRecording(m_recordTrackId);
    m_tracks->refresh();
    m_recordButton->setIcon(icons::icon(QStringLiteral("stop"), theme::danger));
    m_recordButton->setToolTip(tr("Arrêter l'enregistrement (R)"));
    emit AppEvents::instance()->statusMessage(tr("Enregistrement… Appuyez sur R ou Espace pour arrêter."));
}

void AudioPage::finishRecording()
{
    const int rate = m_engine->recordingRate();
    m_engine->stopRecording();
    m_engine->stop();
    m_recordButton->setIcon(icons::icon(QStringLiteral("audio-record"), theme::danger));
    m_recordButton->setToolTip(tr("Enregistrer dans une nouvelle piste (R)"));
    m_tracks->setRecording(QString());
    m_tracks->clearPlayhead();
    const QString id = m_recordTrackId;
    m_recordTrackId.clear();
    Track *t = m_project.find(id);
    if (!t)
        return;
    // On détache le son du moteur (copie figée), au besoin à la fréquence du projet.
    Buffer b = t->toBuffer(rate);
    if (b.isEmpty()) {
        m_project.tracks.erase(m_project.tracks.begin() + m_project.indexOf(id));
        refresh();
        return;
    }
    if (rate != m_project.rate)
        b = dsp::convertRate(b, m_project.rate);
    t->setData(b);
    t->selected = true;
    m_tracks->setSelection(t->offset, t->end());
    commit(tr("Enregistrement"));
    emit AppEvents::instance()->statusMessage(tr("Prise enregistrée : %1").arg(formatTime(b.seconds(), 1)));
}

// ---------------------------------------------------------------------------
// Événements
// ---------------------------------------------------------------------------

void AudioPage::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void AudioPage::dropEvent(QDropEvent *e)
{
    QStringList files;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    if (!files.isEmpty()) {
        e->acceptProposedAction();
        importPaths(files);
    }
}

void AudioPage::hideEvent(QHideEvent *e)
{
    if (!m_engine->isRecording())
        m_engine->stop();
    m_engine->stopMonitoring();
    ToolPage::hideEvent(e);
}

} // namespace mt::audio
