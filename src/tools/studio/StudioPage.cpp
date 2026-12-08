#include "tools/studio/StudioPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/studio/AudioMixer.h"
#include "tools/studio/CanvasView.h"
#include "tools/studio/MixerWidget.h"
#include "tools/studio/OutputArgs.h"
#include "tools/studio/Outputs.h"
#include "tools/studio/StudioDialogs.h"
#include "tools/studio/StudioModel.h"
#include "tools/studio/StudioSettingsDialog.h"

#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QtConcurrent>

namespace {

// Question Oui / Non avec des boutons en français.
QMessageBox::StandardButton askYesNo(QWidget *parent, const QString &title, const QString &text)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::No, parent);
    box.button(QMessageBox::Yes)->setText(QObject::tr("Oui"));
    box.button(QMessageBox::No)->setText(QObject::tr("Non"));
    box.setDefaultButton(QMessageBox::Yes);
    return QMessageBox::StandardButton(box.exec());
}

} // namespace

namespace mt::studio {

namespace {

constexpr int kItemIdRole = Qt::UserRole + 1;

QString hms(qint64 ms)
{
    const qint64 s = ms / 1000;
    return QStringLiteral("%1:%2:%3")
        .arg(s / 3600, 2, 10, QLatin1Char('0'))
        .arg((s / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString dockStyle()
{
    return QStringLiteral(
               "QDockWidget { color: @text; font-weight: 600; }"
               "QDockWidget::title { background: @raised; padding: 6px 10px; border-top-left-radius: 8px;"
               " border-top-right-radius: 8px; }"
               "QDockWidget > QWidget { background: @surface; }"
               "QMainWindow::separator { background: @bg; width: 6px; height: 6px; }"
               "QMenuBar { background: transparent; color: @text; }"
               "QMenuBar::item { padding: 4px 10px; border-radius: 6px; }"
               "QMenuBar::item:selected { background: @raised; }"
               "QStatusBar { background: @surface; color: @muted; border-top: 1px solid @border; }"
               "QStatusBar::item { border: none; }")
        .replace(QLatin1String("@text"), theme::text.name())
        .replace(QLatin1String("@muted"), theme::textMuted.name())
        .replace(QLatin1String("@raised"), theme::surfaceRaised.name())
        .replace(QLatin1String("@surface"), theme::surface.name())
        .replace(QLatin1String("@border"), theme::border.name())
        .replace(QLatin1String("@bg"), theme::background.name());
}

bool isImageFile(const QString &f)
{
    static const QStringList ext{"png", "jpg", "jpeg", "bmp", "gif", "webp", "tga", "tif", "tiff"};
    return ext.contains(QFileInfo(f).suffix().toLower());
}

} // namespace

StudioPage::StudioPage(QWidget *parent) : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    m_settings = StudioSettings::load();
    // Paramètres de Multitonic → « Clés de diffusion » : ouvre la page Diffusion des réglages du studio
    // (en différé, une fois la page du studio affichée).
    connect(AppEvents::instance(), &AppEvents::studioStreamSettingsRequested, this,
            [this] { openSettings(QStringLiteral("stream")); }, Qt::QueuedConnection);
    m_model = new StudioModel(this);
    m_model->swapAfterTransition = m_settings.general.swapScenesAfterTransition;
    m_mixer = new AudioMixer(this);
    m_mixer->setProviders([this] { return m_model->allSources(); }, [this] { return m_model->activeAudioSources(); });
    m_outputs = new OutputManager(m_model->renderThread(), m_mixer, this);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 16, 20, 12);
    outer->setSpacing(10);
    QLabel *subtitle = nullptr;
    auto *header = ui::pageHeader(QStringLiteral("studio-radio"), QColor(0xF8, 0x71, 0x71), tr("Studio de diffusion"),
                                  tr("Composez vos scènes, enregistrez et passez en direct."), &subtitle);
    m_livePill = new QLabel;
    m_recPill = new QLabel;
    header->addWidget(m_recPill, 0, Qt::AlignVCenter);
    header->addWidget(m_livePill, 0, Qt::AlignVCenter);
    outer->addLayout(header);

    m_win = new QMainWindow(nullptr, Qt::Widget);
    m_win->setStyleSheet(dockStyle());
    m_win->setDockNestingEnabled(true);
    m_win->setCentralWidget(buildCentral());
    QDockWidget *scenes = buildScenesDock();
    QDockWidget *sources = buildSourcesDock();
    auto *mixerDock = new QDockWidget(tr("Mixeur audio"));
    mixerDock->setObjectName(QStringLiteral("dockMixer"));
    m_mixerPanel = new MixerPanel(m_model, m_mixer);
    mixerDock->setWidget(m_mixerPanel);
    QDockWidget *transitions = buildTransitionsDock();
    QDockWidget *controls = buildControlsDock();
    QDockWidget *stats = buildStatsDock();
    m_win->addDockWidget(Qt::BottomDockWidgetArea, scenes);
    m_win->splitDockWidget(scenes, sources, Qt::Horizontal);
    m_win->splitDockWidget(sources, mixerDock, Qt::Horizontal);
    m_win->splitDockWidget(mixerDock, transitions, Qt::Horizontal);
    m_win->splitDockWidget(transitions, controls, Qt::Horizontal);
    m_win->tabifyDockWidget(transitions, stats);
    transitions->raise();
    // Tailles de départ : appliquées une fois la page affichée (avant, la mise en page est inconnue).
    m_applyDockSizes = [this, scenes, sources, mixerDock, transitions, controls] {
        m_win->resizeDocks({scenes, sources, mixerDock, transitions, controls}, {170, 230, 420, 260, 240},
                           Qt::Horizontal);
        m_win->resizeDocks({scenes}, {270}, Qt::Vertical);
    };

    m_statusLive = new QLabel;
    m_statusRec = new QLabel;
    m_statusPerf = new QLabel;
    m_message = new QLabel;
    m_message->setWordWrap(false);
    m_win->statusBar()->addWidget(m_message, 1);
    m_win->statusBar()->addPermanentWidget(m_statusLive);
    m_win->statusBar()->addPermanentWidget(m_statusRec);
    m_win->statusBar()->addPermanentWidget(m_statusPerf);
    m_win->statusBar()->setSizeGripEnabled(false);
    buildMenus();
    outer->addWidget(m_win, 1);

    const QByteArray state = QSettings().value(QStringLiteral("studio/dockState")).toByteArray();
    if (!state.isEmpty())
        m_win->restoreState(state, 1);

    // --- Signaux du modèle ---
    connect(m_model, &StudioModel::scenesChanged, this, &StudioPage::refreshScenes);
    connect(m_model, &StudioModel::programChanged, this, &StudioPage::refreshScenes);
    connect(m_model, &StudioModel::previewChanged, this, [this] {
        refreshScenes();
        refreshSources();
    });
    connect(m_model, &StudioModel::programChanged, this, &StudioPage::refreshSources);
    connect(m_model, &StudioModel::sceneItemsChanged, this, [this](const QString &scene) {
        if (scene == m_model->editingScene())
            refreshSources();
    });
    connect(m_model, &StudioModel::sourceChanged, this, &StudioPage::refreshSources);
    connect(m_model, &StudioModel::selectionChanged, this, [this](const QString &id) {
        const QSignalBlocker b(m_sources);
        for (int i = 0; i < m_sources->count(); ++i)
            if (m_sources->item(i)->data(kItemIdRole).toString() == id)
                m_sources->setCurrentRow(i);
        if (id.isEmpty())
            m_sources->clearSelection();
        m_single->update();
        m_preview->update();
    });
    connect(m_model, &StudioModel::studioModeChanged, this, [this] {
        updateStudioLayout();
        refreshSources();
    });
    connect(m_model, &StudioModel::transitionChanged, this, &StudioPage::refreshTransition);
    connect(m_model, &StudioModel::transitionStateChanged, this, [this](bool on) {
        if (!on) {
            const QSignalBlocker b(m_tbar);
            m_tbar->setValue(0);
        }
    });

    // --- Images ---
    connect(m_model->renderThread(), &RenderThread::displayFrames, this,
            [this](const QImage &program, const QImage &preview) {
                m_lastProgram = program;
                if (m_model->studioMode()) {
                    m_program->setImage(program);
                    m_preview->setImage(preview);
                } else {
                    m_single->setImage(program);
                }
                for (const auto &p : std::as_const(m_projectors))
                    if (p)
                        p->setImage(p->property("preview").toBool() && !preview.isNull() ? preview : program);
            },
            Qt::QueuedConnection);

    // --- Sorties ---
    connect(m_outputs, &OutputManager::stateChanged, this, &StudioPage::refreshControls);
    connect(m_outputs, &OutputManager::message, this, [this](const QString &text, bool error) {
        m_message->setText(text.section(QLatin1Char('\n'), 0, 0));
        m_message->setToolTip(text);
        m_message->setStyleSheet(error ? QStringLiteral("color: %1;").arg(theme::danger.name()) : QString());
        emit AppEvents::instance()->statusMessage(text.section(QLatin1Char('\n'), 0, 0));
        if (error && !m_outputs->isReconnecting() && !m_outputs->isActive(OutputManager::Stream)
            && text.contains(QLatin1String("diffusion"), Qt::CaseInsensitive) && isVisible())
            QMessageBox::warning(this, tr("Diffusion"), text);
    });

    m_statusTimer = new QTimer(this);
    connect(m_statusTimer, &QTimer::timeout, this, &StudioPage::refreshStatus);
    m_statusTimer->start(500);

    m_model->load();
    applySettings(m_settings);
    updateStudioLayout();
    refreshScenes();
    refreshSources();
    refreshTransition();
    refreshControls();
    installHotkeys();
}

StudioPage::~StudioPage()
{
    QSettings().setValue(QStringLiteral("studio/dockState"), m_win->saveState(1));
    AppEvents::instance()->setConversionRunning(false);
    for (const auto &p : std::as_const(m_projectors))
        if (p)
            p->close();
    // Ordre d'arrêt : sorties (fichiers finalisés), rendu, mixeur, puis sources (modèle).
    delete m_outputs;
    m_outputs = nullptr;
    m_model->renderThread()->stopRendering();
    m_mixer->stop();
    delete m_mixerPanel;
    m_mixerPanel = nullptr;
    delete m_model;
    m_model = nullptr;
}

void StudioPage::showEvent(QShowEvent *e)
{
    ToolPage::showEvent(e);
    ensureStarted();
    if (m_applyDockSizes) {
        QTimer::singleShot(0, this, [this] {
            if (m_applyDockSizes)
                m_applyDockSizes();
            m_applyDockSizes = nullptr;
        });
    }
}

void StudioPage::ensureStarted()
{
    if (m_started)
        return;
    m_started = true;
    m_model->applyAudioDevices(m_settings.audio);
    m_model->renderThread()->start(QThread::HighPriority);
    m_mixer->start();
    // Détection des encodeurs (GPU compris) en arrière-plan.
    if (!EncoderCatalog::probed()) {
        const QString ffmpeg = ffmpeg::ffmpegPath();
        (void)QtConcurrent::run([ffmpeg] { EncoderCatalog::probe(ffmpeg); });
    }
}

void StudioPage::applySettings(const StudioSettings &s)
{
    const bool outputs = m_outputs->isActive(OutputManager::Stream) || m_outputs->isActive(OutputManager::Record)
                         || m_outputs->isActive(OutputManager::Replay);
    StudioSettings next = s;
    if (outputs) {
        // Le canevas et la cadence ne changent pas en cours de sortie.
        next.video.base = m_settings.video.base;
        next.video.fpsNum = m_settings.video.fpsNum;
        next.video.fpsDen = m_settings.video.fpsDen;
    }
    m_settings = next;
    m_settings.save();
    m_model->setCanvasSize(m_settings.video.base);
    m_model->swapAfterTransition = m_settings.general.swapScenesAfterTransition;
    m_model->renderThread()->setFrameRate(m_settings.video.fpsNum, m_settings.video.fpsDen);
    m_model->renderThread()->setPreviewFps(m_settings.advanced.previewFps);
    m_mixer->configure(m_settings.audio);
    if (m_started)
        m_model->applyAudioDevices(m_settings.audio);
    for (CanvasView *v : {m_single, m_preview, m_program}) {
        v->setCanvasSize(m_settings.video.base);
        v->setSnapping(m_settings.general.snapping, m_settings.general.snapDistance);
        v->setSafeAreas(m_settings.general.showSafeAreas);
    }
    installHotkeys();
    refreshControls();
}

// ---------------------------------------------------------------------------
// Construction de l'interface
// ---------------------------------------------------------------------------
QWidget *StudioPage::buildCentral()
{
    m_centerStack = new QStackedWidget;
    m_single = new CanvasView;
    m_single->setEditable(m_model, true);
    m_centerStack->addWidget(m_single);

    auto *studio = new QWidget;
    auto *h = new QHBoxLayout(studio);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    m_preview = new CanvasView;
    m_preview->setEditable(m_model, true);
    m_preview->setLabel(tr("Aperçu"), QColor(0x22, 0x8b, 0x4f, 220));
    m_program = new CanvasView;
    m_program->setLabel(tr("Programme"), QColor(0xc0, 0x30, 0x30, 220));
    auto *middle = new QWidget;
    middle->setFixedWidth(118);
    auto *mv = new QVBoxLayout(middle);
    mv->setContentsMargins(0, 0, 0, 0);
    mv->addStretch();
    m_transitionButton = ui::button(tr("Transition"), QStringLiteral("arrow-right"), true);
    connect(m_transitionButton, &QPushButton::clicked, this, [this] { m_model->transitionPreviewToProgram(); });
    mv->addWidget(m_transitionButton);
    auto *cut = ui::button(tr("Coupure"));
    connect(cut, &QPushButton::clicked, this, [this] {
        TransitionSpec t;
        t.type = QStringLiteral("cut");
        m_model->transitionPreviewToProgram(t);
    });
    auto *fade = ui::button(tr("Fondu"));
    connect(fade, &QPushButton::clicked, this, [this] {
        TransitionSpec t;
        t.type = QStringLiteral("fade");
        t.durationMs = 300;
        m_model->transitionPreviewToProgram(t);
    });
    mv->addWidget(cut);
    mv->addWidget(fade);
    m_tbar = new QSlider(Qt::Vertical);
    m_tbar->setRange(0, 1000);
    m_tbar->setMinimumHeight(110);
    m_tbar->setToolTip(tr("Barre en T : transition manuelle"));
    connect(m_tbar, &QSlider::valueChanged, this, [this](int v) { m_model->setManualProgress(v / 1000.0); });
    connect(m_tbar, &QSlider::sliderReleased, this, [this] {
        if (m_tbar->value() >= 1000 || !m_model->isTransitioning()) {
            const QSignalBlocker b(m_tbar);
            m_tbar->setValue(0);
        }
    });
    mv->addWidget(m_tbar, 0, Qt::AlignHCenter);
    mv->addStretch();
    h->addWidget(m_preview, 1);
    h->addWidget(middle);
    h->addWidget(m_program, 1);
    m_centerStack->addWidget(studio);

    for (CanvasView *v : {m_single, m_preview}) {
        connect(v, &CanvasView::itemDoubleClicked, this, [this](const QString &itemId) {
            if (const SceneItem *it = m_model->item(m_model->editingScene(), itemId))
                openProperties(it->sourceId);
        });
        connect(v, &CanvasView::contextMenuRequested, this, &StudioPage::showSourceMenu);
        connect(v, &CanvasView::deleteRequested, this, [this](const QString &) { removeSelected(); });
        connect(v, &CanvasView::filesDropped, this, &StudioPage::openFiles);
    }
    connect(m_program, &CanvasView::contextMenuRequested, this, [this](const QString &, const QPoint &pos) {
        QMenu menu;
        QMenu *proj = menu.addMenu(tr("Projecteur plein écran (programme)"));
        const auto screens = QGuiApplication::screens();
        for (int i = 0; i < screens.size(); ++i)
            proj->addAction(tr("Écran %1 : %2").arg(i + 1).arg(screens.at(i)->name()), this, [this, i] { openProjector(i, false); });
        menu.addAction(tr("Projecteur fenêtré (programme)"), this, [this] { openProjector(-1, false); });
        menu.addAction(tr("Capture d'écran du programme"), this, &StudioPage::takeScreenshot);
        menu.exec(pos);
    });
    return m_centerStack;
}

QDockWidget *StudioPage::buildScenesDock()
{
    auto *dock = new QDockWidget(tr("Scènes"));
    dock->setObjectName(QStringLiteral("dockScenes"));
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(6, 6, 6, 6);
    m_scenes = new QListWidget;
    m_scenes->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_scenes->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_scenes, 1);
    auto *row = new QHBoxLayout;
    auto *add = ui::iconButton(QStringLiteral("plus"), tr("Ajouter une scène"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer la scène"));
    auto *up = ui::iconButton(QStringLiteral("studio-chevron-up"), tr("Monter"));
    auto *down = ui::iconButton(QStringLiteral("studio-chevron-down"), tr("Descendre"));
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch();
    row->addWidget(up);
    row->addWidget(down);
    v->addLayout(row);
    dock->setWidget(w);

    auto current = [this] { return m_scenes->currentItem() ? m_scenes->currentItem()->data(Qt::UserRole).toString() : QString(); };
    connect(add, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Nouvelle scène"), tr("Nom de la scène :"), QLineEdit::Normal,
                                                   m_model->uniqueSceneName(tr("Scène")), &ok);
        if (ok)
            m_model->addScene(name);
    });
    connect(del, &QPushButton::clicked, this, [this, current] {
        const QString id = current();
        const Scene *s = m_model->scene(id);
        if (!s || m_model->scenes().size() <= 1)
            return;
        if (askYesNo(this, tr("Supprimer la scène"), tr("Supprimer « %1 » ?").arg(s->name)) == QMessageBox::Yes)
            m_model->removeScene(id);
    });
    connect(up, &QPushButton::clicked, this, [this, current] { m_model->moveScene(current(), -1); });
    connect(down, &QPushButton::clicked, this, [this, current] { m_model->moveScene(current(), 1); });
    connect(m_scenes, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        m_model->selectScene(it->data(Qt::UserRole).toString());
    });
    connect(m_scenes, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
        // Double-clic en mode studio : passe directement la scène au programme.
        if (m_model->studioMode()) {
            m_model->selectScene(it->data(Qt::UserRole).toString());
            m_model->transitionPreviewToProgram();
        }
    });
    connect(m_scenes, &QListWidget::itemChanged, this, [this](QListWidgetItem *it) {
        m_model->renameScene(it->data(Qt::UserRole).toString(), it->text());
    });
    connect(m_scenes, &QListWidget::customContextMenuRequested, this, [this, current](const QPoint &pos) {
        const QString id = current();
        QMenu menu;
        menu.addAction(tr("Ajouter une scène…"), this, [this] { m_model->addScene(); });
        if (!id.isEmpty()) {
            menu.addAction(tr("Dupliquer"), this, [this, id] { m_model->duplicateScene(id); });
            menu.addAction(tr("Renommer"), this, [this] {
                if (m_scenes->currentItem())
                    m_scenes->editItem(m_scenes->currentItem());
            });
            menu.addAction(tr("Supprimer"), this, [this, id] { m_model->removeScene(id); });
            menu.addSeparator();
            menu.addAction(tr("Passer au programme"), this, [this, id] {
                if (m_model->studioMode()) {
                    m_model->selectScene(id);
                    m_model->transitionPreviewToProgram();
                } else {
                    m_model->selectScene(id);
                }
            });
        }
        menu.exec(m_scenes->viewport()->mapToGlobal(pos));
    });
    return dock;
}

QDockWidget *StudioPage::buildSourcesDock()
{
    auto *dock = new QDockWidget(tr("Sources"));
    dock->setObjectName(QStringLiteral("dockSources"));
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(6, 6, 6, 6);
    m_sources = new QListWidget;
    m_sources->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_sources, 1);
    auto *row = new QHBoxLayout;
    auto *add = ui::iconButton(QStringLiteral("plus"), tr("Ajouter une source"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer"));
    auto *props = ui::iconButton(QStringLiteral("settings"), tr("Propriétés"));
    auto *filters = ui::iconButton(QStringLiteral("studio-filter"), tr("Filtres"));
    auto *up = ui::iconButton(QStringLiteral("studio-chevron-up"), tr("Monter (premier plan)"));
    auto *down = ui::iconButton(QStringLiteral("studio-chevron-down"), tr("Descendre (arrière-plan)"));
    for (QPushButton *b : {add, del, props, filters})
        row->addWidget(b);
    row->addStretch();
    row->addWidget(up);
    row->addWidget(down);
    v->addLayout(row);
    dock->setWidget(w);

    connect(add, &QPushButton::clicked, this, [this, add] {
        QMenu menu;
        for (const SourceTypeInfo &t : sourceTypes())
            menu.addAction(icons::icon(t.icon, theme::text), t.label, this, [this, t] { addSourceOfType(t.id); })
                ->setToolTip(t.description);
        menu.setToolTipsVisible(true);
        menu.addSeparator();
        QMenu *existing = menu.addMenu(tr("Source existante"));
        for (const auto &s : m_model->allSources())
            if (!s->isGlobal())
                existing->addAction(s->name(), this, [this, id = s->id()] {
                    m_model->addExistingSource(m_model->editingScene(), id);
                });
        existing->setEnabled(!existing->isEmpty());
        menu.exec(add->mapToGlobal(QPoint(0, add->height())));
    });
    connect(del, &QPushButton::clicked, this, &StudioPage::removeSelected);
    connect(props, &QPushButton::clicked, this, [this] {
        if (const SceneItem *it = m_model->item(m_model->editingScene(), m_model->selectedItem()))
            openProperties(it->sourceId);
    });
    connect(filters, &QPushButton::clicked, this, [this] {
        if (const SceneItem *it = m_model->item(m_model->editingScene(), m_model->selectedItem()))
            openFilters(it->sourceId);
    });
    connect(up, &QPushButton::clicked, this, [this] { m_model->moveItem(m_model->editingScene(), m_model->selectedItem(), 1); });
    connect(down, &QPushButton::clicked, this, [this] { m_model->moveItem(m_model->editingScene(), m_model->selectedItem(), -1); });
    connect(m_sources, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *it) {
        if (it)
            m_model->setSelectedItem(it->data(kItemIdRole).toString());
    });
    connect(m_sources, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
        if (const SceneItem *si = m_model->item(m_model->editingScene(), it->data(kItemIdRole).toString()))
            openProperties(si->sourceId);
    });
    connect(m_sources, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *it = m_sources->itemAt(pos);
        showSourceMenu(it ? it->data(kItemIdRole).toString() : QString(), m_sources->viewport()->mapToGlobal(pos));
    });
    return dock;
}

QDockWidget *StudioPage::buildTransitionsDock()
{
    auto *dock = new QDockWidget(tr("Transitions"));
    dock->setObjectName(QStringLiteral("dockTransitions"));
    auto *w = new QWidget;
    auto *f = new QFormLayout(w);
    f->setContentsMargins(8, 8, 8, 8);
    m_transitionType = new QComboBox;
    for (const TransitionType &t : transitionTypes())
        m_transitionType->addItem(t.label, t.id);
    m_transitionDuration = new QSpinBox;
    m_transitionDuration->setRange(50, 20000);
    m_transitionDuration->setSingleStep(50);
    m_transitionDuration->setSuffix(QStringLiteral(" ms"));
    m_transitionDirection = new QComboBox;
    m_transitionDirection->addItem(tr("Vers la gauche"), "left");
    m_transitionDirection->addItem(tr("Vers la droite"), "right");
    m_transitionDirection->addItem(tr("Vers le haut"), "up");
    m_transitionDirection->addItem(tr("Vers le bas"), "down");
    m_transitionColor = new QPushButton;
    f->addRow(tr("Type"), m_transitionType);
    f->addRow(tr("Durée"), m_transitionDuration);
    f->addRow(tr("Sens"), m_transitionDirection);
    f->addRow(tr("Couleur"), m_transitionColor);
    dock->setWidget(w);

    auto commit = [this] {
        TransitionSpec t = m_model->transition();
        t.type = m_transitionType->currentData().toString();
        t.durationMs = m_transitionDuration->value();
        t.direction = m_transitionDirection->currentData().toString();
        m_model->setTransition(t);
    };
    connect(m_transitionType, qOverload<int>(&QComboBox::currentIndexChanged), this, commit);
    connect(m_transitionDuration, qOverload<int>(&QSpinBox::valueChanged), this, commit);
    connect(m_transitionDirection, qOverload<int>(&QComboBox::currentIndexChanged), this, commit);
    connect(m_transitionColor, &QPushButton::clicked, this, [this] {
        TransitionSpec t = m_model->transition();
        const QColor c = QColorDialog::getColor(t.color, this);
        if (c.isValid()) {
            t.color = c;
            m_model->setTransition(t);
        }
    });
    return dock;
}

QDockWidget *StudioPage::buildControlsDock()
{
    auto *dock = new QDockWidget(tr("Commandes"));
    dock->setObjectName(QStringLiteral("dockControls"));
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(6);
    m_streamButton = ui::button(tr("Démarrer le streaming"), QStringLiteral("studio-radio"), true);
    m_recordButton = ui::button(tr("Démarrer l'enregistrement"), QStringLiteral("studio-record"));
    m_pauseButton = ui::button(tr("Pause"), QStringLiteral("pause"));
    m_replayButton = ui::button(tr("Tampon de relecture"), QStringLiteral("studio-replay"));
    m_saveReplayButton = ui::iconButton(QStringLiteral("save"), tr("Enregistrer la relecture"));
    m_studioButton = ui::button(tr("Mode studio"), QStringLiteral("studio-layers"));
    m_studioButton->setCheckable(true);
    auto *settings = ui::button(tr("Paramètres"), QStringLiteral("settings"));
    auto *folder = ui::button(tr("Enregistrements"), QStringLiteral("folder"));
    v->addWidget(m_streamButton);
    m_destinationsLabel = new QLabel;
    m_destinationsLabel->setObjectName(QStringLiteral("Muted"));
    m_destinationsLabel->setWordWrap(true);
    m_destinationsLabel->setTextFormat(Qt::RichText);
    connect(m_destinationsLabel, &QLabel::linkActivated, this, [this] { openSettings(QStringLiteral("stream")); });
    v->addWidget(m_destinationsLabel);
    auto *recRow = new QHBoxLayout;
    recRow->addWidget(m_recordButton, 1);
    recRow->addWidget(m_pauseButton);
    v->addLayout(recRow);
    auto *repRow = new QHBoxLayout;
    repRow->addWidget(m_replayButton, 1);
    repRow->addWidget(m_saveReplayButton);
    v->addLayout(repRow);
    v->addWidget(m_studioButton);
    v->addWidget(settings);
    v->addWidget(folder);
    v->addStretch();
    dock->setWidget(w);

    connect(m_streamButton, &QPushButton::clicked, this, &StudioPage::toggleStream);
    connect(m_recordButton, &QPushButton::clicked, this, &StudioPage::toggleRecord);
    connect(m_pauseButton, &QPushButton::clicked, this, [this] {
        m_outputs->setRecordPaused(!m_outputs->isRecordPaused());
    });
    connect(m_replayButton, &QPushButton::clicked, this, &StudioPage::toggleReplay);
    connect(m_saveReplayButton, &QPushButton::clicked, m_outputs, &OutputManager::saveReplay);
    connect(m_studioButton, &QPushButton::toggled, this, [this](bool on) { m_model->setStudioMode(on); });
    connect(settings, &QPushButton::clicked, this, [this] { openSettings(); });
    connect(folder, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_settings.record.folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_settings.record.folder));
    });
    return dock;
}

QDockWidget *StudioPage::buildStatsDock()
{
    auto *dock = new QDockWidget(tr("Statistiques"));
    dock->setObjectName(QStringLiteral("dockStats"));
    m_statsLabel = new QLabel;
    m_statsLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_statsLabel->setContentsMargins(10, 8, 10, 8);
    m_statsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dock->setWidget(m_statsLabel);
    return dock;
}

void StudioPage::buildMenus()
{
    QMenuBar *bar = m_win->menuBar();
    QMenu *file = bar->addMenu(tr("Fichier"));
    file->addAction(tr("Afficher les enregistrements"), this, [this] {
        QDir().mkpath(m_settings.record.folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_settings.record.folder));
    });
    file->addAction(tr("Envoyer le dernier enregistrement au dépôt de médias"), this, [this] {
        if (!m_outputs->lastRecording().isEmpty())
            emit AppEvents::instance()->filesSentToTool(QStringLiteral("library"), {m_outputs->lastRecording()});
    });
    file->addAction(tr("Monter le dernier enregistrement"), this, [this] {
        if (!m_outputs->lastRecording().isEmpty())
            emit AppEvents::instance()->openToolRequested(QStringLiteral("editor"), {m_outputs->lastRecording()});
    });
    file->addSeparator();
    file->addAction(tr("Exporter la collection de scènes…"), this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Exporter la collection"), tr("scenes.json"),
                                                          tr("Collection de scènes (*.json)"));
        if (!path.isEmpty())
            m_model->save(path);
    });
    file->addAction(tr("Importer une collection de scènes…"), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Importer une collection"), QString(),
                                                          tr("Collection de scènes (*.json)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            m_model->fromMap(QJsonDocument::fromJson(f.readAll()).toVariant().toMap());
            m_model->applyAudioDevices(m_settings.audio);
            m_model->save();
        }
    });
    file->addSeparator();
    file->addAction(tr("Paramètres…"), this, [this] { openSettings(); });

    QMenu *view = bar->addMenu(tr("Affichage"));
    for (QDockWidget *d : m_win->findChildren<QDockWidget *>())
        view->addAction(d->toggleViewAction());
    view->addSeparator();
    QMenu *proj = view->addMenu(tr("Projecteur plein écran (programme)"));
    const auto screens = QGuiApplication::screens();
    for (int i = 0; i < screens.size(); ++i)
        proj->addAction(tr("Écran %1 : %2").arg(i + 1).arg(screens.at(i)->name()), this, [this, i] { openProjector(i, false); });
    view->addAction(tr("Projecteur fenêtré (programme)"), this, [this] { openProjector(-1, false); });
    view->addAction(tr("Projecteur fenêtré (aperçu)"), this, [this] { openProjector(-1, true); });
    view->addSeparator();
    view->addAction(tr("Réinitialiser la disposition"), this, [this] {
        for (QDockWidget *d : m_win->findChildren<QDockWidget *>()) {
            d->setFloating(false);
            d->show();
        }
    });

    QMenu *tools = bar->addMenu(tr("Outils"));
    tools->addAction(tr("Propriétés audio avancées…"), this, [this] {
        AdvancedAudioDialog dlg(m_model, this);
        dlg.exec();
        m_mixerPanel->rebuild();
    });
    tools->addAction(tr("Capture d'écran du programme"), this, &StudioPage::takeScreenshot);
    tools->addAction(tr("Paramètres de diffusion (clé de flux)…"), this, [this] { openSettings(QStringLiteral("stream")); });
}

// ---------------------------------------------------------------------------
// Rafraîchissements
// ---------------------------------------------------------------------------
void StudioPage::refreshScenes()
{
    const QSignalBlocker b(m_scenes);
    m_scenes->clear();
    for (const Scene &s : m_model->scenes()) {
        auto *it = new QListWidgetItem(s.name);
        it->setData(Qt::UserRole, s.id);
        it->setFlags(it->flags() | Qt::ItemIsEditable);
        QString icon;
        QColor color = theme::textMuted;
        if (s.id == m_model->programScene()) {
            icon = QStringLiteral("studio-record");
            color = theme::danger;
        } else if (m_model->studioMode() && s.id == m_model->previewScene()) {
            icon = QStringLiteral("studio-eye");
            color = theme::success;
        }
        if (!icon.isEmpty())
            it->setIcon(icons::icon(icon, color, icon == QLatin1String("studio-record")));
        m_scenes->addItem(it);
        if (s.id == m_model->editingScene())
            m_scenes->setCurrentItem(it);
    }
}

void StudioPage::refreshSources()
{
    const QSignalBlocker b(m_sources);
    m_sources->clear();
    const Scene *sc = m_model->scene(m_model->editingScene());
    if (!sc) {
        m_single->setPlaceholder(QString());
        return;
    }
    for (int i = sc->items.size() - 1; i >= 0; --i) {
        const SceneItem &it = sc->items.at(i);
        auto src = m_model->source(it.sourceId);
        if (!src)
            continue;
        auto *row = new QListWidgetItem;
        row->setData(kItemIdRole, it.id);
        const SourceTypeInfo *info = findSourceType(src->type());
        row->setToolTip(src->status().isEmpty() ? (info ? info->label : QString()) : src->status());
        m_sources->addItem(row);

        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(6, 2, 4, 2);
        h->setSpacing(6);
        auto *ic = new QLabel;
        ic->setPixmap(icons::pixmap(info ? info->icon : QStringLiteral("image"),
                                    src->status().isEmpty() ? theme::textMuted : theme::warning, 16));
        auto *name = new QLabel(src->name());
        if (!it.visible)
            name->setStyleSheet(QStringLiteral("color: %1;").arg(theme::textMuted.name()));
        auto *eye = new QToolButton;
        eye->setAutoRaise(true);
        eye->setIcon(icons::icon(it.visible ? QStringLiteral("studio-eye") : QStringLiteral("studio-eye-off"),
                                 it.visible ? theme::text : theme::textMuted));
        eye->setToolTip(it.visible ? tr("Masquer") : tr("Afficher"));
        auto *lock = new QToolButton;
        lock->setAutoRaise(true);
        lock->setIcon(icons::icon(it.locked ? QStringLiteral("studio-lock") : QStringLiteral("studio-unlock"),
                                  it.locked ? theme::warning : theme::textMuted));
        lock->setToolTip(it.locked ? tr("Déverrouiller") : tr("Verrouiller"));
        const QString sceneId = sc->id, itemId = it.id;
        const bool visible = it.visible, locked = it.locked;
        connect(eye, &QToolButton::clicked, this, [this, sceneId, itemId, visible] { m_model->setItemVisible(sceneId, itemId, !visible); });
        connect(lock, &QToolButton::clicked, this, [this, sceneId, itemId, locked] { m_model->setItemLocked(sceneId, itemId, !locked); });
        h->addWidget(ic);
        h->addWidget(name, 1);
        h->addWidget(eye);
        h->addWidget(lock);
        row->setSizeHint(QSize(100, 32));
        m_sources->setItemWidget(row, w);
        if (it.id == m_model->selectedItem())
            m_sources->setCurrentItem(row);
    }
    const QString hint = sc->items.isEmpty()
                             ? tr("Scène vide : ajoutez une source avec « + » dans le panneau Sources,\n"
                                  "ou glissez une image ou une vidéo ici.")
                             : QString();
    m_single->setPlaceholder(hint);
    m_preview->setPlaceholder(hint);
    m_single->update();
    m_preview->update();
}

void StudioPage::refreshTransition()
{
    const TransitionSpec t = m_model->transition();
    const QSignalBlocker b1(m_transitionType), b2(m_transitionDuration), b3(m_transitionDirection);
    {
        const int i = m_transitionType->findData(t.type);
        if (i >= 0)
            m_transitionType->setCurrentIndex(i);
    }
    m_transitionDuration->setValue(t.durationMs);
    const int d = m_transitionDirection->findData(t.direction);
    if (d >= 0)
        m_transitionDirection->setCurrentIndex(d);
    bool hasDir = false, hasColor = false;
    for (const TransitionType &tt : transitionTypes())
        if (tt.id == t.type) {
            hasDir = tt.hasDirection;
            hasColor = tt.hasColor;
        }
    m_transitionDirection->setEnabled(hasDir);
    m_transitionColor->setEnabled(hasColor);
    m_transitionDuration->setEnabled(t.type != QLatin1String("cut"));
    m_transitionColor->setText(t.color.name().toUpper());
    m_transitionColor->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; }")
                                         .arg(t.color.name(), t.color.lightnessF() > 0.55 ? QStringLiteral("#111")
                                                                                         : QStringLiteral("#fff")));
}

void StudioPage::updateStudioLayout()
{
    const bool studio = m_model->studioMode();
    m_centerStack->setCurrentIndex(studio ? 1 : 0);
    {
        const QSignalBlocker b(m_studioButton);
        m_studioButton->setChecked(studio);
    }
    m_model->renderThread()->setPreviewWidth(960);
    refreshScenes();
}

void StudioPage::refreshControls()
{
    const bool live = m_outputs->isActive(OutputManager::Stream);
    const bool reconnecting = m_outputs->isReconnecting();
    const bool rec = m_outputs->isActive(OutputManager::Record);
    const bool replay = m_outputs->isActive(OutputManager::Replay);
    m_streamButton->setText(live ? tr("Arrêter le streaming")
                                 : (reconnecting ? tr("Annuler la reconnexion") : tr("Démarrer le streaming")));
    m_streamButton->setProperty("danger", live || reconnecting);
    m_streamButton->setProperty("primary", !(live || reconnecting));
    m_recordButton->setText(rec ? tr("Arrêter l'enregistrement") : tr("Démarrer l'enregistrement"));
    m_recordButton->setProperty("danger", rec);
    m_pauseButton->setEnabled(rec);
    m_pauseButton->setText(m_outputs->isRecordPaused() ? tr("Reprendre") : tr("Pause"));
    m_replayButton->setText(replay ? tr("Arrêter la relecture") : tr("Tampon de relecture"));
    m_replayButton->setVisible(m_settings.record.replayBuffer || replay);
    m_saveReplayButton->setVisible(m_settings.record.replayBuffer || replay);
    m_saveReplayButton->setEnabled(replay);
    for (QPushButton *b : {m_streamButton, m_recordButton, m_replayButton}) {
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
    refreshDestinations();
    m_livePill->setVisible(live || reconnecting);
    ui::setPillState(m_livePill, reconnecting ? "warn" : "error", reconnecting ? tr("RECONNEXION") : tr("● EN DIRECT"));
    m_recPill->setVisible(rec);
    ui::setPillState(m_recPill, m_outputs->isRecordPaused() ? "warn" : "error",
                     m_outputs->isRecordPaused() ? tr("❚❚ PAUSE") : tr("● REC"));
    AppEvents::instance()->setConversionRunning(live || rec || replay || reconnecting);
    refreshStatus();
}

void StudioPage::refreshDestinations()
{
    if (!m_destinationsLabel)
        return;
    const bool live = m_outputs && (m_outputs->isActive(OutputManager::Stream) || m_outputs->isReconnecting());
    QStringList rows;
    auto row = [&rows](const QString &dot, const QString &color, const QString &name, const QString &state,
                       const QString &tip) {
        rows << QStringLiteral("<span style='color:%1'>%2</span> %3 <span style='color:%4'>%5</span>%6")
                    .arg(color, dot, name.toHtmlEscaped(), theme::textMuted.name(), state.toHtmlEscaped(),
                         tip.isEmpty() ? QString() : QStringLiteral("<br><small>%1</small>").arg(tip.toHtmlEscaped()));
    };
    if (live && m_outputs) {
        for (const OutputManager::DestinationState &d : m_outputs->destinations()) {
            switch (d.state) {
            case OutputManager::DestinationState::Connecting:
                row(QStringLiteral("●"), theme::warning.name(), d.name, tr("connexion…"), QString());
                break;
            case OutputManager::DestinationState::Live:
                row(QStringLiteral("●"), theme::danger.name(), d.name, tr("en direct"), QString());
                break;
            case OutputManager::DestinationState::Failed:
                row(QStringLiteral("✕"), theme::danger.name(), d.name, tr("décroché"), d.message.left(120));
                break;
            case OutputManager::DestinationState::Stopped:
                row(QStringLiteral("○"), theme::textMuted.name(), d.name, tr("arrêté"), QString());
                break;
            }
        }
    } else {
        QList<StreamDestination> all;
        all.append(m_settings.stream.primary());
        all.append(m_settings.stream.extraDestinations);
        int active = 0;
        for (const StreamDestination &d : all)
            active += d.enabled ? 1 : 0;
        if (all.size() > 1 || active == 0) {
            for (const StreamDestination &d : all)
                row(d.enabled ? QStringLiteral("●") : QStringLiteral("○"),
                    d.enabled ? theme::success.name() : theme::textMuted.name(), d.displayName(),
                    d.enabled ? tr("prêt") : tr("désactivé"), QString());
        } else {
            row(QStringLiteral("●"), theme::success.name(), all.first().displayName(), QString(), QString());
        }
    }
    if (!live)
        rows << QStringLiteral("<a href='stream'>%1</a>").arg(tr("Plateformes de diffusion…"));
    m_destinationsLabel->setText(rows.join(QStringLiteral("<br>")));
}

void StudioPage::refreshStatus()
{
    if (!m_outputs)
        return;
    RenderThread *r = m_model->renderThread();
    const bool live = m_outputs->isActive(OutputManager::Stream);
    const bool rec = m_outputs->isActive(OutputManager::Record);
    const OutputStats ls = m_outputs->stats(OutputManager::Stream);
    m_statusLive->setText(live ? tr("🔴 DIRECT %1 · %2 kb/s").arg(hms(m_outputs->elapsedMs(OutputManager::Stream)))
                                     .arg(qRound(ls.bitrateKbps))
                               : tr("DIRECT 00:00:00"));
    m_statusRec->setText(rec ? tr("⏺ REC %1").arg(hms(m_outputs->elapsedMs(OutputManager::Record))) : tr("REC 00:00:00"));
    m_statusPerf->setText(tr("%1 i/s · rendu %2 ms")
                              .arg(r->actualFps(), 0, 'f', 1)
                              .arg(r->averageRenderMs(), 0, 'f', 1));
    if (m_statsLabel && m_statsLabel->isVisible()) {
        const OutputStats rs = m_outputs->stats(OutputManager::Record);
        QString html = QStringLiteral("<table cellspacing='4'>");
        auto row = [&html](const QString &k, const QString &v) {
            html += QStringLiteral("<tr><td style='color:%1'>%2</td><td><b>%3</b></td></tr>").arg(theme::textMuted.name(), k, v);
        };
        row(tr("Cadence de rendu"), tr("%1 / %2 i/s").arg(r->actualFps(), 0, 'f', 2).arg(m_settings.video.fps(), 0, 'f', 2));
        row(tr("Temps de rendu moyen"), tr("%1 ms").arg(r->averageRenderMs(), 0, 'f', 2));
        row(tr("Images en retard (rendu)"), QString::number(r->laggedFrames()));
        row(tr("Diffusion : débit"), live ? tr("%1 kb/s").arg(qRound(ls.bitrateKbps)) : QStringLiteral("—"));
        row(tr("Diffusion : envoyé"), live ? fmt::size(ls.totalBytes) : QStringLiteral("—"));
        row(tr("Diffusion : images sautées (encodeur)"), QString::number(m_outputs->skippedFrames(OutputManager::Stream)));
        row(tr("Diffusion : images perdues / dupliquées"), QStringLiteral("%1 / %2").arg(ls.dropFrames).arg(ls.dupFrames));
        row(tr("Diffusion : vitesse d'encodage"), live ? QStringLiteral("%1×").arg(ls.speed, 0, 'f', 2) : QStringLiteral("—"));
        row(tr("Enregistrement : taille"), rec ? fmt::size(rs.totalBytes) : QStringLiteral("—"));
        row(tr("Enregistrement : images sautées"), QString::number(m_outputs->skippedFrames(OutputManager::Record)));
        html += QStringLiteral("</table>");
        m_statsLabel->setText(html);
    }
}

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------
void StudioPage::addSourceOfType(const QString &type)
{
    const SourceTypeInfo *info = findSourceType(type);
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Nouvelle source"), tr("Nom de la source :"), QLineEdit::Normal,
                                               m_model->uniqueSourceName(info ? info->label : type), &ok);
    if (!ok)
        return;
    QVariantMap defaults = withDefaults(sourceProperties(type, m_model->sceneOptions(m_model->editingScene())), {});
    if (type == QLatin1String("text"))
        defaults.insert(QStringLiteral("text"), name);
    const QString itemId = m_model->addSource(m_model->editingScene(), type, name, defaults);
    if (const SceneItem *it = m_model->item(m_model->editingScene(), itemId))
        openProperties(it->sourceId);
}

void StudioPage::openFiles(const QStringList &files)
{
    ensureStarted();
    for (const QString &f : files) {
        const bool image = isImageFile(f);
        QVariantMap settings;
        if (image)
            settings.insert(QStringLiteral("file"), f);
        else
            settings = QVariantMap{{"local", true}, {"file", f}, {"loop", true}, {"audio", true}, {"hwDecode", false}};
        m_model->addSource(m_model->editingScene(), image ? QStringLiteral("image") : QStringLiteral("media"),
                           QFileInfo(f).completeBaseName(), settings);
    }
}

void StudioPage::showSourceMenu(const QString &itemId, const QPoint &globalPos)
{
    const QString scene = m_model->editingScene();
    const SceneItem *it = m_model->item(scene, itemId);
    QMenu menu;
    QMenu *add = menu.addMenu(icons::icon(QStringLiteral("plus"), theme::text), tr("Ajouter"));
    for (const SourceTypeInfo &t : sourceTypes())
        add->addAction(icons::icon(t.icon, theme::text), t.label, this, [this, t] { addSourceOfType(t.id); });
    if (it) {
        const QString srcId = it->sourceId;
        auto src = m_model->source(srcId);
        menu.addSeparator();
        menu.addAction(tr("Renommer…"), this, [this, srcId] {
            auto s = m_model->source(srcId);
            bool ok = false;
            const QString n = QInputDialog::getText(this, tr("Renommer"), tr("Nom :"), QLineEdit::Normal, s->name(), &ok);
            if (ok)
                m_model->renameSource(srcId, n);
        });
        menu.addAction(tr("Propriétés…"), this, [this, srcId] { openProperties(srcId); });
        menu.addAction(tr("Filtres…"), this, [this, srcId] { openFilters(srcId); });
        QMenu *tr_ = menu.addMenu(tr("Transformer"));
        tr_->addAction(tr("Modifier la transformation…"), this, [this, itemId] { openTransform(itemId); });
        tr_->addAction(tr("Réinitialiser"), this, [this, scene, itemId] { m_model->resetItemTransform(scene, itemId); });
        tr_->addSeparator();
        tr_->addAction(tr("Ajuster à l'écran"), this, [this, scene, itemId] { m_model->fitItem(scene, itemId, false); });
        tr_->addAction(tr("Étirer à l'écran"), this, [this, scene, itemId] { m_model->fitItem(scene, itemId, true); });
        tr_->addAction(tr("Centrer"), this, [this, scene, itemId] {
            m_model->centerItem(scene, itemId, Qt::Horizontal | Qt::Vertical);
        });
        tr_->addAction(tr("Centrer horizontalement"), this, [this, scene, itemId] { m_model->centerItem(scene, itemId, Qt::Horizontal); });
        tr_->addAction(tr("Centrer verticalement"), this, [this, scene, itemId] { m_model->centerItem(scene, itemId, Qt::Vertical); });
        tr_->addSeparator();
        auto modify = [this, scene, itemId](const std::function<void(ItemTransform &)> &fn) {
            if (const SceneItem *s = m_model->item(scene, itemId)) {
                ItemTransform t = s->transform;
                fn(t);
                m_model->setItemTransform(scene, itemId, t);
            }
        };
        tr_->addAction(tr("Retourner horizontalement"), this, [modify] { modify([](ItemTransform &t) { t.flipH = !t.flipH; }); });
        tr_->addAction(tr("Retourner verticalement"), this, [modify] { modify([](ItemTransform &t) { t.flipV = !t.flipV; }); });
        tr_->addAction(tr("Rotation 90° horaire"), this, [modify] { modify([](ItemTransform &t) { t.rotation = std::fmod(t.rotation + 90, 360); }); });
        tr_->addAction(tr("Rotation 90° antihoraire"), this, [modify] { modify([](ItemTransform &t) { t.rotation = std::fmod(t.rotation + 270, 360); }); });
        tr_->addAction(tr("Rotation 180°"), this, [modify] { modify([](ItemTransform &t) { t.rotation = std::fmod(t.rotation + 180, 360); }); });
        QMenu *order = menu.addMenu(tr("Ordre"));
        order->addAction(tr("Monter"), this, [this, scene, itemId] { m_model->moveItem(scene, itemId, 1); });
        order->addAction(tr("Descendre"), this, [this, scene, itemId] { m_model->moveItem(scene, itemId, -1); });
        order->addAction(tr("Tout en haut"), this, [this, scene, itemId] { m_model->moveItem(scene, itemId, 1000); });
        order->addAction(tr("Tout en bas"), this, [this, scene, itemId] { m_model->moveItem(scene, itemId, -1000); });
        menu.addAction(it->visible ? tr("Masquer") : tr("Afficher"), this,
                       [this, scene, itemId, v = it->visible] { m_model->setItemVisible(scene, itemId, !v); });
        menu.addAction(it->locked ? tr("Déverrouiller") : tr("Verrouiller"), this,
                       [this, scene, itemId, l = it->locked] { m_model->setItemLocked(scene, itemId, !l); });
        menu.addAction(tr("Dupliquer"), this, [this, scene, itemId] { m_model->duplicateItem(scene, itemId); });
        if (src && src->hasAudio())
            menu.addAction(tr("Propriétés audio avancées…"), this, [this] {
                AdvancedAudioDialog dlg(m_model, this);
                dlg.exec();
                m_mixerPanel->rebuild();
            });
        menu.addSeparator();
        menu.addAction(icons::icon(QStringLiteral("trash"), theme::danger), tr("Supprimer"), this, &StudioPage::removeSelected);
    }
    menu.exec(globalPos);
}

void StudioPage::openProperties(const QString &sourceId)
{
    SourcePropertiesDialog dlg(m_model, sourceId, this);
    dlg.exec();
    refreshSources();
}

void StudioPage::openFilters(const QString &sourceId)
{
    FiltersDialog dlg(m_model, sourceId, this);
    dlg.exec();
}

void StudioPage::openTransform(const QString &itemId)
{
    TransformDialog dlg(m_model, m_model->editingScene(), itemId, this);
    dlg.exec();
}

void StudioPage::removeSelected()
{
    const QString scene = m_model->editingScene();
    const SceneItem *it = m_model->item(scene, m_model->selectedItem());
    if (!it)
        return;
    auto src = m_model->source(it->sourceId);
    if (askYesNo(this, tr("Supprimer la source"),
                              tr("Supprimer « %1 » de la scène ?").arg(src ? src->name() : QString()))
        != QMessageBox::Yes)
        return;
    m_model->removeItem(scene, it->id);
}

// ---------------------------------------------------------------------------
// Paramètres et sorties
// ---------------------------------------------------------------------------
void StudioPage::openSettings(const QString &page)
{
    const bool active = m_outputs->isActive(OutputManager::Stream) || m_outputs->isActive(OutputManager::Record)
                        || m_outputs->isActive(OutputManager::Replay);
    StudioSettingsDialog dlg(m_settings, active, this);
    if (!page.isEmpty())
        dlg.showPage(page);
    if (dlg.exec() == QDialog::Accepted)
        applySettings(dlg.settings());
}

void StudioPage::toggleStream()
{
    ensureStarted();
    if (m_outputs->isReconnecting() && !m_outputs->isActive(OutputManager::Stream)) {
        m_outputs->stopStream();
        return;
    }
    if (m_outputs->isActive(OutputManager::Stream)) {
        if (m_settings.general.confirmStopStream
            && askYesNo(this, tr("Arrêter la diffusion"), tr("Arrêter la diffusion en direct ?"))
                   != QMessageBox::Yes)
            return;
        m_outputs->stopStream();
        if (m_settings.general.recordWhenStreaming && !m_settings.general.keepRecordingWhenStreamStops)
            m_outputs->stopRecord();
        return;
    }
    const QList<StreamDestination> dests = m_settings.stream.activeDestinations();
    QString problem = dests.isEmpty() ? tr("Aucune plateforme de diffusion n'est activée.") : QString();
    for (const StreamDestination &d : dests)
        if (problem.isEmpty())
            problem = checkDestination(d);
    if (!problem.isEmpty()) {
        if (askYesNo(this, tr("Diffusion à configurer"), tr("%1\nOuvrir les paramètres de diffusion ?").arg(problem))
            == QMessageBox::Yes)
            openSettings(QStringLiteral("stream"));
        return;
    }
    QStringList names;
    for (const StreamDestination &d : dests)
        names << d.displayName();
    if (m_settings.general.confirmStartStream
        && askYesNo(this, tr("Démarrer la diffusion"),
                    dests.size() > 1 ? tr("Passer en direct simultanément sur %n plateformes : %1 ?", nullptr,
                                          int(dests.size()))
                                           .arg(names.join(QStringLiteral(", ")))
                                     : tr("Passer en direct sur %1 ?").arg(names.value(0)))
               != QMessageBox::Yes)
        return;
    QString err;
    if (!m_outputs->startStream(m_settings, &err)) {
        QMessageBox::warning(this, tr("Diffusion"), err);
        return;
    }
    if (m_settings.general.recordWhenStreaming && !m_outputs->isActive(OutputManager::Record))
        m_outputs->startRecord(m_settings, &err);
}

void StudioPage::toggleRecord()
{
    ensureStarted();
    if (m_outputs->isActive(OutputManager::Record)) {
        if (m_settings.general.confirmStopRecord
            && askYesNo(this, tr("Arrêter l'enregistrement"), tr("Arrêter l'enregistrement ?"))
                   != QMessageBox::Yes)
            return;
        m_outputs->stopRecord();
        return;
    }
    QString err;
    if (!m_outputs->startRecord(m_settings, &err))
        QMessageBox::warning(this, tr("Enregistrement"), err);
}

void StudioPage::toggleReplay()
{
    ensureStarted();
    if (m_outputs->isActive(OutputManager::Replay)) {
        m_outputs->stopReplay();
        return;
    }
    QString err;
    if (!m_outputs->startReplay(m_settings, &err))
        QMessageBox::warning(this, tr("Tampon de relecture"), err);
}

void StudioPage::takeScreenshot()
{
    if (m_lastProgram.isNull())
        return;
    const QString folder = m_settings.advanced.screenshotFolder.isEmpty() ? m_settings.record.folder
                                                                          : m_settings.advanced.screenshotFolder;
    QDir().mkpath(folder);
    const QString path = QDir(folder).filePath(
        tr("Capture %1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss"))));
    if (m_lastProgram.save(path)) {
        m_message->setText(tr("Capture enregistrée : %1").arg(QFileInfo(path).fileName()));
        m_message->setStyleSheet(QString());
    }
}

void StudioPage::openProjector(int screen, bool preview)
{
    auto *p = new Projector(preview ? tr("Projecteur — aperçu") : tr("Projecteur — programme"));
    p->setProperty("preview", preview);
    m_projectors.append(p);
    const auto screens = QGuiApplication::screens();
    if (screen >= 0 && screen < screens.size()) {
        p->setGeometry(screens.at(screen)->geometry());
        p->showFullScreen();
    } else {
        p->show();
    }
}

void StudioPage::installHotkeys()
{
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    const QHash<QString, std::function<void()>> actions{
        {"stream", [this] { toggleStream(); }},
        {"record", [this] { toggleRecord(); }},
        {"pause", [this] { m_outputs->setRecordPaused(!m_outputs->isRecordPaused()); }},
        {"transition", [this] { m_model->transitionPreviewToProgram(); }},
        {"studio", [this] { m_model->setStudioMode(!m_model->studioMode()); }},
        {"screenshot", [this] { takeScreenshot(); }},
        {"replay", [this] { m_outputs->saveReplay(); }},
        {"muteMic", [this] {
             if (auto s = m_model->source(QStringLiteral("global_mic1"))) {
                 AudioParams p = s->audio();
                 p.muted = !p.muted;
                 m_model->setSourceAudio(s->id(), p);
                 emit m_model->sourceChanged(s->id());
             }
         }},
        {"muteDesktop", [this] {
             if (auto s = m_model->source(QStringLiteral("global_desktop1"))) {
                 AudioParams p = s->audio();
                 p.muted = !p.muted;
                 m_model->setSourceAudio(s->id(), p);
                 emit m_model->sourceChanged(s->id());
             }
         }},
    };
    for (auto it = m_settings.hotkeys.cbegin(); it != m_settings.hotkeys.cend(); ++it) {
        const QKeySequence seq(it.value(), QKeySequence::PortableText);
        if (seq.isEmpty() || !actions.contains(it.key()))
            continue;
        auto *sc = new QShortcut(seq, this);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, actions.value(it.key()));
        m_shortcuts.append(sc);
    }
}

} // namespace mt::studio
