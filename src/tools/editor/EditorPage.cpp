#include "tools/editor/EditorPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/editor/ColorPanel.h"
#include "tools/editor/Effects.h"
#include "tools/editor/TextRenderer.h"
#include "tools/editor/ExportDialog.h"
#include "tools/editor/InspectorPanels.h"
#include "tools/editor/MediaPool.h"
#include "tools/editor/PreviewEngine.h"
#include "tools/editor/PreviewWidget.h"
#include "tools/editor/SubtitlePanel.h"
#include "tools/editor/Subtitles.h"
#include "tools/editor/ZoomPanel.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

constexpr int kMaxHistory = 100;
constexpr int kBinRole = Qt::UserRole + 1;

// Liste des médias : le glisser-déposer transporte les chemins (URL de fichiers).
class MediaList : public QListWidget
{
public:
    using QListWidget::QListWidget;

protected:
    QStringList mimeTypes() const override { return {QStringLiteral("text/uri-list")}; }
    QMimeData *mimeData(const QList<QListWidgetItem *> &items) const override
    {
        auto *data = new QMimeData;
        QList<QUrl> urls;
        for (const QListWidgetItem *it : items)
            urls << QUrl::fromLocalFile(it->data(kBinRole).toString());
        data->setUrls(urls);
        return data;
    }
};

QWidget *scrollable(QWidget *content)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    content->setObjectName(QStringLiteral("InspectorContent"));
    content->setContentsMargins(0, 0, 10, 0); // place pour la barre de défilement
    scroll->setWidget(content);
    scroll->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    return scroll;
}

QFrame *panel()
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("EditorPanel"));
    return f;
}

QToolButton *toolButton(const QString &icon, const QString &text, const QString &tip)
{
    auto *b = new QToolButton;
    b->setIcon(icons::icon(icon, theme::text));
    b->setIconSize(QSize(18, 18));
    b->setText(text);
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    return b;
}

QString autosavePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("editor/autosave.mtproj"));
}

QPixmap mediaIcon(const MediaEntry *e)
{
    QPixmap pm(QSize(128, 72));
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, 128, 72), 8, 8);
    p.setClipPath(clip);
    p.fillRect(QRect(0, 0, 128, 72), theme::surfaceRaised);
    if (e && !e->thumbnail.isNull()) {
        p.drawImage(QRect(0, 0, 128, 72), e->thumbnail);
    } else {
        const char *icon = !e ? "film" : (e->kind == MediaKind::Audio ? "music" : (e->kind == MediaKind::Image ? "image" : "film"));
        p.drawPixmap(QRect(48, 20, 32, 32), icons::pixmap(icon, e && e->kind == MediaKind::Audio ? QColor(0x2D, 0xD4, 0xBF) : theme::textMuted, 32));
    }
    if (e && e->kind != MediaKind::Image && e->info.duration > 0) {
        const QString d = fmt::duration(e->info.duration);
        QFont f = p.font();
        f.setPointSizeF(8);
        f.setBold(true);
        p.setFont(f);
        const int w = p.fontMetrics().horizontalAdvance(d) + 10;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 170));
        p.drawRoundedRect(QRectF(128 - w - 4, 72 - 20, w, 16), 5, 5);
        p.setPen(Qt::white);
        p.drawText(QRectF(128 - w - 4, 72 - 20, w, 16), Qt::AlignCenter, d);
    }
    if (e && e->failed) {
        p.fillRect(QRect(0, 0, 128, 72), QColor(248, 113, 113, 120));
        p.drawPixmap(QRect(52, 24, 24, 24), icons::pixmap("alert", Qt::white, 24));
    }
    return pm;
}

} // namespace

EditorPage::EditorPage(QWidget *parent)
    : ToolPage(parent), m_media(new MediaPool(this)), m_engine(new PreviewEngine(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    QSettings st;
    m_engine->setQuality(st.value("editor/previewQuality", 360).toInt());

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 14);
    root->setSpacing(12);

    QHBoxLayout *header = ui::pageHeader(QStringLiteral("clapperboard"), QColor(0xF4, 0x72, 0xB6), tr("Montage vidéo"),
                                         QString(), &m_subtitle);
    auto *newButton = ui::iconButton(QStringLiteral("file-plus"), tr("Nouveau projet (Ctrl+N)"));
    auto *openButton = ui::iconButton(QStringLiteral("folder"), tr("Ouvrir un projet (Ctrl+O)"));
    auto *saveButton = ui::iconButton(QStringLiteral("save"), tr("Enregistrer le projet (Ctrl+S)"));
    m_undoButton = ui::iconButton(QStringLiteral("undo"), tr("Annuler (Ctrl+Z)"));
    m_redoButton = ui::iconButton(QStringLiteral("redo"), tr("Rétablir (Ctrl+Y)"));
    m_exportButton = ui::button(tr("Exporter"), QStringLiteral("download"), true);
    m_exportButton->setToolTip(tr("Exporter la vidéo (Ctrl+E)"));
    for (QWidget *w : std::initializer_list<QWidget *>{newButton, openButton, saveButton})
        header->addWidget(w, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_undoButton, 0, Qt::AlignVCenter);
    header->addWidget(m_redoButton, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_exportButton, 0, Qt::AlignVCenter);
    root->addLayout(header);
    connect(newButton, &QPushButton::clicked, this, &EditorPage::newProject);
    connect(openButton, &QPushButton::clicked, this, &EditorPage::openProject);
    connect(saveButton, &QPushButton::clicked, this, [this] { saveProject(); });
    connect(m_undoButton, &QPushButton::clicked, this, &EditorPage::undo);
    connect(m_redoButton, &QPushButton::clicked, this, &EditorPage::redo);
    connect(m_exportButton, &QPushButton::clicked, this, &EditorPage::exportVideo);

    auto *top = new QSplitter(Qt::Horizontal);
    top->setChildrenCollapsible(false);
    top->setHandleWidth(10);
    top->addWidget(buildMediaPanel());
    top->addWidget(buildPreviewPanel());
    top->addWidget(buildInspector());
    top->setStretchFactor(0, 0);
    top->setStretchFactor(1, 1);
    top->setStretchFactor(2, 0);
    top->setSizes({250, 760, 330});

    auto *vertical = new QSplitter(Qt::Vertical);
    vertical->setChildrenCollapsible(false);
    vertical->setHandleWidth(10);
    vertical->addWidget(top);
    vertical->addWidget(buildTimelinePanel());
    vertical->setStretchFactor(0, 1);
    vertical->setStretchFactor(1, 0);
    root->addWidget(vertical, 1);

    // ----- Moteur d'aperçu -----
    connect(m_engine, &PreviewEngine::frameReady, this, [this](const QImage &frame) {
        m_preview->setFrame(frame);
        m_preview->setMessage(QString());
        if (!m_engine->isPlaying() && m_selection.type == Selection::Video && m_clipTabs->currentIndex() == 1)
            m_colorPanel->setSourceImage(m_engine->rawFrame(m_selection.id));
        if (!m_engine->isPlaying() && m_selection.type == Selection::Video && m_clipTabs->currentIndex() == 2)
            updateEffectThumbnails();
    });
    connect(m_engine, &PreviewEngine::positionChanged, this, [this](double t) {
        m_timeline->setPosition(t, m_engine->isPlaying());
        m_preview->setPosition(t);
        m_timecode->setText(QStringLiteral("%1 / %2").arg(fmt::duration(t), fmt::duration(m_project.videoDuration())));
        refreshZoomPlayhead();
    });
    connect(m_engine, &PreviewEngine::playingChanged, this, [this](bool playing) {
        m_playButton->setIcon(icons::icon(playing ? "pause" : "play", theme::text));
    });
    connect(m_engine, &PreviewEngine::problem, this, [](const QString &msg) {
        emit AppEvents::instance()->statusMessage(msg);
    });

    // ----- Médias -----
    connect(m_media, &MediaPool::entryAdded, this, [this](const QString &path) {
        auto *item = new QListWidgetItem(QFileInfo(path).fileName());
        item->setData(kBinRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        m_bin->addItem(item);
        refreshMediaItem(path);
        m_binHint->setVisible(m_bin->count() == 0);
    });
    connect(m_media, &MediaPool::entryChanged, this, [this](const QString &path) {
        refreshMediaItem(path);
        processPending();
        if (m_selection.type == Selection::Video)
            refreshInspector();
    });

    m_autosave.setSingleShot(true);
    m_autosave.setInterval(1500);
    connect(&m_autosave, &QTimer::timeout, this, &EditorPage::autosave);

    setupShortcuts();
    m_projectPath = st.value("editor/projectPath").toString();
    if (!restoreAutosave())
        refresh();
}

EditorPage::~EditorPage()
{
    if (m_autosave.isActive())
        autosave();
}

// ---------------------------------------------------------------------------
// Construction de l'interface
// ---------------------------------------------------------------------------

QWidget *EditorPage::buildMediaPanel()
{
    QFrame *f = panel();
    f->setMinimumWidth(190);
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(12, 12, 12, 12);
    v->setSpacing(8);
    auto *head = new QHBoxLayout;
    head->addWidget(ui::label(tr("Médias"), "SectionTitle"), 1);
    auto *library = ui::iconButton(QStringLiteral("film"), tr("Ajouter depuis le dépôt de vidéos"));
    auto *import = ui::iconButton(QStringLiteral("plus"), tr("Importer des vidéos, images ou sons"));
    head->addWidget(library);
    head->addWidget(import);
    v->addLayout(head);
    connect(import, &QPushButton::clicked, this, &EditorPage::importMedia);
    connect(library, &QPushButton::clicked, this, &EditorPage::importFromLibrary);

    m_bin = new MediaList;
    m_bin->setViewMode(QListView::IconMode);
    m_bin->setIconSize(QSize(128, 72));
    m_bin->setGridSize(QSize(140, 104));
    m_bin->setResizeMode(QListView::Adjust);
    m_bin->setMovement(QListView::Static);
    m_bin->setWordWrap(false);
    m_bin->setTextElideMode(Qt::ElideMiddle);
    m_bin->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_bin->setDragEnabled(true);
    m_bin->setDragDropMode(QAbstractItemView::DragOnly);
    m_bin->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_bin, 1);
    m_binHint = ui::label(tr("Importez des vidéos, des images ou de la musique, puis double-cliquez ou glissez-les "
                             "sur la timeline."),
                          "Muted");
    m_binHint->setWordWrap(true);
    v->addWidget(m_binHint);
    auto *importBig = ui::button(tr("Importer"), QStringLiteral("upload"));
    v->addWidget(importBig);
    connect(importBig, &QPushButton::clicked, this, &EditorPage::importMedia);

    connect(m_bin, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const QString path = item->data(kBinRole).toString();
        const MediaEntry *e = m_media->entry(path);
        const int track = e && e->kind == MediaKind::Audio ? TimelineWidget::AudioTrack : TimelineWidget::VideoTrack;
        insertMedia({path}, track, m_engine->position(), -1);
    });
    connect(m_bin, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_bin->itemAt(pos);
        if (!item)
            return;
        const QString path = item->data(kBinRole).toString();
        QMenu menu(this);
        menu.addAction(icons::icon("plus"), tr("Ajouter à la timeline"), this, [this, path] {
            const MediaEntry *e = m_media->entry(path);
            insertMedia({path}, e && e->kind == MediaKind::Audio ? TimelineWidget::AudioTrack : TimelineWidget::VideoTrack,
                        m_engine->position(), -1);
        });
        const MediaEntry *e = m_media->entry(path);
        if (e && e->kind == MediaKind::Video && e->info.hasAudio)
            menu.addAction(icons::icon("music"), tr("Ajouter seulement le son"), this,
                           [this, path] { insertMedia({path}, TimelineWidget::AudioTrack, m_engine->position(), -1); });
        menu.addSeparator();
        menu.addAction(icons::icon("trash", theme::danger), tr("Retirer des médias"), this, [this, item, path] {
            bool used = false;
            for (const VideoClip &c : m_project.video)
                used |= c.path == path;
            for (const AudioClip &a : m_project.audio)
                used |= a.path == path;
            if (used) {
                QMessageBox::information(this, tr("Média utilisé"),
                                         tr("Ce média est utilisé dans la timeline : retirez d'abord ses clips."));
                return;
            }
            m_media->remove(path);
            delete item;
            m_binHint->setVisible(m_bin->count() == 0);
            scheduleAutosave();
        });
        menu.exec(m_bin->viewport()->mapToGlobal(pos));
    });
    return f;
}

QWidget *EditorPage::buildPreviewPanel()
{
    QFrame *f = panel();
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(6);
    m_preview = new PreviewWidget;
    m_preview->setFocusPolicy(Qt::ClickFocus);
    v->addWidget(m_preview, 1);

    auto *bar = new QHBoxLayout;
    bar->setSpacing(4);
    m_timecode = ui::label(QStringLiteral("0:00 / 0:00"), "Timecode");
    bar->addWidget(m_timecode);
    bar->addStretch();
    auto *start = toolButton(QStringLiteral("skip-back"), {}, tr("Aller au début (Début)"));
    m_playButton = toolButton(QStringLiteral("play"), {}, tr("Lecture / pause (Espace)"));
    m_playButton->setIconSize(QSize(22, 22));
    auto *end = toolButton(QStringLiteral("skip-forward"), {}, tr("Aller à la fin (Fin)"));
    bar->addWidget(start);
    bar->addWidget(m_playButton);
    bar->addWidget(end);
    bar->addStretch();
    m_compareButton = toolButton(QStringLiteral("compare"), tr("Avant / après"),
                                 tr("Maintenez enfoncé pour voir l'image sans correction de couleur"));
    bar->addWidget(m_compareButton);
    v->addLayout(bar);

    connect(start, &QToolButton::clicked, this, [this] { m_engine->seek(0); });
    connect(end, &QToolButton::clicked, this, [this] { m_engine->seek(m_project.videoDuration()); });
    connect(m_playButton, &QToolButton::clicked, m_engine, &PreviewEngine::togglePlay);
    connect(m_compareButton, &QToolButton::pressed, this, [this] {
        m_engine->setCompareOriginal(true);
        m_preview->setBadge(tr("Original"));
    });
    connect(m_compareButton, &QToolButton::released, this, [this] {
        m_engine->setCompareOriginal(false);
        m_preview->setBadge(QString());
    });

    connect(m_preview, &PreviewWidget::textClicked, this, [this](const QString &id) {
        select({Selection::Text, id});
    });
    connect(m_preview, &PreviewWidget::textMoved, this, [this](const QString &id, const QPointF &pos) {
        const int i = m_project.indexOfText(id);
        if (i < 0)
            return;
        checkpoint(QStringLiteral("move:") + id);
        m_project.texts[i].position = pos;
        commit();
    });
    connect(m_preview, &PreviewWidget::pointPicked, this, [this](const QPointF &shown) {
        // Le point cliqué est dans l'image affichée (déjà zoomée) : on revient à l'image du clip.
        QPointF p = shown;
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i >= 0 && m_selection.type == Selection::Video) {
            const VideoClip &c = m_project.video.at(i);
            const double local = std::clamp(m_engine->position() - m_project.clipStart(i), 0.0, c.length());
            const QRectF r = zoom::sourceRect(zoom::evaluate(c.zoomKeys, local));
            p = QPointF(r.left() + shown.x() * r.width(), r.top() + shown.y() * r.height());
        }
        m_zoomPanel->setPoint(p);
        setZoomPicking(false);
        emit AppEvents::instance()->statusMessage(tr("Point visé choisi : appliquez un préréglage ou une image clé."));
    });
    connect(m_preview, &PreviewWidget::textEditRequested, this, [this](const QString &id) {
        select({Selection::Text, id});
        m_textPanel->focusEditor();
    });
    return f;
}

QWidget *EditorPage::buildInspector()
{
    QFrame *f = panel();
    f->setMinimumWidth(300);
    f->setMaximumWidth(420);
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(12, 10, 6, 10);
    m_inspector = new QStackedWidget;
    v->addWidget(m_inspector);

    m_projectPanel = new ProjectPanel;
    m_clipPanel = new ClipPanel;
    m_colorPanel = new ColorPanel;
    m_textPanel = new TextPanel;
    m_audioPanel = new AudioPanel;
    m_transitionPanel = new TransitionPanel;
    m_effectsPanel = new EffectsPanel;
    m_zoomPanel = new ZoomPanel;
    m_subtitlePanel = new SubtitlePanel;

    m_clipTabs = new QTabWidget;
    m_clipTabs->setDocumentMode(true);
    m_clipTabs->setUsesScrollButtons(false);
    m_clipTabs->setIconSize(QSize(14, 14));
    m_clipTabs->addTab(scrollable(m_clipPanel), icons::icon("sliders", theme::text), tr("Montage"));
    m_clipTabs->addTab(scrollable(m_colorPanel), icons::icon("palette", theme::text), tr("Couleur"));
    m_clipTabs->addTab(scrollable(m_effectsPanel), icons::icon("sparkles", theme::text), tr("Effets"));
    m_clipTabs->addTab(scrollable(m_zoomPanel), icons::icon("zoom-in", theme::text), tr("Zoom"));

    m_inspector->addWidget(scrollable(m_projectPanel));   // 0
    m_inspector->addWidget(m_clipTabs);                   // 1
    m_inspector->addWidget(scrollable(m_textPanel));      // 2
    m_inspector->addWidget(scrollable(m_audioPanel));     // 3
    m_inspector->addWidget(scrollable(m_transitionPanel)); // 4
    m_inspector->addWidget(scrollable(m_subtitlePanel));  // 5

    connect(m_clipTabs, &QTabWidget::currentChanged, this, [this](int i) {
        QSettings().setValue("editor/clipTab", i);
        if (i == 1 && m_selection.type == Selection::Video)
            m_colorPanel->setSourceImage(m_engine->rawFrame(m_selection.id));
        if (i == 2 && m_selection.type == Selection::Video)
            updateEffectThumbnails();
        if (i != 3)
            setZoomPicking(false);
    });
    m_clipTabs->setCurrentIndex(QSettings().value("editor/clipTab", 0).toInt());

    // Projet
    connect(m_projectPanel, &ProjectPanel::aspectChanged, this, [this](const QString &aspect) {
        checkpoint();
        m_project.aspect = aspect;
        commit();
    });
    connect(m_projectPanel, &ProjectPanel::fpsChanged, this, [this](double fps) {
        checkpoint();
        m_project.fps = fps;
        commit();
    });
    connect(m_projectPanel, &ProjectPanel::previewQualityChanged, this, [this](int q) {
        QSettings().setValue("editor/previewQuality", q);
        m_engine->setQuality(q);
        m_preview->setProject(&m_project, m_engine->frameSize());
    });

    // Clip vidéo
    connect(m_clipPanel, &ClipPanel::clipEdited, this, [this](const VideoClip &clip, const QString &key) {
        const int i = m_project.indexOfVideo(clip.id);
        if (i < 0)
            return;
        checkpoint(key + ':' + clip.id);
        m_project.video[i] = clip;
        commit();
    });
    connect(m_clipPanel, &ClipPanel::splitRequested, this, &EditorPage::splitAtPlayhead);
    connect(m_clipPanel, &ClipPanel::duplicateRequested, this, &EditorPage::duplicateSelection);
    connect(m_clipPanel, &ClipPanel::deleteRequested, this, &EditorPage::deleteSelection);
    auto transitionToAll = [this](const QString &type, double duration) {
        checkpoint();
        for (int i = 0; i + 1 < m_project.video.size(); ++i) {
            m_project.video[i].transition = type;
            m_project.video[i].transitionDuration = duration;
        }
        commit();
        emit AppEvents::instance()->statusMessage(tr("Transition appliquée à toutes les coupes."));
    };
    connect(m_clipPanel, &ClipPanel::transitionToAllRequested, this, transitionToAll);
    connect(m_transitionPanel, &TransitionPanel::transitionToAllRequested, this, transitionToAll);
    connect(m_transitionPanel, &TransitionPanel::transitionEdited, this, [this](const QString &type, double d) {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0)
            return;
        checkpoint(QStringLiteral("transition:") + m_selection.id);
        m_project.video[i].transition = type;
        m_project.video[i].transitionDuration = d;
        commit();
    });

    // Couleur
    connect(m_colorPanel, &ColorPanel::gradeChanged, this, [this](const ColorGrade &g, const QString &key) {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0 || m_selection.type != Selection::Video)
            return;
        checkpoint(QStringLiteral("color:") + key + ':' + m_selection.id);
        m_project.video[i].color = g;
        commit();
    });
    connect(m_colorPanel, &ColorPanel::applyToAllRequested, this, [this] {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0)
            return;
        checkpoint();
        const ColorGrade g = m_project.video[i].color;
        for (VideoClip &c : m_project.video)
            c.color = g;
        commit();
        emit AppEvents::instance()->statusMessage(tr("Couleur appliquée aux %n clips.", nullptr, int(m_project.video.size())));
    });

    // Effets
    connect(m_effectsPanel, &EffectsPanel::effectsEdited, this, [this](const QVector<ClipEffect> &fx, const QString &key) {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0 || m_selection.type != Selection::Video)
            return;
        checkpoint(QStringLiteral("effects:") + key + ':' + m_selection.id);
        m_project.video[i].effects = fx;
        commit();
    });
    connect(m_effectsPanel, &EffectsPanel::applyToAllRequested, this, [this] {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0)
            return;
        checkpoint();
        const QVector<ClipEffect> fx = m_project.video[i].effects;
        for (VideoClip &c : m_project.video)
            c.effects = fx;
        commit();
        emit AppEvents::instance()->statusMessage(tr("Effets appliqués aux %n clips.", nullptr, int(m_project.video.size())));
    });

    // Zoom
    connect(m_zoomPanel, &ZoomPanel::keysEdited, this, [this](const QVector<ZoomKey> &keys, const QString &key) {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0 || m_selection.type != Selection::Video)
            return;
        checkpoint(QStringLiteral("zoom:") + key + ':' + m_selection.id);
        m_project.video[i].zoomKeys = keys;
        commit();
    });
    connect(m_zoomPanel, &ZoomPanel::pickPointRequested, this, &EditorPage::setZoomPicking);
    connect(m_zoomPanel, &ZoomPanel::seekRequested, this, [this](double local) {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i < 0)
            return;
        m_engine->pause();
        m_engine->seek(m_project.clipStart(i) + std::min(local, m_project.video.at(i).length() - 0.01));
    });

    // Sous-titres
    connect(m_subtitlePanel, &SubtitlePanel::cueEdited, this, [this](const TextClip &cue, const QString &key) {
        const int i = m_project.indexOfSubtitle(cue.id);
        if (i < 0)
            return;
        checkpoint(QStringLiteral("subtitle:") + key + ':' + cue.id);
        m_project.subtitles[i].text = cue.text;
        m_project.subtitles[i].start = cue.start;
        m_project.subtitles[i].duration = cue.duration;
        commit();
    });
    connect(m_subtitlePanel, &SubtitlePanel::styleEdited, this, [this](const TextClip &style, const QString &key) {
        checkpoint(QStringLiteral("subtitleStyle:") + key);
        m_project.subtitleStyle = style;
        commit();
    });
    connect(m_subtitlePanel, &SubtitlePanel::navigateRequested, this, [this](const QString &id) {
        if (!id.isEmpty())
            select({Selection::Subtitle, id});
    });
    connect(m_subtitlePanel, &SubtitlePanel::deleteRequested, this, &EditorPage::deleteSelection);
    connect(m_subtitlePanel, &SubtitlePanel::splitRequested, this, &EditorPage::splitAtPlayhead);
    connect(m_subtitlePanel, &SubtitlePanel::generateRequested, this, &EditorPage::generateSubtitles);
    connect(m_subtitlePanel, &SubtitlePanel::importRequested, this, &EditorPage::importSubtitles);
    connect(m_subtitlePanel, &SubtitlePanel::exportRequested, this, &EditorPage::exportSubtitles);
    connect(m_subtitlePanel, &SubtitlePanel::clearRequested, this, &EditorPage::clearSubtitles);

    // Texte
    connect(m_textPanel, &TextPanel::styleToAllRequested, this, [this](const TextClip &style) {
        if (m_project.texts.isEmpty())
            return;
        checkpoint();
        for (TextClip &t : m_project.texts)
            text::applyStyle(t, style);
        commit();
        emit AppEvents::instance()->statusMessage(tr("Style appliqué aux %n textes.", nullptr, int(m_project.texts.size())));
    });
    connect(m_textPanel, &TextPanel::textEdited, this, [this](const TextClip &t, const QString &key) {
        const int i = m_project.indexOfText(t.id);
        if (i < 0)
            return;
        checkpoint(key + ':' + t.id);
        m_project.texts[i] = t;
        commit();
    });
    connect(m_textPanel, &TextPanel::deleteRequested, this, &EditorPage::deleteSelection);
    connect(m_textPanel, &TextPanel::duplicateRequested, this, &EditorPage::duplicateSelection);

    // Audio
    connect(m_audioPanel, &AudioPanel::audioEdited, this, [this](const AudioClip &a, const QString &key) {
        const int i = m_project.indexOfAudio(a.id);
        if (i < 0)
            return;
        checkpoint(key + ':' + a.id);
        m_project.audio[i] = a;
        commit();
    });
    connect(m_audioPanel, &AudioPanel::deleteRequested, this, &EditorPage::deleteSelection);
    connect(m_audioPanel, &AudioPanel::splitRequested, this, &EditorPage::splitAtPlayhead);
    return f;
}

QWidget *EditorPage::buildTimelinePanel()
{
    QFrame *f = panel();
    auto *v = new QVBoxLayout(f);
    v->setContentsMargins(8, 6, 8, 6);
    v->setSpacing(4);
    auto *bar = new QHBoxLayout;
    bar->setSpacing(2);
    m_splitButton = toolButton(QStringLiteral("scissors"), tr("Diviser"), tr("Couper à la tête de lecture (S)"));
    m_deleteButton = toolButton(QStringLiteral("trash"), {}, tr("Supprimer la sélection (Suppr)"));
    m_duplicateButton = toolButton(QStringLiteral("copy"), {}, tr("Dupliquer la sélection (Ctrl+D)"));
    auto *text = toolButton(QStringLiteral("type"), tr("Texte"), tr("Ajouter un texte à la tête de lecture (T)"));
    auto *music = toolButton(QStringLiteral("music"), tr("Musique"), tr("Ajouter une musique ou un son"));
    auto *subs = toolButton(QStringLiteral("captions"), tr("Sous-titres auto"),
                            tr("Sous-titrer automatiquement la vidéo d'après le son (reconnaissance vocale)"));
    auto *zoomOut = toolButton(QStringLiteral("zoom-out"), {}, tr("Dézoomer (Ctrl+molette)"));
    auto *zoomIn = toolButton(QStringLiteral("zoom-in"), {}, tr("Zoomer (Ctrl+molette)"));
    auto *fit = toolButton(QStringLiteral("compare"), tr("Tout voir"), tr("Ajuster la timeline à la fenêtre"));
    bar->addWidget(m_splitButton);
    bar->addWidget(m_deleteButton);
    bar->addWidget(m_duplicateButton);
    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::VLine);
    sep->setStyleSheet(QStringLiteral("color: %1;").arg(theme::border.name()));
    bar->addSpacing(6);
    bar->addWidget(sep);
    bar->addSpacing(6);
    bar->addWidget(text);
    bar->addWidget(music);
    bar->addWidget(subs);
    bar->addStretch();
    bar->addWidget(zoomOut);
    bar->addWidget(zoomIn);
    bar->addWidget(fit);
    v->addLayout(bar);

    m_timeline = new TimelineWidget(m_media);
    v->addWidget(m_timeline, 1);

    connect(m_splitButton, &QToolButton::clicked, this, &EditorPage::splitAtPlayhead);
    connect(m_deleteButton, &QToolButton::clicked, this, &EditorPage::deleteSelection);
    connect(m_duplicateButton, &QToolButton::clicked, this, &EditorPage::duplicateSelection);
    connect(text, &QToolButton::clicked, this, &EditorPage::addText);
    connect(music, &QToolButton::clicked, this, &EditorPage::addMusic);
    connect(subs, &QToolButton::clicked, this, &EditorPage::generateSubtitles);
    connect(zoomOut, &QToolButton::clicked, m_timeline, &TimelineWidget::zoomOut);
    connect(zoomIn, &QToolButton::clicked, m_timeline, &TimelineWidget::zoomIn);
    connect(fit, &QToolButton::clicked, m_timeline, &TimelineWidget::zoomToFit);

    connect(m_timeline, &TimelineWidget::seekRequested, m_engine, &PreviewEngine::seek);
    connect(m_timeline, &TimelineWidget::selectionChanged, this, [this](const Selection &s) { select(s); });
    connect(m_timeline, &TimelineWidget::videoMoved, this, [this](const QString &id, int index) {
        const int i = m_project.indexOfVideo(id);
        if (i < 0)
            return;
        checkpoint();
        const VideoClip c = m_project.video.takeAt(i);
        m_project.video.insert(std::clamp(index, 0, int(m_project.video.size())), c);
        commit();
    });
    connect(m_timeline, &TimelineWidget::videoTrimmed, this, [this](const QString &id, double in, double out) {
        const int i = m_project.indexOfVideo(id);
        if (i < 0)
            return;
        checkpoint();
        m_project.video[i].in = in;
        m_project.video[i].out = out;
        commit();
    });
    connect(m_timeline, &TimelineWidget::textTimingChanged, this, [this](const QString &id, double start, double d) {
        const int i = m_project.indexOfText(id);
        if (i < 0)
            return;
        checkpoint();
        m_project.texts[i].start = start;
        m_project.texts[i].duration = d;
        commit();
    });
    connect(m_timeline, &TimelineWidget::subtitleTimingChanged, this, [this](const QString &id, double start, double d) {
        const int i = m_project.indexOfSubtitle(id);
        if (i < 0)
            return;
        checkpoint();
        m_project.subtitles[i].start = start;
        m_project.subtitles[i].duration = d;
        commit();
    });
    connect(m_timeline, &TimelineWidget::audioTimingChanged, this,
            [this](const QString &id, double start, double in, double out) {
                const int i = m_project.indexOfAudio(id);
                if (i < 0)
                    return;
                checkpoint();
                m_project.audio[i].start = start;
                m_project.audio[i].in = in;
                m_project.audio[i].out = out;
                commit();
            });
    connect(m_timeline, &TimelineWidget::filesDropped, this,
            [this](const QStringList &paths, int track, double time, int index) {
                insertMedia(MediaPool::collect(paths), track, time, index);
            });
    connect(m_timeline, &TimelineWidget::contextMenuRequested, this, &EditorPage::showContextMenu);
    return f;
}

void EditorPage::setupShortcuts()
{
    auto add = [this](const QKeySequence &key, auto slot) {
        auto *s = new QShortcut(key, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, slot);
    };
    add(QKeySequence(Qt::Key_Space), [this] { m_engine->togglePlay(); });
    add(QKeySequence(Qt::Key_S), [this] { splitAtPlayhead(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_B), [this] { splitAtPlayhead(); });
    add(QKeySequence(Qt::Key_T), [this] { addText(); });
    add(QKeySequence(Qt::Key_Delete), [this] { deleteSelection(); });
    add(QKeySequence(Qt::Key_Backspace), [this] { deleteSelection(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_D), [this] { duplicateSelection(); });
    add(QKeySequence::Undo, [this] { undo(); });
    add(QKeySequence::Redo, [this] { redo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { redo(); });
    add(QKeySequence(Qt::Key_Left), [this] { stepFrames(-1); });
    add(QKeySequence(Qt::Key_Right), [this] { stepFrames(1); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_Left), [this] { stepFrames(-10); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_Right), [this] { stepFrames(10); });
    add(QKeySequence(Qt::Key_Home), [this] { m_engine->seek(0); });
    add(QKeySequence(Qt::Key_End), [this] { m_engine->seek(m_project.videoDuration()); });
    add(QKeySequence::Save, [this] { saveProject(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { saveProject(true); });
    add(QKeySequence::Open, [this] { openProject(); });
    add(QKeySequence::New, [this] { newProject(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_E), [this] { exportVideo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_I), [this] { importMedia(); });
    add(QKeySequence(Qt::Key_Escape), [this] { select({}); });
}

// ---------------------------------------------------------------------------
// Historique et rafraîchissement
// ---------------------------------------------------------------------------

void EditorPage::checkpoint(const QString &key)
{
    const bool coalesce = !key.isEmpty() && key == m_lastKey && m_lastEdit.isValid() && m_lastEdit.elapsed() < 1500;
    m_lastKey = key;
    m_lastEdit.start();
    if (coalesce)
        return;
    m_undo.append(m_project);
    if (m_undo.size() > kMaxHistory)
        m_undo.removeFirst();
    m_redo.clear();
}

void EditorPage::commit()
{
    m_project.sanitize();
    m_modified = true;
    refresh();
    scheduleAutosave();
}

void EditorPage::undo()
{
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_project);
    m_project = m_undo.takeLast();
    m_lastKey.clear();
    m_modified = true;
    refresh();
    scheduleAutosave();
}

void EditorPage::redo()
{
    if (m_redo.isEmpty())
        return;
    m_undo.append(m_project);
    m_project = m_redo.takeLast();
    m_lastKey.clear();
    m_modified = true;
    refresh();
    scheduleAutosave();
}

void EditorPage::refresh()
{
    // La sélection peut avoir disparu (suppression, annulation).
    const bool exists = (m_selection.type == Selection::Video || m_selection.type == Selection::Transition)
                            ? m_project.indexOfVideo(m_selection.id) >= 0
                            : m_selection.type == Selection::Text ? m_project.indexOfText(m_selection.id) >= 0
                            : m_selection.type == Selection::Audio ? m_project.indexOfAudio(m_selection.id) >= 0
                            : m_selection.type == Selection::Subtitle ? m_project.indexOfSubtitle(m_selection.id) >= 0
                                                                      : true;
    if (!exists)
        m_selection = {};
    m_engine->setProject(m_project);
    m_timeline->setProject(&m_project);
    m_timeline->setSelection(m_selection);
    m_preview->setProject(&m_project, m_engine->frameSize());
    m_preview->setSelectedText(m_selection.type == Selection::Text ? m_selection.id : QString());
    if (m_project.video.isEmpty())
        m_preview->setMessage(ffmpeg::isAvailable()
                                  ? tr("Importez des médias à gauche, puis ajoutez-les à la timeline.")
                                  : tr("FFmpeg est introuvable : indiquez son dossier dans les Paramètres."));
    m_timecode->setText(QStringLiteral("%1 / %2").arg(fmt::duration(m_engine->position()), fmt::duration(m_project.videoDuration())));
    m_undoButton->setEnabled(!m_undo.isEmpty());
    m_redoButton->setEnabled(!m_redo.isEmpty());
    m_exportButton->setEnabled(!m_project.video.isEmpty());
    const bool hasSel = !m_selection.isNone() && m_selection.type != Selection::Transition;
    m_deleteButton->setEnabled(hasSel);
    m_duplicateButton->setEnabled(hasSel);
    m_splitButton->setEnabled(!m_project.video.isEmpty() || !m_project.texts.isEmpty() || !m_project.audio.isEmpty());
    if (m_selection.type != Selection::Video)
        setZoomPicking(false);
    refreshInspector();
    refreshTitle();
}

void EditorPage::updateEffectThumbnails()
{
    if (m_selection.type != Selection::Video)
        return;
    const QImage raw = m_engine->rawFrame(m_selection.id);
    if (raw.isNull() || raw.cacheKey() == m_effectThumbKey)
        return;
    m_effectThumbKey = raw.cacheKey();
    QImage img = raw.convertToFormat(QImage::Format_RGBX8888);
    const int i = m_project.indexOfVideo(m_selection.id);
    if (i >= 0)
        PreviewEngine::applyGrade(img, m_project.video.at(i).color);
    m_effectsPanel->setSourceImage(img);
}

void EditorPage::refreshInspector()
{
    switch (m_selection.type) {
    case Selection::Video: {
        const int i = m_project.indexOfVideo(m_selection.id);
        const VideoClip &c = m_project.video.at(i);
        m_clipPanel->setClip(c, m_media->entry(c.path), i == m_project.video.size() - 1);
        m_colorPanel->setGrade(c.color);
        m_effectsPanel->setClip(c);
        m_zoomPanel->setClip(c.id, c.zoomKeys, c.length());
        refreshZoomPlayhead();
        m_inspector->setCurrentIndex(1);
        break;
    }
    case Selection::Subtitle:
        m_subtitlePanel->setProject(m_project, m_selection.id);
        m_inspector->setCurrentIndex(5);
        break;
    case Selection::Text:
        m_textPanel->setText(m_project.texts.at(m_project.indexOfText(m_selection.id)));
        m_inspector->setCurrentIndex(2);
        break;
    case Selection::Audio:
        m_audioPanel->setAudio(m_project.audio.at(m_project.indexOfAudio(m_selection.id)));
        m_inspector->setCurrentIndex(3);
        break;
    case Selection::Transition: {
        const int i = m_project.indexOfVideo(m_selection.id);
        m_transitionPanel->setClip(m_project.video.at(i), m_project.transitionAfter(i));
        m_inspector->setCurrentIndex(4);
        break;
    }
    case Selection::None:
        m_projectPanel->setProject(m_project, m_engine->quality());
        m_inspector->setCurrentIndex(0);
        break;
    }
}

void EditorPage::refreshTitle()
{
    const QString name = m_projectPath.isEmpty() ? tr("Projet sans titre") : QFileInfo(m_projectPath).completeBaseName();
    m_subtitle->setText(tr("%1%2 · %3 · %4 i/s · durée %5")
                            .arg(name, m_modified && !m_projectPath.isEmpty() ? tr(" (modifié)") : QString(),
                                 m_project.aspect, fmt::rate(m_project.fps), fmt::duration(m_project.videoDuration())));
}

void EditorPage::select(const Selection &s)
{
    m_selection = s;
    refresh();
    // Sélectionner un clip déplace la tête de lecture dessus s'il n'est pas visible.
    if (s.type == Selection::Video && !m_engine->isPlaying()) {
        const int i = m_project.indexOfVideo(s.id);
        const double t = m_engine->position();
        if (i >= 0 && (t < m_project.clipStart(i) || t >= m_project.clipEnd(i)))
            m_engine->seek(m_project.clipStart(i) + 0.01);
    } else if (s.type == Selection::Subtitle && !m_engine->isPlaying()) {
        const int i = m_project.indexOfSubtitle(s.id);
        const double t = m_engine->position();
        if (i >= 0 && (t < m_project.subtitles[i].start || t >= m_project.subtitles[i].end()))
            m_engine->seek(m_project.subtitles[i].start + std::min(0.05, m_project.subtitles[i].duration / 2));
    } else if (s.type == Selection::Text && !m_engine->isPlaying()) {
        const int i = m_project.indexOfText(s.id);
        const double t = m_engine->position();
        if (i >= 0 && (t < m_project.texts[i].start || t >= m_project.texts[i].end()))
            m_engine->seek(std::min(m_project.texts[i].start + 0.5, m_project.texts[i].end() - 0.05));
    }
}

void EditorPage::scheduleAutosave()
{
    m_autosave.start();
}

QJsonObject EditorPage::projectFileJson() const
{
    QJsonObject o = m_project.toJson();
    QJsonArray media;
    for (const QString &p : m_media->paths())
        media.append(p);
    o.insert("media", media);
    return o;
}

void EditorPage::autosave()
{
    m_autosave.stop();
    const QString path = autosavePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(projectFileJson()).toJson(QJsonDocument::Compact));
    f.commit();
    QSettings st;
    st.setValue("editor/projectPath", m_projectPath);
    st.setValue("editor/modified", m_modified);
}

bool EditorPage::restoreAutosave()
{
    QFile f(autosavePath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QString error;
    const EditProject p = EditProject::fromJson(o, &error);
    if (!error.isEmpty())
        return false;
    QStringList media;
    for (const QJsonValue &v : o.value("media").toArray())
        media << v.toString();
    addMediaToBin(media);
    loadProject(p, m_projectPath);
    m_modified = QSettings().value("editor/modified", false).toBool();
    refreshTitle();
    return true;
}

// ---------------------------------------------------------------------------
// Médias
// ---------------------------------------------------------------------------

void EditorPage::refreshMediaItem(const QString &path)
{
    const MediaEntry *e = m_media->entry(path);
    for (int i = 0; i < m_bin->count(); ++i) {
        QListWidgetItem *item = m_bin->item(i);
        if (item->data(kBinRole).toString() != path)
            continue;
        item->setIcon(QIcon(mediaIcon(e)));
        if (e && e->failed)
            item->setToolTip(QDir::toNativeSeparators(path) + QStringLiteral("\n") + e->error);
    }
}

void EditorPage::addMediaToBin(const QStringList &paths)
{
    QStringList existing;
    for (const QString &p : paths)
        if (!p.isEmpty())
            existing << p;
    m_media->add(existing);
    m_binHint->setVisible(m_bin->count() == 0);
}

void EditorPage::importMedia()
{
    QSettings st;
    const QString filter = tr("Médias (%1);;Tous les fichiers (*)")
                               .arg(QStringLiteral("*.") + MediaPool::supportedExtensions().join(QStringLiteral(" *.")));
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Importer des médias"),
                                                            st.value("editor/importDir").toString(), filter);
    if (files.isEmpty())
        return;
    st.setValue("editor/importDir", QFileInfo(files.first()).absolutePath());
    addMediaToBin(files);
    scheduleAutosave();
}

void EditorPage::importFromLibrary()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QFile f(QDir(dir).filePath(QStringLiteral("library.json")));
    QJsonArray videos;
    if (f.open(QIODevice::ReadOnly))
        videos = QJsonDocument::fromJson(f.readAll()).object().value("videos").toArray();

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Ajouter depuis le dépôt de vidéos"));
    dlg.resize(640, 480);
    auto *v = new QVBoxLayout(&dlg);
    v->addWidget(ui::label(tr("Choisissez les vidéos à monter (Ctrl ou Maj pour en sélectionner plusieurs)."), "Muted"));
    auto *list = new QListWidget;
    list->setViewMode(QListView::IconMode);
    list->setIconSize(QSize(160, 90));
    list->setGridSize(QSize(176, 128));
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setTextElideMode(Qt::ElideMiddle);
    for (const QJsonValue &val : videos) {
        const QJsonObject o = val.toObject();
        const QString path = o.value("path").toString();
        if (path.isEmpty() || !QFileInfo::exists(path))
            continue;
        QString title = o.value("title").toString();
        if (title.isEmpty())
            title = QFileInfo(path).completeBaseName();
        auto *item = new QListWidgetItem(title);
        item->setData(kBinRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        QPixmap thumb(QDir(dir).filePath(QStringLiteral("thumbnails/%1.jpg").arg(o.value("id").toString())));
        if (thumb.isNull()) {
            thumb = QPixmap(160, 90);
            thumb.fill(theme::surfaceRaised);
        }
        item->setIcon(QIcon(thumb.scaled(160, 90, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)));
        list->addItem(item);
    }
    if (list->count() == 0) {
        QMessageBox::information(this, tr("Dépôt vide"),
                                 tr("Le dépôt de vidéos est vide. Ajoutez-y des vidéos depuis l'outil « Dépôt de vidéos »."));
        return;
    }
    v->addWidget(list, 1);
    auto *buttons = new QDialogButtonBox;
    auto *toBin = buttons->addButton(tr("Ajouter aux médias"), QDialogButtonBox::AcceptRole);
    auto *toTimeline = buttons->addButton(tr("Ajouter à la timeline"), QDialogButtonBox::AcceptRole);
    toTimeline->setProperty("primary", true);
    buttons->addButton(QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    bool timeline = false;
    connect(toBin, &QPushButton::clicked, &dlg, &QDialog::accept);
    connect(toTimeline, &QPushButton::clicked, &dlg, [&] {
        timeline = true;
        dlg.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dlg, [&] {
        timeline = true;
        dlg.accept();
    });
    if (dlg.exec() != QDialog::Accepted)
        return;
    QStringList paths;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->isSelected())
            paths << list->item(i)->data(kBinRole).toString();
    if (paths.isEmpty())
        return;
    if (timeline)
        insertMedia(paths, TimelineWidget::VideoTrack, m_engine->position(), -1);
    else
        addMediaToBin(paths);
    scheduleAutosave();
}

void EditorPage::insertMedia(const QStringList &paths, int track, double time, int index)
{
    if (paths.isEmpty())
        return;
    addMediaToBin(paths);
    int offset = 0;
    for (const QString &p : paths) {
        const QString path = QFileInfo(p).absoluteFilePath();
        if (!m_media->contains(path))
            continue;
        m_pending.append({path, track, time, index < 0 ? -1 : index + offset});
        ++offset;
    }
    processPending();
}

void EditorPage::processPending()
{
    if (m_pending.isEmpty())
        return;
    bool changed = false;
    bool wasEmpty = m_project.video.isEmpty();
    Selection last;
    // Dans l'ordre : on attend que le premier média soit analysé avant de placer les suivants.
    while (!m_pending.isEmpty()) {
        const PendingInsert req = m_pending.first();
        const MediaEntry *e = m_media->entry(req.path);
        if (!e) {
            m_pending.removeFirst();
            continue;
        }
        if (!e->probed)
            break;
        m_pending.removeFirst();
        if (e->failed) {
            emit AppEvents::instance()->statusMessage(
                tr("%1 : %2").arg(QFileInfo(req.path).fileName(), e->error));
            continue;
        }
        if (!changed) {
            checkpoint();
            changed = true;
        }
        const bool toAudio = e->kind == MediaKind::Audio || req.track == TimelineWidget::AudioTrack;
        if (toAudio) {
            if (!e->info.hasAudio)
                continue;
            AudioClip a;
            a.id = EditProject::newId();
            a.path = req.path;
            a.sourceDuration = e->info.duration;
            a.start = req.time;
            a.out = e->info.duration;
            // Plusieurs fichiers déposés ensemble : les uns après les autres.
            for (const AudioClip &o : m_project.audio)
                if (o.path != req.path && o.start <= a.start && o.end() > a.start && o.start == req.time)
                    a.start = o.end();
            m_project.audio.append(a);
            last = {Selection::Audio, a.id};
        } else {
            VideoClip c;
            c.id = EditProject::newId();
            c.path = req.path;
            c.kind = e->kind;
            c.sourceDuration = e->kind == MediaKind::Image ? 0 : e->info.duration;
            c.hasAudio = e->kind == MediaKind::Video && e->info.hasAudio;
            c.in = 0;
            c.out = e->kind == MediaKind::Image ? 4.0 : e->info.duration;
            const int at = req.index < 0 || req.index > m_project.video.size() ? int(m_project.video.size()) : req.index;
            m_project.video.insert(at, c);
            last = {Selection::Video, c.id};
        }
    }
    if (changed) {
        commit();
        if (!last.isNone())
            select(last);
        if (wasEmpty && !m_project.video.isEmpty())
            QTimer::singleShot(0, m_timeline, &TimelineWidget::zoomToFit);
    }
}

void EditorPage::openFiles(const QStringList &files)
{
    insertMedia(MediaPool::collect(files), TimelineWidget::VideoTrack, m_engine->position(), -1);
}

void EditorPage::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void EditorPage::dropEvent(QDropEvent *e)
{
    QStringList paths;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    const QStringList files = MediaPool::collect(paths);
    if (files.isEmpty())
        return;
    // Un fichier de projet ouvre le projet ; sinon les médias rejoignent la liste.
    addMediaToBin(files);
    scheduleAutosave();
    e->acceptProposedAction();
}

void EditorPage::showEvent(QShowEvent *e)
{
    ToolPage::showEvent(e);
    refresh();
}

void EditorPage::hideEvent(QHideEvent *e)
{
    m_engine->pause();
    ToolPage::hideEvent(e);
}

// ---------------------------------------------------------------------------
// Opérations de montage
// ---------------------------------------------------------------------------

void EditorPage::addText()
{
    checkpoint();
    TextClip t;
    t.id = EditProject::newId();
    t.text = tr("Votre texte");
    t.start = m_engine->position();
    t.duration = 3;
    // Placé sous les autres textes visibles au même moment.
    int stacked = 0;
    for (const TextClip &o : m_project.texts)
        if (o.start < t.end() && o.end() > t.start)
            ++stacked;
    t.position = QPointF(0.5, std::clamp(0.84 - stacked * 0.14, 0.1, 0.9));
    m_project.texts.append(t);
    commit();
    select({Selection::Text, t.id});
    m_textPanel->focusEditor();
}

void EditorPage::addMusic()
{
    QSettings st;
    const QString filter = tr("Sons (%1);;Vidéos (dont le son sera utilisé) (%2)")
                               .arg(QStringLiteral("*.") + audioExtensions().join(QStringLiteral(" *.")),
                                    QStringLiteral("*.mp4 *.mov *.mkv *.webm"));
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Ajouter une musique ou un son"),
                                                            st.value("editor/musicDir").toString(), filter);
    if (files.isEmpty())
        return;
    st.setValue("editor/musicDir", QFileInfo(files.first()).absolutePath());
    insertMedia(files, TimelineWidget::AudioTrack, m_engine->position(), -1);
}

void EditorPage::splitAtPlayhead()
{
    const double t = m_engine->position();
    EditProject next = m_project;
    QString newId;
    Selection::Type type = Selection::Video;
    if (m_selection.type == Selection::Text) {
        newId = next.splitText(m_selection.id, t);
        type = Selection::Text;
    } else if (m_selection.type == Selection::Audio) {
        newId = next.splitAudio(m_selection.id, t);
        type = Selection::Audio;
    } else if (m_selection.type == Selection::Subtitle) {
        newId = next.splitSubtitle(m_selection.id, t);
        type = Selection::Subtitle;
    }
    if (newId.isEmpty()) {
        newId = next.splitVideo(t);
        type = Selection::Video;
    }
    if (newId.isEmpty()) {
        emit AppEvents::instance()->statusMessage(tr("Placez la tête de lecture à l'intérieur d'un clip pour le diviser."));
        return;
    }
    checkpoint();
    m_project = next;
    commit();
    select({type, newId});
}

void EditorPage::deleteSelection()
{
    if (m_selection.isNone())
        return;
    checkpoint();
    switch (m_selection.type) {
    case Selection::Video:
        m_project.video.removeAt(m_project.indexOfVideo(m_selection.id));
        break;
    case Selection::Text:
        m_project.texts.removeAt(m_project.indexOfText(m_selection.id));
        break;
    case Selection::Audio:
        m_project.audio.removeAt(m_project.indexOfAudio(m_selection.id));
        break;
    case Selection::Subtitle: {
        // Après suppression, on passe à la réplique suivante pour enchaîner les corrections.
        const int i = m_project.indexOfSubtitle(m_selection.id);
        m_project.subtitles.removeAt(i);
        const Selection next = i < m_project.subtitles.size() ? Selection{Selection::Subtitle, m_project.subtitles.at(i).id}
                                                              : Selection{};
        m_selection = next;
        commit();
        return;
    }
    case Selection::Transition: {
        const int i = m_project.indexOfVideo(m_selection.id);
        if (i >= 0)
            m_project.video[i].transition.clear();
        break;
    }
    case Selection::None:
        break;
    }
    m_selection = {};
    commit();
}

void EditorPage::duplicateSelection()
{
    Selection created;
    switch (m_selection.type) {
    case Selection::Video: {
        const int i = m_project.indexOfVideo(m_selection.id);
        checkpoint();
        VideoClip c = m_project.video.at(i);
        c.id = EditProject::newId();
        m_project.video.insert(i + 1, c);
        created = {Selection::Video, c.id};
        break;
    }
    case Selection::Text: {
        checkpoint();
        TextClip t = m_project.texts.at(m_project.indexOfText(m_selection.id));
        t.id = EditProject::newId();
        t.start = t.end();
        m_project.texts.append(t);
        created = {Selection::Text, t.id};
        break;
    }
    case Selection::Subtitle: {
        checkpoint();
        TextClip t = m_project.subtitles.at(m_project.indexOfSubtitle(m_selection.id));
        t.id = EditProject::newId();
        t.start = t.end();
        m_project.subtitles.append(t);
        created = {Selection::Subtitle, t.id};
        break;
    }
    case Selection::Audio: {
        checkpoint();
        AudioClip a = m_project.audio.at(m_project.indexOfAudio(m_selection.id));
        a.id = EditProject::newId();
        a.start = a.end();
        m_project.audio.append(a);
        created = {Selection::Audio, a.id};
        break;
    }
    default:
        return;
    }
    commit();
    select(created);
}

void EditorPage::stepFrames(int frames)
{
    m_engine->pause();
    m_engine->seek(std::max(0.0, m_engine->position() + frames / m_project.fps));
}

void EditorPage::showContextMenu(const Selection &s, const QPoint &globalPos, double time)
{
    QMenu menu(this);
    if (s.type == Selection::Subtitle) {
        menu.addAction(icons::icon("scissors"), tr("Diviser à la tête de lecture"), this, &EditorPage::splitAtPlayhead);
        menu.addAction(icons::icon("download"), tr("Exporter les sous-titres (.srt)…"), this, &EditorPage::exportSubtitles);
        menu.addAction(icons::icon("captions"), tr("Générer à nouveau…"), this, &EditorPage::generateSubtitles);
        menu.addSeparator();
        menu.addAction(icons::icon("trash", theme::danger), tr("Supprimer ce sous-titre"), this, &EditorPage::deleteSelection);
        menu.addAction(icons::icon("trash", theme::danger), tr("Supprimer tous les sous-titres"), this,
                       &EditorPage::clearSubtitles);
    } else if (s.type == Selection::Video || s.type == Selection::Text || s.type == Selection::Audio) {
        menu.addAction(icons::icon("scissors"), tr("Diviser à la tête de lecture"), this, &EditorPage::splitAtPlayhead);
        menu.addAction(icons::icon("copy"), tr("Dupliquer"), this, &EditorPage::duplicateSelection);
        if (s.type == Selection::Video) {
            const int i = m_project.indexOfVideo(s.id);
            auto *color = menu.addAction(icons::icon("palette"), tr("Couleur…"));
            connect(color, &QAction::triggered, this, [this] { m_clipTabs->setCurrentIndex(1); });
            auto *fxAction = menu.addAction(icons::icon("sparkles"), tr("Effets…"));
            connect(fxAction, &QAction::triggered, this, [this] { m_clipTabs->setCurrentIndex(2); });
            QMenu *zm = menu.addMenu(icons::icon("zoom-in"), tr("Zoom"));
            for (const zoom::Preset &pr : zoom::presets()) {
                zm->addAction(pr.label, this, [this, id = s.id, preset = pr.id] {
                    const int idx = m_project.indexOfVideo(id);
                    if (idx < 0)
                        return;
                    checkpoint();
                    m_project.video[idx].zoomKeys = zoom::makePreset(
                        preset, m_project.video[idx].length(), QSettings().value("editor/zoomIntensity", 50).toInt(),
                        m_zoomPanel->point());
                    commit();
                });
            }
            zm->addSeparator();
            zm->addAction(tr("Réglages du zoom…"), this, [this] { m_clipTabs->setCurrentIndex(3); });
            if (!m_project.video[i].zoomKeys.isEmpty())
                zm->addAction(tr("Retirer le zoom"), this, [this, id = s.id] {
                    const int idx = m_project.indexOfVideo(id);
                    if (idx < 0)
                        return;
                    checkpoint();
                    m_project.video[idx].zoomKeys.clear();
                    commit();
                });
            if (i >= 0 && i + 1 < m_project.video.size()) {
                QMenu *tm = menu.addMenu(icons::icon("blend"), tr("Transition vers le suivant"));
                QHash<QString, QMenu *> sub;
                for (const TransitionKind &k : transitionKinds()) {
                    QMenu *target = tm;
                    if (!k.category.isEmpty()) {
                        if (!sub.contains(k.category))
                            sub.insert(k.category, tm->addMenu(k.category));
                        target = sub.value(k.category);
                    }
                    QAction *a = target->addAction(k.label);
                    a->setCheckable(true);
                    a->setChecked(m_project.video[i].transition == k.id);
                    connect(a, &QAction::triggered, this, [this, id = s.id, kind = k.id] {
                        const int idx = m_project.indexOfVideo(id);
                        if (idx < 0)
                            return;
                        checkpoint();
                        m_project.video[idx].transition = kind;
                        commit();
                    });
                }
            }
        }
        menu.addSeparator();
        menu.addAction(icons::icon("trash", theme::danger), tr("Supprimer"), this, &EditorPage::deleteSelection);
    } else if (s.type == Selection::Transition) {
        menu.addAction(icons::icon("x"), tr("Retirer la transition"), this, &EditorPage::deleteSelection);
    } else {
        menu.addAction(icons::icon("type"), tr("Ajouter un texte ici"), this, [this, time] {
            m_engine->seek(time);
            addText();
        });
        menu.addAction(icons::icon("music"), tr("Ajouter une musique…"), this, &EditorPage::addMusic);
        menu.addAction(icons::icon("captions"), tr("Sous-titres automatiques…"), this, &EditorPage::generateSubtitles);
        menu.addAction(icons::icon("upload"), tr("Importer des sous-titres (.srt)…"), this, &EditorPage::importSubtitles);
        menu.addAction(icons::icon("upload"), tr("Importer des médias…"), this, &EditorPage::importMedia);
    }
    menu.exec(globalPos);
}

// ---------------------------------------------------------------------------
// Zoom et sous-titres
// ---------------------------------------------------------------------------

void EditorPage::refreshZoomPlayhead()
{
    const int i = m_selection.type == Selection::Video ? m_project.indexOfVideo(m_selection.id) : -1;
    if (i < 0)
        return;
    const double local = m_engine->position() - m_project.clipStart(i);
    m_zoomPanel->setPlayhead(local >= -1e-6 && local <= m_project.video.at(i).length() + 1e-6 ? std::max(0.0, local) : -1);
}

void EditorPage::setZoomPicking(bool on)
{
    if (m_preview->pickMode() == on)
        return;
    m_preview->setPickMode(on);
    m_zoomPanel->setPicking(on);
    if (on)
        m_engine->pause();
}

void EditorPage::generateSubtitles()
{
    if (m_project.video.isEmpty()) {
        QMessageBox::information(this, tr("Sous-titres automatiques"),
                                 tr("Ajoutez d'abord des vidéos à la timeline : les sous-titres sont créés d'après leur son."));
        return;
    }
    m_engine->pause();
    SubtitleDialog dlg(m_project, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QVector<TextClip> cues = dlg.cues();
    if (cues.isEmpty())
        return;
    checkpoint();
    if (dlg.replaceExisting())
        m_project.subtitles.clear();
    m_project.subtitles += cues;
    m_project.tidySubtitles();
    commit();
    select({Selection::Subtitle, cues.first().id});
    emit AppEvents::instance()->statusMessage(
        tr("%n sous-titres créés : cliquez sur une réplique pour la corriger.", nullptr, int(cues.size())));
}

void EditorPage::importSubtitles()
{
    QSettings st;
    const QString file = QFileDialog::getOpenFileName(this, tr("Importer des sous-titres"),
                                                      st.value("editor/subtitleDir").toString(),
                                                      tr("Sous-titres (*.srt *.vtt);;Tous les fichiers (*)"));
    if (file.isEmpty())
        return;
    st.setValue("editor/subtitleDir", QFileInfo(file).absolutePath());
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Importer des sous-titres"), tr("Impossible de lire ce fichier."));
        return;
    }
    QString error;
    const QVector<TextClip> cues = subtitles::fromSrt(QString::fromUtf8(f.readAll()), &error);
    if (cues.isEmpty()) {
        QMessageBox::warning(this, tr("Importer des sous-titres"), error);
        return;
    }
    checkpoint();
    if (!m_project.subtitles.isEmpty()
        && QMessageBox::question(this, tr("Importer des sous-titres"),
                                 tr("Remplacer les sous-titres actuels par ceux du fichier ?"))
               == QMessageBox::Yes)
        m_project.subtitles.clear();
    m_project.subtitles += cues;
    m_project.tidySubtitles();
    commit();
    select({Selection::Subtitle, cues.first().id});
}

void EditorPage::exportSubtitles()
{
    if (m_project.subtitles.isEmpty())
        return;
    QSettings st;
    const QString base = m_projectPath.isEmpty() ? tr("sous-titres") : QFileInfo(m_projectPath).completeBaseName();
    const QString dir = st.value("editor/subtitleDir", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).toString();
    const QString file = QFileDialog::getSaveFileName(this, tr("Exporter les sous-titres"),
                                                      QDir(dir).filePath(base + QStringLiteral(".srt")),
                                                      tr("Sous-titres SubRip (*.srt)"));
    if (file.isEmpty())
        return;
    st.setValue("editor/subtitleDir", QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(subtitles::toSrt(m_project.subtitles).toUtf8()) < 0 || !f.commit()) {
        QMessageBox::warning(this, tr("Exporter les sous-titres"), tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(file)));
        return;
    }
    emit AppEvents::instance()->statusMessage(tr("Sous-titres enregistrés : %1").arg(QDir::toNativeSeparators(file)));
}

void EditorPage::clearSubtitles()
{
    if (m_project.subtitles.isEmpty())
        return;
    if (QMessageBox::question(this, tr("Sous-titres"),
                              tr("Supprimer les %n sous-titres ?", nullptr, int(m_project.subtitles.size())))
        != QMessageBox::Yes)
        return;
    checkpoint();
    m_project.subtitles.clear();
    m_selection = {};
    commit();
}

// ---------------------------------------------------------------------------
// Fichiers projet
// ---------------------------------------------------------------------------

void EditorPage::loadProject(const EditProject &project, const QString &path)
{
    m_engine->pause();
    m_project = project;
    m_projectPath = path;
    m_undo.clear();
    m_redo.clear();
    m_lastKey.clear();
    m_selection = {};
    m_modified = false;
    QStringList used;
    for (const VideoClip &c : m_project.video)
        used << c.path;
    for (const AudioClip &a : m_project.audio)
        used << a.path;
    addMediaToBin(used);
    m_engine->seek(0);
    refresh();
    QTimer::singleShot(0, m_timeline, &TimelineWidget::zoomToFit);
}

bool EditorPage::confirmDiscard()
{
    if (m_project.video.isEmpty() && m_project.texts.isEmpty() && m_project.audio.isEmpty())
        return true;
    if (!m_modified)
        return true;
    const auto answer = QMessageBox::question(
        this, tr("Projet non enregistré"), tr("Enregistrer les modifications du projet en cours ?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Cancel)
        return false;
    if (answer == QMessageBox::Save)
        return saveProject();
    return true;
}

void EditorPage::newProject()
{
    if (!confirmDiscard())
        return;
    const QString aspect = m_project.aspect;
    EditProject p;
    p.aspect = aspect;
    m_media->clear();
    m_bin->clear();
    loadProject(p);
    m_binHint->setVisible(true);
    autosave();
}

void EditorPage::openProject()
{
    if (!confirmDiscard())
        return;
    QSettings st;
    const QString file = QFileDialog::getOpenFileName(this, tr("Ouvrir un projet de montage"),
                                                      st.value("editor/projectDir").toString(),
                                                      tr("Projet Multitonic (*.mtproj)"));
    if (file.isEmpty())
        return;
    st.setValue("editor/projectDir", QFileInfo(file).absolutePath());
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Ouverture impossible"), tr("Impossible de lire %1.").arg(file));
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QString error;
    const EditProject p = EditProject::fromJson(o, &error);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Ouverture impossible"), error);
        return;
    }
    m_media->clear();
    m_bin->clear();
    QStringList media;
    for (const QJsonValue &v : o.value("media").toArray())
        media << v.toString();
    addMediaToBin(media);
    loadProject(p, file);
    autosave();

    QStringList missing;
    for (const VideoClip &c : p.video)
        if (!QFileInfo::exists(c.path) && !missing.contains(c.path))
            missing << c.path;
    for (const AudioClip &a : p.audio)
        if (!QFileInfo::exists(a.path) && !missing.contains(a.path))
            missing << a.path;
    if (!missing.isEmpty())
        QMessageBox::warning(this, tr("Médias introuvables"),
                             tr("Ces fichiers ont été déplacés ou supprimés :\n\n%1").arg(missing.join('\n')));
}

bool EditorPage::saveProject(bool saveAs)
{
    QString path = m_projectPath;
    if (saveAs || path.isEmpty()) {
        QSettings st;
        const QString dir = st.value("editor/projectDir",
                                     QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
        path = QFileDialog::getSaveFileName(this, tr("Enregistrer le projet"),
                                            QDir(dir).filePath(tr("Mon montage") + QStringLiteral(".mtproj")),
                                            tr("Projet Multitonic (*.mtproj)"));
        if (path.isEmpty())
            return false;
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".mtproj");
        st.setValue("editor/projectDir", QFileInfo(path).absolutePath());
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), tr("Impossible d'écrire %1.").arg(path));
        return false;
    }
    f.write(QJsonDocument(projectFileJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), tr("Impossible d'écrire %1.").arg(path));
        return false;
    }
    m_projectPath = path;
    m_modified = false;
    refreshTitle();
    autosave();
    emit AppEvents::instance()->statusMessage(tr("Projet enregistré : %1").arg(QFileInfo(path).fileName()));
    return true;
}

void EditorPage::exportVideo()
{
    if (m_project.video.isEmpty())
        return;
    m_engine->pause();
    QString name = m_projectPath.isEmpty() ? QFileInfo(m_project.video.first().path).completeBaseName() + tr("_montage")
                                           : QFileInfo(m_projectPath).completeBaseName();
    ExportDialog dlg(m_project, name, this);
    dlg.exec();
}

} // namespace mt::editor
