#include "tools/photo/PhotoPage.h"

#include "core/AppEvents.h"
#include "core/Ui.h"
#include "tools/photo/Adjustments.h"
#include "tools/photo/CanvasView.h"
#include "tools/photo/Dialogs.h"
#include "tools/photo/Filters.h"
#include "tools/photo/LayerStyles.h"
#include "tools/photo/Panels.h"
#include "tools/photo/ProjectFile.h"
#include "tools/photo/ToolOptions.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>

#include <functional>

namespace mt::photo {

namespace {

constexpr int kMaxRecent = 10;
const QColor kAccent(0x38, 0xBD, 0xF8);

QFrame *panelFrame()
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("PhotoPanel"));
    return f;
}

QString lastDir()
{
    return QSettings().value(QStringLiteral("photo/lastDir")).toString();
}

void rememberDir(const QString &file)
{
    QSettings().setValue(QStringLiteral("photo/lastDir"), QFileInfo(file).absolutePath());
}

} // namespace

PhotoPage::PhotoPage(QWidget *parent)
    : ToolPage(parent), m_ws(new Workspace(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    setStyleSheet(QStringLiteral(
        "#PhotoPanel { background: %1; border: 1px solid %2; border-radius: 12px; }"
        "#PhotoToolbox QToolButton { border: none; border-radius: 7px; padding: 5px; }"
        "#PhotoToolbox QToolButton:hover { background: %3; }"
        "#PhotoToolbox QToolButton:checked { background: %4; }"
        "#PhotoMenu { background: transparent; }"
        "#PhotoMenu::item { padding: 5px 10px; border-radius: 6px; background: transparent; }"
        "#PhotoMenu::item:selected { background: %3; }"
        "#PhotoStatus { color: %5; }")
                      .arg(theme::surface.name(), theme::border.name(), theme::surfaceRaised.name(),
                           theme::accent.name(), theme::textMuted.name()));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 12);
    root->setSpacing(10);

    // ----- En-tête -----
    QHBoxLayout *header = ui::pageHeader(QStringLiteral("photo/photo-editor"), kAccent, tr("Éditeur photo"),
                                         tr("Calques, masques, styles, réglages et filtres : retouchez et composez vos images."),
                                         &m_subtitle);
    auto *newButton = ui::iconButton(QStringLiteral("file-plus"), tr("Nouveau document (Ctrl+N)"));
    auto *openButton = ui::iconButton(QStringLiteral("folder"), tr("Ouvrir (Ctrl+O)"));
    m_saveButton = ui::iconButton(QStringLiteral("save"), tr("Enregistrer le projet (Ctrl+S)"));
    m_undoButton = ui::iconButton(QStringLiteral("undo"), tr("Annuler (Ctrl+Z)"));
    m_redoButton = ui::iconButton(QStringLiteral("redo"), tr("Rétablir (Ctrl+Y)"));
    m_exportButton = ui::button(tr("Exporter"), QStringLiteral("download"), true);
    m_exportButton->setToolTip(tr("Exporter en PNG, JPEG, WebP… (Ctrl+Maj+Alt+S)"));
    for (QWidget *w : std::initializer_list<QWidget *>{newButton, openButton, m_saveButton})
        header->addWidget(w, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_undoButton, 0, Qt::AlignVCenter);
    header->addWidget(m_redoButton, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_exportButton, 0, Qt::AlignVCenter);
    root->addLayout(header);
    connect(newButton, &QPushButton::clicked, this, &PhotoPage::newDocument);
    connect(openButton, &QPushButton::clicked, this, &PhotoPage::openDialog);
    connect(m_saveButton, &QPushButton::clicked, this, [this] { save(current(), false); });
    connect(m_undoButton, &QPushButton::clicked, this, [this] { if (current()) current()->undo(); });
    connect(m_redoButton, &QPushButton::clicked, this, [this] { if (current()) current()->redo(); });
    connect(m_exportButton, &QPushButton::clicked, this, [this] { exportImage(current()); });

    // ----- Menus + options de l'outil -----
    m_menu = new QMenuBar;
    m_menu->setObjectName(QStringLiteral("PhotoMenu"));
    m_menu->setNativeMenuBar(false);
    m_options = new ToolOptionsBar(m_ws);
    auto *bars = panelFrame();
    auto *barsLayout = new QVBoxLayout(bars);
    barsLayout->setContentsMargins(8, 4, 8, 4);
    barsLayout->setSpacing(2);
    barsLayout->addWidget(m_menu);
    auto *sep = new QFrame;
    sep->setFixedHeight(1);
    sep->setStyleSheet(QStringLiteral("background: %1;").arg(theme::border.name()));
    barsLayout->addWidget(sep);
    barsLayout->addWidget(m_options);
    root->addWidget(bars);

    // ----- Zone centrale -----
    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(10);

    split->addWidget(buildToolbox());

    auto *centerPanel = panelFrame();
    auto *cv = new QVBoxLayout(centerPanel);
    cv->setContentsMargins(6, 4, 6, 6);
    cv->setSpacing(4);
    m_tabs = new QTabBar;
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setElideMode(Qt::ElideMiddle);
    cv->addWidget(m_tabs);
    m_center = new QStackedWidget;
    m_center->addWidget(buildWelcome());
    m_canvas = new CanvasView;
    m_center->addWidget(m_canvas);
    cv->addWidget(m_center, 1);
    auto *status = new QHBoxLayout;
    status->setContentsMargins(6, 0, 6, 0);
    m_zoomLabel = ui::label(QString(), "PhotoStatus");
    m_posLabel = ui::label(QString(), "PhotoStatus");
    m_sizeLabel = ui::label(QString(), "PhotoStatus");
    m_msgLabel = ui::label(QString(), "PhotoStatus");
    m_msgLabel->setMinimumWidth(40);
    status->addWidget(m_zoomLabel);
    status->addSpacing(14);
    status->addWidget(m_sizeLabel);
    status->addSpacing(14);
    status->addWidget(m_posLabel);
    status->addSpacing(14);
    status->addWidget(m_msgLabel, 1);
    auto *zoomOut = ui::iconButton(QStringLiteral("zoom-out"), tr("Zoom arrière (Ctrl+-)"));
    auto *zoomIn = ui::iconButton(QStringLiteral("zoom-in"), tr("Zoom avant (Ctrl++)"));
    auto *fit = ui::button(tr("Ajuster"));
    fit->setToolTip(tr("Ajuster à la fenêtre (Ctrl+0)"));
    auto *actual = ui::button(tr("100 %"));
    actual->setToolTip(tr("Taille réelle (Ctrl+1)"));
    for (QWidget *w : std::initializer_list<QWidget *>{zoomOut, zoomIn, fit, actual})
        status->addWidget(w);
    connect(zoomOut, &QPushButton::clicked, m_canvas, &CanvasView::zoomOut);
    connect(zoomIn, &QPushButton::clicked, m_canvas, &CanvasView::zoomIn);
    connect(fit, &QPushButton::clicked, m_canvas, &CanvasView::fitToView);
    connect(actual, &QPushButton::clicked, m_canvas, &CanvasView::actualSize);
    cv->addLayout(status);
    split->addWidget(centerPanel);

    // Panneaux de droite
    auto *right = new QSplitter(Qt::Vertical);
    right->setChildrenCollapsible(false);
    right->setHandleWidth(10);
    auto *topPanel = panelFrame();
    auto *tv = new QVBoxLayout(topPanel);
    tv->setContentsMargins(6, 6, 6, 6);
    m_sideTabs = new QTabWidget;
    m_sideTabs->setDocumentMode(true);
    m_props = new PropertiesPanel;
    m_history = new HistoryPanel;
    m_sideTabs->addTab(m_props, icons::icon("photo/adjust", theme::text), tr("Propriétés"));
    m_sideTabs->addTab(m_history, icons::icon("photo/history", theme::text), tr("Historique"));
    tv->addWidget(m_sideTabs);
    right->addWidget(topPanel);
    auto *layersFrame = panelFrame();
    auto *lv = new QVBoxLayout(layersFrame);
    lv->setContentsMargins(8, 8, 8, 8);
    auto *layersTitle = new QHBoxLayout;
    auto *li = new QLabel;
    li->setPixmap(icons::pixmap("photo/layers", theme::text, 16));
    layersTitle->addWidget(li);
    layersTitle->addWidget(ui::label(tr("Calques"), "SectionTitle"), 1);
    lv->addLayout(layersTitle);
    m_layers = new LayersPanel;
    lv->addWidget(m_layers, 1);
    right->addWidget(layersFrame);
    right->setStretchFactor(0, 2);
    right->setStretchFactor(1, 3);
    right->setSizes({300, 420});
    split->addWidget(right);

    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setSizes({64, 900, 330});
    root->addWidget(split, 1);

    buildMenus();

    // ----- Liaisons -----
    connect(m_tabs, &QTabBar::currentChanged, this, &PhotoPage::setCurrentIndex);
    connect(m_tabs, &QTabBar::tabCloseRequested, this, [this](int i) { closeDocument(i); });
    connect(m_tabs, &QTabBar::tabMoved, this, [this](int from, int to) { m_editors.move(from, to); });
    connect(m_canvas, &CanvasView::zoomChanged, this, [this](double z) {
        m_zoomLabel->setText(tr("Zoom %1 %").arg(qRound(z * 1000) / 10.0));
    });
    connect(m_canvas, &CanvasView::cursorMoved, this, [this](const QPointF &p, bool inside) {
        m_posLabel->setText(inside ? QStringLiteral("x %1  y %2").arg(int(std::floor(p.x()))).arg(int(std::floor(p.y())))
                                   : QString());
    });
    connect(m_canvas, &CanvasView::filesDropped, this, &PhotoPage::placeFiles);
    connect(m_options, &ToolOptionsBar::transformRequested, this, [this] {
        if (current())
            current()->beginTransform();
    });
    connect(m_layers, &LayersPanel::styleRequested, this, [this](const QString &id) { openStyle(id); });
    connect(m_layers, &LayersPanel::propertiesRequested, this, [this] { m_sideTabs->setCurrentWidget(m_props); });
    connect(m_props, &PropertiesPanel::styleRequested, this, [this](const QString &id) { openStyle(id); });
    connect(m_ws, &Workspace::toolChanged, this, [this](ToolKind t) {
        for (auto it = m_toolButtons.begin(); it != m_toolButtons.end(); ++it)
            it.value()->setChecked(it.key() == int(t));
        if (current())
            current()->cancelInteraction();
    });

    setCurrentIndex(-1);
}

PhotoPage::~PhotoPage()
{
    m_ws->settings().save();
    m_canvas->setEditor(nullptr);
    m_layers->setEditor(nullptr);
    m_props->setEditor(nullptr);
    m_history->setEditor(nullptr);
    m_options->setEditor(nullptr);
    qDeleteAll(m_editors);
}

QWidget *PhotoPage::buildToolbox()
{
    auto *frame = panelFrame();
    frame->setObjectName(QStringLiteral("PhotoPanel"));
    auto *inner = new QWidget;
    inner->setObjectName(QStringLiteral("PhotoToolbox"));
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(6, 8, 6, 8);
    v->addWidget(inner);
    auto *grid = new QGridLayout(inner);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(2);
    // Groupes séparés par un espace : sélection, retouche, peinture, vectoriel, navigation.
    const QVector<QVector<ToolKind>> groups = {
        {ToolKind::Move, ToolKind::MarqueeRect, ToolKind::MarqueeEllipse, ToolKind::Lasso, ToolKind::PolyLasso,
         ToolKind::MagicWand, ToolKind::Crop, ToolKind::Eyedropper},
        {ToolKind::Brush, ToolKind::Pencil, ToolKind::Eraser, ToolKind::CloneStamp, ToolKind::Healing, ToolKind::Bucket,
         ToolKind::Gradient},
        {ToolKind::Dodge, ToolKind::Burn, ToolKind::Sponge, ToolKind::Blur, ToolKind::Sharpen, ToolKind::Smudge},
        {ToolKind::Text, ToolKind::Shape, ToolKind::Hand, ToolKind::Zoom},
    };
    int row = 0;
    for (const auto &group : groups) {
        int col = 0;
        for (ToolKind k : group) {
            const ToolInfo info = toolInfo(k);
            auto *b = new QToolButton;
            b->setIcon(icons::icon(info.icon, theme::text));
            b->setIconSize(QSize(18, 18));
            b->setCheckable(true);
            b->setAutoRaise(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(info.shortcut.isEmpty() ? info.name : QStringLiteral("%1 (%2)").arg(info.name, info.shortcut));
            b->setChecked(m_ws->tool() == k);
            connect(b, &QToolButton::clicked, this, [this, k] { m_ws->setTool(k); });
            m_toolButtons.insert(int(k), b);
            grid->addWidget(b, row, col);
            if (++col == 2) {
                col = 0;
                ++row;
            }
        }
        if (col != 0)
            ++row;
        grid->setRowMinimumHeight(row, 8);
        ++row;
    }
    m_colors = new ColorWell(m_ws);
    grid->addWidget(m_colors, row, 0, 1, 2, Qt::AlignHCenter);
    v->addStretch(1);
    return frame;
}

QWidget *PhotoPage::buildWelcome()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->addStretch(1);
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap("photo/layers", kAccent, 56));
    icon->setAlignment(Qt::AlignCenter);
    v->addWidget(icon);
    auto *title = ui::label(tr("Aucun document ouvert"), "PageTitle");
    title->setAlignment(Qt::AlignCenter);
    v->addWidget(title);
    auto *hint = ui::label(tr("Créez une image vierge, ouvrez une photo ou un projet .mtphoto,\n"
                              "ou glissez-déposez vos fichiers ici."),
                           "PageSubtitle");
    hint->setAlignment(Qt::AlignCenter);
    v->addWidget(hint);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *nb = ui::button(tr("Nouveau document"), QStringLiteral("file-plus"), true);
    auto *ob = ui::button(tr("Ouvrir…"), QStringLiteral("folder"));
    auto *pb = ui::button(tr("Coller depuis le presse-papiers"), QStringLiteral("copy"));
    row->addWidget(nb);
    row->addWidget(ob);
    row->addWidget(pb);
    row->addStretch(1);
    v->addSpacing(10);
    v->addLayout(row);
    v->addStretch(2);
    connect(nb, &QPushButton::clicked, this, &PhotoPage::newDocument);
    connect(ob, &QPushButton::clicked, this, &PhotoPage::openDialog);
    connect(pb, &QPushButton::clicked, this, [this] {
        const QImage img = QApplication::clipboard()->image();
        if (img.isNull()) {
            showMessage(tr("Le presse-papiers ne contient pas d'image."));
            return;
        }
        addDocument(documentFromImage(img, tr("Arrière-plan")), {}, tr("Collage"));
    });
    return w;
}

QAction *PhotoPage::addAct(QMenu *menu, const QString &text, const QKeySequence &key, std::function<void()> fn,
                           bool needsDoc)
{
    auto *a = menu->addAction(text);
    if (!key.isEmpty()) {
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(a); // raccourci actif dans toute la page
    }
    connect(a, &QAction::triggered, this, [fn = std::move(fn)] { fn(); });
    if (needsDoc)
        m_docActions << a;
    return a;
}

void PhotoPage::buildMenus()
{
    auto ed = [this] { return current(); };
    // Exécute une action sur le document courant (s'il existe).
    auto on = [ed](void (Editor::*fn)()) {
        return [ed, fn] {
            if (Editor *e = ed())
                (e->*fn)();
        };
    };

    // ----- Fichier -----
    QMenu *file = m_menu->addMenu(tr("Fichier"));
    addAct(file, tr("Nouveau…"), QKeySequence::New, [this] { newDocument(); }, false);
    addAct(file, tr("Ouvrir…"), QKeySequence::Open, [this] { openDialog(); }, false);
    m_recentMenu = file->addMenu(tr("Ouvrir les fichiers récents"));
    rebuildRecent();
    addAct(file, tr("Importer comme calque…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Importer des images"), lastDir(),
                                                                io::openFilters().join(QStringLiteral(";;")));
        placeFiles(files);
    });
    file->addSeparator();
    addAct(file, tr("Enregistrer"), QKeySequence::Save, [this] { save(current(), false); });
    addAct(file, tr("Enregistrer sous…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { save(current(), true); });
    addAct(file, tr("Exporter…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_S), [this] { exportImage(current()); });
    addAct(file, tr("Exportation rapide en PNG"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E), [this] {
        Editor *e = current();
        if (!e)
            return;
        const QString base = e->filePath().isEmpty() ? QDir(lastDir()).filePath(e->displayName())
                                                     : e->filePath();
        const QString path = QFileInfo(base).path() + QLatin1Char('/') + QFileInfo(base).completeBaseName() + QStringLiteral(".png");
        QString err;
        if (io::writeImage(flattenDocument(e->doc()), path, io::ExportOptions{}, &err))
            showMessage(tr("Exporté : %1").arg(QDir::toNativeSeparators(path)));
        else
            QMessageBox::warning(this, tr("Exportation"), err);
    });
    file->addSeparator();
    addAct(file, tr("Fermer"), QKeySequence(Qt::CTRL | Qt::Key_W), [this] { closeDocument(m_tabs->currentIndex()); });
    addAct(file, tr("Tout fermer"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_W), [this] { closeAll(); });

    // ----- Édition -----
    QMenu *edit = m_menu->addMenu(tr("Édition"));
    m_undoAction = addAct(edit, tr("Annuler"), QKeySequence::Undo, on(&Editor::undo));
    m_redoAction = addAct(edit, tr("Rétablir"), QKeySequence(Qt::CTRL | Qt::Key_Y), on(&Editor::redo));
    {
        auto *redo2 = new QAction(this);
        redo2->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z));
        redo2->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(redo2, &QAction::triggered, this, on(&Editor::redo));
        addAction(redo2);
    }
    edit->addSeparator();
    addAct(edit, tr("Couper"), QKeySequence::Cut, on(&Editor::cut));
    addAct(edit, tr("Copier"), QKeySequence::Copy, [ed] { if (ed()) ed()->copy(false); });
    addAct(edit, tr("Copier avec fusion"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), [ed] { if (ed()) ed()->copy(true); });
    addAct(edit, tr("Coller"), QKeySequence::Paste, [this] {
        if (current()) {
            current()->paste(false);
        } else {
            const QImage img = QApplication::clipboard()->image();
            if (!img.isNull())
                addDocument(documentFromImage(img, tr("Arrière-plan")), {}, tr("Collage"));
        }
    }, false);
    addAct(edit, tr("Coller sur place"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), [ed] { if (ed()) ed()->paste(true); });
    addAct(edit, tr("Effacer"), QKeySequence(Qt::Key_Delete), on(&Editor::clearSelected));
    edit->addSeparator();
    addAct(edit, tr("Remplir…"), QKeySequence(Qt::SHIFT | Qt::Key_F5), [this] {
        if (!current())
            return;
        FillDialog d(m_ws->foreground(), m_ws->background(), this);
        if (d.exec() == QDialog::Accepted)
            current()->fillSelected(d.color(), d.opacity(), d.mode());
    });
    addAct(edit, tr("Remplir avec la couleur de premier plan"), QKeySequence(Qt::ALT | Qt::Key_Backspace),
           [this] { if (current()) current()->fillSelected(m_ws->foreground()); });
    addAct(edit, tr("Remplir avec la couleur d'arrière-plan"), QKeySequence(Qt::CTRL | Qt::Key_Backspace),
           [this] { if (current()) current()->fillSelected(m_ws->background()); });
    addAct(edit, tr("Contour…"), {}, [this] {
        if (!current())
            return;
        StrokeDialog d(m_ws->foreground(), this);
        if (d.exec() == QDialog::Accepted)
            current()->strokeSelected(d.color(), d.width(), d.position());
    });
    edit->addSeparator();
    addAct(edit, tr("Transformation manuelle"), QKeySequence(Qt::CTRL | Qt::Key_T), [ed] { if (ed()) ed()->beginTransform(); });
    QMenu *tf = edit->addMenu(tr("Transformation"));
    addAct(tf, tr("Rotation de 180°"), {}, [ed] { if (ed()) ed()->rotateLayer(180); });
    addAct(tf, tr("Rotation de 90° horaire"), {}, [ed] { if (ed()) ed()->rotateLayer(90); });
    addAct(tf, tr("Rotation de 90° antihoraire"), {}, [ed] { if (ed()) ed()->rotateLayer(-90); });
    addAct(tf, tr("Symétrie horizontale"), {}, [ed] { if (ed()) ed()->flipLayer(true); });
    addAct(tf, tr("Symétrie verticale"), {}, [ed] { if (ed()) ed()->flipLayer(false); });
    QMenu *align = edit->addMenu(tr("Aligner le calque"));
    const QStringList alignNames = {tr("Bords gauches"), tr("Centres horizontaux"), tr("Bords droits"),
                                    tr("Bords supérieurs"), tr("Centres verticaux"), tr("Bords inférieurs")};
    for (int i = 0; i < alignNames.size(); ++i) {
        addAct(align, alignNames[i], {}, [ed, i] { if (ed()) ed()->alignActive(i); });
        if (i == 2)
            align->addSeparator();
    }

    // ----- Image -----
    QMenu *image = m_menu->addMenu(tr("Image"));
    QMenu *adjust = image->addMenu(tr("Réglages"));
    for (const auto &a : adjustmentKinds()) {
        const QString key = a.key;
        addAct(adjust, a.name + QStringLiteral("…"), a.shortcut.isEmpty() ? QKeySequence() : QKeySequence(a.shortcut),
               [this, key] { runAdjustment(key); });
        if (key == QLatin1String("vibrance") || key == QLatin1String("selectiveColor"))
            adjust->addSeparator();
    }
    addAct(image, tr("Tons automatiques"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), [ed] { if (ed()) ed()->applyFilterNow(QStringLiteral("autoTone"), {}); });
    addAct(image, tr("Contraste automatique"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_L), [ed] { if (ed()) ed()->applyFilterNow(QStringLiteral("autoContrast"), {}); });
    addAct(image, tr("Désaturation"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_U), [ed] { if (ed()) ed()->applyFilterNow(QStringLiteral("desaturate"), {}); });
    addAct(image, tr("Égaliser"), {}, [ed] { if (ed()) ed()->applyFilterNow(QStringLiteral("equalize"), {}); });
    image->addSeparator();
    addAct(image, tr("Taille de l'image…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_I), [this] { resizeImage(false); });
    addAct(image, tr("Taille de la zone de travail…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C), [this] { resizeImage(true); });
    QMenu *rot = image->addMenu(tr("Rotation de l'image"));
    addAct(rot, tr("180°"), {}, [ed] { if (ed()) ed()->rotateCanvas(180); });
    addAct(rot, tr("90° horaire"), {}, [ed] { if (ed()) ed()->rotateCanvas(90); });
    addAct(rot, tr("90° antihoraire"), {}, [ed] { if (ed()) ed()->rotateCanvas(-90); });
    rot->addSeparator();
    addAct(rot, tr("Symétrie horizontale de la zone de travail"), {}, [ed] { if (ed()) ed()->flipCanvas(true); });
    addAct(rot, tr("Symétrie verticale de la zone de travail"), {}, [ed] { if (ed()) ed()->flipCanvas(false); });
    addAct(image, tr("Recadrer sur la sélection"), {}, on(&Editor::cropToSelection));
    addAct(image, tr("Rogner (pixels transparents)"), {}, on(&Editor::trim));

    // ----- Calque -----
    QMenu *layer = m_menu->addMenu(tr("Calque"));
    addAct(layer, tr("Nouveau calque"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), on(&Editor::newLayer));
    addAct(layer, tr("Nouveau groupe"), {}, on(&Editor::newGroup));
    addAct(layer, tr("Calque par copier"), QKeySequence(Qt::CTRL | Qt::Key_J), [ed] { if (ed()) ed()->layerViaCopy(false); });
    addAct(layer, tr("Calque par couper"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_J), [ed] { if (ed()) ed()->layerViaCopy(true); });
    addAct(layer, tr("Dupliquer le calque"), {}, on(&Editor::duplicateLayer));
    addAct(layer, tr("Supprimer le calque"), {}, on(&Editor::deleteLayer));
    layer->addSeparator();
    QMenu *newAdj = layer->addMenu(tr("Nouveau calque de réglage"));
    for (const auto &a : adjustmentKinds()) {
        const QString key = a.key;
        addAct(newAdj, a.name, {}, [ed, key] { if (ed()) ed()->addAdjustmentLayer(key); });
    }
    QMenu *newFill = layer->addMenu(tr("Nouveau calque de remplissage"));
    addAct(newFill, tr("Couleur unie"), {}, [ed] { if (ed()) ed()->addFillLayer(FillKind::Solid); });
    addAct(newFill, tr("Dégradé"), {}, [ed] { if (ed()) ed()->addFillLayer(FillKind::Gradient); });
    addAct(newFill, tr("Motif"), {}, [ed] { if (ed()) ed()->addFillLayer(FillKind::Pattern); });
    QMenu *style = layer->addMenu(tr("Style de calque"));
    addAct(style, tr("Options de fusion…"), {}, [this] { if (current()) openStyle(current()->doc().activeId, -1); });
    style->addSeparator();
    for (int i = 0; i < int(Effect::Count); ++i)
        addAct(style, effectName(Effect(i)) + QStringLiteral("…"), {}, [this, i] { if (current()) openStyle(current()->doc().activeId, i); });
    style->addSeparator();
    addAct(style, tr("Copier le style"), {}, on(&Editor::copyStyle));
    addAct(style, tr("Coller le style"), {}, on(&Editor::pasteStyle));
    addAct(style, tr("Effacer le style"), {}, on(&Editor::clearStyle));
    QMenu *mask = layer->addMenu(tr("Masque de fusion"));
    addAct(mask, tr("Tout faire apparaître"), {}, [ed] { if (ed()) ed()->addMask(0); });
    addAct(mask, tr("Tout masquer"), {}, [ed] { if (ed()) ed()->addMask(1); });
    addAct(mask, tr("Faire apparaître la sélection"), {}, [ed] { if (ed()) ed()->addMask(2); });
    mask->addSeparator();
    addAct(mask, tr("Activer / désactiver"), {}, on(&Editor::toggleMaskEnabled));
    addAct(mask, tr("Inverser le masque"), {}, on(&Editor::invertMask));
    addAct(mask, tr("Appliquer"), {}, on(&Editor::applyMask));
    addAct(mask, tr("Supprimer"), {}, on(&Editor::deleteMask));
    addAct(layer, tr("Créer / annuler un masque d'écrêtage"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G), on(&Editor::toggleClipping));
    layer->addSeparator();
    addAct(layer, tr("Grouper les calques"), QKeySequence(Qt::CTRL | Qt::Key_G), on(&Editor::groupActive));
    addAct(layer, tr("Dissocier les calques"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G), on(&Editor::ungroup));
    QMenu *arrange = layer->addMenu(tr("Disposition"));
    addAct(arrange, tr("Premier plan"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight), [ed] { if (ed()) ed()->arrange(0); });
    addAct(arrange, tr("En avant"), QKeySequence(Qt::CTRL | Qt::Key_BracketRight), [ed] { if (ed()) ed()->arrange(1); });
    addAct(arrange, tr("En arrière"), QKeySequence(Qt::CTRL | Qt::Key_BracketLeft), [ed] { if (ed()) ed()->arrange(2); });
    addAct(arrange, tr("Arrière-plan"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft), [ed] { if (ed()) ed()->arrange(3); });
    layer->addSeparator();
    addAct(layer, tr("Pixelliser"), {}, on(&Editor::rasterizeActive));
    addAct(layer, tr("Fusionner avec le calque inférieur"), QKeySequence(Qt::CTRL | Qt::Key_E), on(&Editor::mergeDown));
    addAct(layer, tr("Fusionner les calques visibles"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), on(&Editor::mergeVisible));
    addAct(layer, tr("Aplatir l'image"), {}, on(&Editor::flattenImage));

    // ----- Sélection -----
    QMenu *select = m_menu->addMenu(tr("Sélection"));
    addAct(select, tr("Tout sélectionner"), QKeySequence::SelectAll, on(&Editor::selectAll));
    addAct(select, tr("Désélectionner"), QKeySequence(Qt::CTRL | Qt::Key_D), on(&Editor::deselect));
    addAct(select, tr("Resélectionner"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), on(&Editor::reselect));
    addAct(select, tr("Intervertir"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), on(&Editor::invertSelection));
    select->addSeparator();
    addAct(select, tr("Sélectionner les pixels du calque"), {}, [ed] {
        if (ed() && ed()->active())
            ed()->selectLayerAlpha(ed()->doc().activeId);
    });
    addAct(select, tr("Plage de couleurs (couleur de premier plan)…"), {}, [this] {
        if (!current())
            return;
        bool ok = false;
        const int tol = QInputDialog::getInt(this, tr("Plage de couleurs"), tr("Tolérance :"), m_ws->settings().tolerance,
                                             0, 255, 1, &ok);
        if (ok)
            current()->colorRangeSelect(m_ws->foreground(), tol);
    });
    QMenu *modify = select->addMenu(tr("Modifier"));
    const QStringList modNames = {tr("Contour progressif…"), tr("Dilater…"), tr("Contracter…"), tr("Cadre…"), tr("Lisser…")};
    for (int i = 0; i < modNames.size(); ++i) {
        addAct(modify, modNames[i], i == 0 ? QKeySequence(Qt::SHIFT | Qt::Key_F6) : QKeySequence(), [this, i, modNames] {
            if (!current())
                return;
            bool ok = false;
            const double v = QInputDialog::getDouble(this, modNames[i].chopped(1), tr("Rayon (pixels) :"), i == 0 ? 5 : 3,
                                                     0.5, 500, 1, &ok);
            if (ok)
                current()->modifySelection(i, v);
        });
    }

    // ----- Filtre -----
    QMenu *filter = m_menu->addMenu(tr("Filtre"));
    addAct(filter, tr("Dernier filtre"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F), [this] { lastFilter(); });
    filter->addSeparator();
    QHash<QString, QMenu *> cats;
    for (const auto &f : filterKinds()) {
        QMenu *&m = cats[f.category];
        if (!m)
            m = filter->addMenu(f.category);
        const QString key = f.key;
        addAct(m, f.name, {}, [this, key] { runFilter(key); });
    }

    // ----- Affichage -----
    QMenu *view = m_menu->addMenu(tr("Affichage"));
    addAct(view, tr("Zoom avant"), QKeySequence(Qt::CTRL | Qt::Key_Plus), [this] { m_canvas->zoomIn(); });
    {
        auto *zin = new QAction(this);
        zin->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Equal));
        zin->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(zin, &QAction::triggered, m_canvas, &CanvasView::zoomIn);
        addAction(zin);
    }
    addAct(view, tr("Zoom arrière"), QKeySequence(Qt::CTRL | Qt::Key_Minus), [this] { m_canvas->zoomOut(); });
    addAct(view, tr("Ajuster à la fenêtre"), QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_canvas->fitToView(); });
    addAct(view, tr("Taille réelle (100 %)"), QKeySequence(Qt::CTRL | Qt::Key_1), [this] { m_canvas->actualSize(); });
    view->addSeparator();
    m_gridAction = addAct(view, tr("Grille"), QKeySequence(Qt::CTRL | Qt::Key_Apostrophe), [this] {
        m_canvas->setShowGrid(m_gridAction->isChecked());
    }, false);
    m_gridAction->setCheckable(true);
    m_pixelGridAction = addAct(view, tr("Grille de pixels (zoom fort)"), {}, [this] {
        m_canvas->setShowPixelGrid(m_pixelGridAction->isChecked());
    }, false);
    m_pixelGridAction->setCheckable(true);
    m_pixelGridAction->setChecked(true);

    // ----- Raccourcis des outils et des couleurs -----
    QStringList letters;
    for (const ToolInfo &t : toolInfos())
        if (!t.shortcut.isEmpty() && !letters.contains(t.shortcut))
            letters << t.shortcut;
    for (const QString &letter : letters) {
        auto *a = new QAction(this);
        a->setShortcut(QKeySequence(letter));
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, [this, letter] { cycleTool(letter); });
        addAction(a);
    }
    auto addKey = [this](const QKeySequence &key, std::function<void()> fn) {
        auto *a = new QAction(this);
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, [fn = std::move(fn)] { fn(); });
        addAction(a);
    };
    addKey(QKeySequence(Qt::Key_X), [this] { m_ws->swapColors(); });
    addKey(QKeySequence(Qt::Key_D), [this] { m_ws->resetColors(); });
    addKey(QKeySequence(Qt::Key_BracketLeft), [this] { changeBrushSize(-1); });
    addKey(QKeySequence(Qt::Key_BracketRight), [this] { changeBrushSize(1); });
    addKey(QKeySequence(Qt::Key_Q), [this] {
        if (Editor *e = current())
            if (e->active() && e->active()->hasMask())
                e->setEditingMask(!e->editingMask());
    });
}

// ---------------------------------------------------------------------------
// Documents
// ---------------------------------------------------------------------------

Editor *PhotoPage::current() const
{
    const int i = m_tabs->currentIndex();
    return i >= 0 && i < m_editors.size() ? m_editors[i] : nullptr;
}

Editor *PhotoPage::addDocument(const Document &doc, const QString &path, const QString &title)
{
    auto *e = new Editor(doc, m_ws);
    if (!path.isEmpty())
        e->setFilePath(path);
    else if (!title.isEmpty())
        e->setProperty("untitledName", title);
    m_editors << e;
    connectEditor(e);
    const int idx = m_tabs->addTab(icons::icon("image", theme::textMuted), e->displayName());
    m_tabs->setCurrentIndex(idx);
    setCurrentIndex(idx);
    updateTitles();
    return e;
}

void PhotoPage::connectEditor(Editor *e)
{
    auto refreshUi = [this, e] {
        if (e == current())
            updateUi();
        updateTitles();
    };
    connect(e, &Editor::historyChanged, this, refreshUi);
    connect(e, &Editor::pathChanged, this, refreshUi);
    connect(e, &Editor::documentResized, this, refreshUi);
    connect(e, &Editor::message, this, [this, e](const QString &m) {
        if (e == current())
            showMessage(m);
    });
    connect(e, &Editor::textEditRequested, this, [this, e] {
        if (e != current())
            return;
        m_sideTabs->setCurrentWidget(m_props);
        m_props->focusText();
    });
}

void PhotoPage::setCurrentIndex(int index)
{
    Editor *e = index >= 0 && index < m_editors.size() ? m_editors[index] : nullptr;
    m_canvas->setEditor(e);
    m_layers->setEditor(e);
    m_props->setEditor(e);
    m_history->setEditor(e);
    m_options->setEditor(e);
    m_options->setCanvas(m_canvas);
    m_options->rebuild();
    m_center->setCurrentIndex(e ? 1 : 0);
    m_tabs->setVisible(!m_editors.isEmpty());
    if (e)
        m_canvas->setFocus();
    updateUi();
}

void PhotoPage::updateUi()
{
    Editor *e = current();
    for (QAction *a : std::as_const(m_docActions))
        a->setEnabled(e != nullptr);
    m_saveButton->setEnabled(e);
    m_exportButton->setEnabled(e);
    m_undoButton->setEnabled(e && e->canUndo());
    m_redoButton->setEnabled(e && e->canRedo());
    if (m_undoAction && e) {
        m_undoAction->setEnabled(e->canUndo());
        m_redoAction->setEnabled(e->canRedo());
        const auto &h = e->history();
        m_undoAction->setText(e->canUndo() ? tr("Annuler : %1").arg(h[e->historyIndex()].name) : tr("Annuler"));
        m_redoAction->setText(e->canRedo() ? tr("Rétablir : %1").arg(h[e->historyIndex() + 1].name) : tr("Rétablir"));
    }
    if (e) {
        const Document &d = e->doc();
        m_sizeLabel->setText(tr("%1 × %2 px · %3 ppp · %n calque(s)", nullptr, d.layerCount())
                                 .arg(d.size.width()).arg(d.size.height()).arg(qRound(d.dpi)));
        m_zoomLabel->setText(tr("Zoom %1 %").arg(qRound(m_canvas->zoom() * 1000) / 10.0));
        if (m_subtitle)
            m_subtitle->setText(e->filePath().isEmpty() ? e->displayName() : QDir::toNativeSeparators(e->filePath()));
    } else {
        m_sizeLabel->clear();
        m_zoomLabel->clear();
        m_posLabel->clear();
        if (m_subtitle)
            m_subtitle->setText(tr("Calques, masques, styles, réglages et filtres : retouchez et composez vos images."));
    }
}

void PhotoPage::updateTitles()
{
    for (int i = 0; i < m_editors.size() && i < m_tabs->count(); ++i) {
        Editor *e = m_editors[i];
        m_tabs->setTabText(i, e->displayName() + (e->isModified() ? QStringLiteral(" •") : QString()));
        m_tabs->setTabToolTip(i, e->filePath().isEmpty() ? e->displayName() : QDir::toNativeSeparators(e->filePath()));
    }
}

void PhotoPage::showMessage(const QString &text)
{
    m_msgLabel->setText(text);
    m_msgLabel->setToolTip(text);
    emit AppEvents::instance()->statusMessage(text);
}

void PhotoPage::newDocument()
{
    NewDocumentDialog d(m_ws->foreground(), m_ws->background(), this);
    if (d.exec() != QDialog::Accepted)
        return;
    Document doc = makeDocument(d.documentSize(), d.background());
    doc.dpi = d.dpi();
    static int counter = 0;
    addDocument(doc, {}, tr("Sans titre %1").arg(++counter));
}

void PhotoPage::openDialog()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Ouvrir"), lastDir(),
                                                            io::openFilters().join(QStringLiteral(";;")));
    openFiles(files);
}

void PhotoPage::openFiles(const QStringList &files)
{
    for (const QString &f : files)
        openPath(f);
}

bool PhotoPage::openPath(const QString &path, bool asLayer)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    // Déjà ouvert ? on bascule simplement sur l'onglet.
    for (int i = 0; i < m_editors.size(); ++i) {
        if (!asLayer && QFileInfo(m_editors[i]->filePath()) == QFileInfo(abs)) {
            m_tabs->setCurrentIndex(i);
            return true;
        }
    }
    QString err;
    if (io::isProjectFile(abs)) {
        Document doc;
        if (!io::loadProject(abs, doc, &err)) {
            QMessageBox::warning(this, tr("Ouvrir"), tr("Impossible d'ouvrir « %1 » :\n%2").arg(QFileInfo(abs).fileName(), err));
            return false;
        }
        addDocument(doc, abs);
    } else {
        const QImage img = io::readImage(abs, &err);
        if (img.isNull()) {
            QMessageBox::warning(this, tr("Ouvrir"), tr("Impossible de lire « %1 » :\n%2").arg(QFileInfo(abs).fileName(), err));
            return false;
        }
        if (asLayer && current()) {
            current()->addImageLayer(img, QFileInfo(abs).completeBaseName());
            rememberDir(abs);
            return true;
        }
        Editor *e = addDocument(documentFromImage(img, tr("Arrière-plan")), abs);
        e->markSaved();
    }
    rememberDir(abs);
    addRecent(abs);
    return true;
}

void PhotoPage::placeFiles(const QStringList &files)
{
    for (const QString &f : files) {
        if (current() && io::isImageFile(f))
            openPath(f, true);
        else
            openPath(f);
    }
}

bool PhotoPage::save(Editor *e, bool saveAs)
{
    if (!e)
        return false;
    QString path = e->filePath();
    const bool isProject = !path.isEmpty() && io::isProjectFile(path);
    if (saveAs || !isProject) {
        QString suggestion = path.isEmpty() ? QDir(lastDir()).filePath(e->displayName())
                                            : path;
        suggestion = QFileInfo(suggestion).path() + QLatin1Char('/') + QFileInfo(suggestion).completeBaseName()
                     + QLatin1Char('.') + io::projectExtension();
        path = QFileDialog::getSaveFileName(this, tr("Enregistrer le projet"), suggestion,
                                            tr("Projet Multitonic Photo (*.%1)").arg(io::projectExtension()));
        if (path.isEmpty())
            return false;
        if (!path.endsWith(QLatin1Char('.') + io::projectExtension(), Qt::CaseInsensitive))
            path += QLatin1Char('.') + io::projectExtension();
    }
    QString err;
    if (!io::saveProject(e->doc(), path, &err)) {
        QMessageBox::warning(this, tr("Enregistrer"), tr("Échec de l'enregistrement :\n%1").arg(err));
        return false;
    }
    e->setFilePath(path);
    e->markSaved();
    rememberDir(path);
    addRecent(path);
    showMessage(tr("Projet enregistré : %1").arg(QDir::toNativeSeparators(path)));
    updateTitles();
    return true;
}

void PhotoPage::exportImage(Editor *e)
{
    if (!e)
        return;
    const QImage flat = flattenDocument(e->doc());
    const QString src = e->filePath();
    QString suggested = QStringLiteral("png");
    if (!src.isEmpty() && io::isImageFile(src))
        suggested = QFileInfo(src).suffix().toLower();
    ExportDialog d(flat, suggested, this);
    if (d.exec() != QDialog::Accepted)
        return;
    const io::ExportOptions opt = d.options();
    const QString base = src.isEmpty() ? QDir(lastDir()).filePath(e->displayName()) : src;
    const QString ext = opt.format == QLatin1String("jpg") ? QStringLiteral("jpg") : opt.format;
    QString path = QFileInfo(base).path() + QLatin1Char('/') + QFileInfo(base).completeBaseName() + QLatin1Char('.') + ext;
    path = QFileDialog::getSaveFileName(this, tr("Exporter l'image"), path,
                                        tr("Image %1 (*.%2)").arg(opt.format.toUpper(), ext));
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += QLatin1Char('.') + ext;
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = io::writeImage(flat, path, opt, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Exporter"), tr("Échec de l'exportation :\n%1").arg(err));
        return;
    }
    rememberDir(path);
    showMessage(tr("Image exportée : %1 (%2 Ko)").arg(QDir::toNativeSeparators(path)).arg(QFileInfo(path).size() / 1024));
}

bool PhotoPage::confirmClose(Editor *e)
{
    if (!e || !e->isModified())
        return true;
    const auto r = QMessageBox::question(this, tr("Fermer"),
                                         tr("« %1 » a été modifié. Enregistrer les changements ?").arg(e->displayName()),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel)
        return false;
    if (r == QMessageBox::Save)
        return save(e, false);
    return true;
}

bool PhotoPage::closeDocument(int index)
{
    if (index < 0 || index >= m_editors.size())
        return true;
    Editor *e = m_editors[index];
    m_tabs->setCurrentIndex(index);
    if (!confirmClose(e))
        return false;
    m_editors.removeAt(index);
    {
        const QSignalBlocker block(m_tabs);
        m_tabs->removeTab(index);
    }
    setCurrentIndex(m_tabs->currentIndex());
    delete e;
    return true;
}

bool PhotoPage::closeAll()
{
    while (!m_editors.isEmpty())
        if (!closeDocument(m_editors.size() - 1))
            return false;
    return true;
}

void PhotoPage::addRecent(const QString &path)
{
    QSettings st;
    QStringList list = st.value(QStringLiteral("photo/recent")).toStringList();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > kMaxRecent)
        list.removeLast();
    st.setValue(QStringLiteral("photo/recent"), list);
    rebuildRecent();
}

void PhotoPage::rebuildRecent()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();
    const QStringList list = QSettings().value(QStringLiteral("photo/recent")).toStringList();
    for (const QString &p : list) {
        auto *a = m_recentMenu->addAction(QFileInfo(p).fileName());
        a->setToolTip(QDir::toNativeSeparators(p));
        connect(a, &QAction::triggered, this, [this, p] { openPath(p); });
    }
    if (list.isEmpty()) {
        m_recentMenu->addAction(tr("(aucun)"))->setEnabled(false);
    } else {
        m_recentMenu->addSeparator();
        connect(m_recentMenu->addAction(tr("Effacer la liste")), &QAction::triggered, this, [this] {
            QSettings().remove(QStringLiteral("photo/recent"));
            rebuildRecent();
        });
    }
}

// ---------------------------------------------------------------------------
// Réglages, filtres, dialogues
// ---------------------------------------------------------------------------

void PhotoPage::runAdjustment(const QString &key)
{
    Editor *e = current();
    if (!e)
        return;
    QString why;
    if (!e->canFilterActive(&why)) {
        showMessage(why);
        return;
    }
    // Réglages sans paramètre (négatif) : application directe.
    if (adjustmentParams(key).isEmpty()) {
        e->applyAdjustmentNow(makeAdjustment(key));
        return;
    }
    OperationDialog d(e, QStringLiteral("adjustment"), key, this);
    d.exec();
}

void PhotoPage::runFilter(const QString &key)
{
    Editor *e = current();
    if (!e)
        return;
    QString why;
    if (!e->canFilterActive(&why)) {
        showMessage(why);
        return;
    }
    m_lastFilter = key;
    if (filterIsInstant(key)) {
        e->applyFilterNow(key, {});
        return;
    }
    OperationDialog d(e, QStringLiteral("filter"), key, this);
    d.exec();
}

void PhotoPage::lastFilter()
{
    if (m_lastFilter.isEmpty()) {
        showMessage(tr("Aucun filtre appliqué pour l'instant."));
        return;
    }
    Editor *e = current();
    if (!e)
        return;
    const QVariantMap params = QSettings().value(QStringLiteral("photo/filter/") + m_lastFilter).toMap();
    e->applyFilterNow(m_lastFilter, params.isEmpty() ? defaultsOf(filterParams(m_lastFilter)) : params);
}

void PhotoPage::resizeImage(bool canvasMode)
{
    Editor *e = current();
    if (!e)
        return;
    ResizeDialog d(e->doc().size, canvasMode, this);
    if (d.exec() != QDialog::Accepted || d.newSize() == e->doc().size)
        return;
    if (canvasMode)
        e->resizeCanvas(d.newSize(), d.anchor(), d.extension());
    else
        e->resizeImage(d.newSize(), d.smooth());
}

void PhotoPage::openStyle(const QString &id, int effect)
{
    Editor *e = current();
    if (!e || id.isEmpty())
        return;
    const Layer *l = e->doc().find(id);
    if (!l || l->type == LayerType::Adjustment) {
        showMessage(tr("Les styles ne s'appliquent pas aux calques de réglage."));
        return;
    }
    LayerStyleDialog d(e, id, effect, this);
    d.exec();
}

void PhotoPage::cycleTool(const QString &letter)
{
    QVector<ToolKind> kinds;
    for (const ToolInfo &t : toolInfos())
        if (t.shortcut == letter)
            kinds << t.kind;
    if (kinds.isEmpty())
        return;
    const int at = kinds.indexOf(m_ws->tool());
    m_ws->setTool(at < 0 ? kinds.first() : kinds[(at + 1) % kinds.size()]);
}

void PhotoPage::changeBrushSize(int direction)
{
    ToolSettings &s = m_ws->settings();
    const int step = s.size < 10 ? 1 : s.size < 50 ? 5 : s.size < 200 ? 10 : 25;
    s.size = std::clamp(s.size + direction * step, 1, 2500);
    m_ws->settingsEdited();
    showMessage(tr("Taille de l'outil : %1 px").arg(s.size));
}

// ---------------------------------------------------------------------------
// Glisser-déposer sur la page (hors canevas)
// ---------------------------------------------------------------------------

void PhotoPage::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls() || e->mimeData()->hasImage())
        e->acceptProposedAction();
}

void PhotoPage::dropEvent(QDropEvent *e)
{
    if (e->mimeData()->hasImage() && !e->mimeData()->hasUrls()) {
        const QImage img = qvariant_cast<QImage>(e->mimeData()->imageData());
        if (!img.isNull())
            addDocument(documentFromImage(img, tr("Arrière-plan")), {}, tr("Image déposée"));
        return;
    }
    QStringList files;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    openFiles(files);
}

} // namespace mt::photo
