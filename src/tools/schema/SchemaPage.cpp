#include "tools/schema/SchemaPage.h"

#include "core/AppEvents.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/schema/Export.h"
#include "tools/schema/Panels.h"
#include "tools/schema/Scene.h"
#include "tools/schema/View.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsItem>
#include <QRegularExpression>
#include <cmath>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QGridLayout>
#include <QColorDialog>

namespace mt::schema {

namespace {

const QColor kAccent(0xF5, 0x9E, 0x0B);

QString lastDir()
{
    return QSettings().value(QStringLiteral("schema/lastDir"), QDir::homePath()).toString();
}

void rememberDir(const QString &file)
{
    QSettings().setValue(QStringLiteral("schema/lastDir"), QFileInfo(file).absolutePath());
}

QFrame *panelFrame(QWidget *content)
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("SchemaPanel"));
    auto *l = new QVBoxLayout(f);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(content);
    return f;
}

QPushButton *menuButton(const QString &text, const QString &icon, QMenu *menu, bool primary = false)
{
    auto *b = ui::button(text, icon, primary);
    b->setMenu(menu);
    return b;
}

Style sceneStyleForTheme()
{
    return theme::isDark() ? Style::darkStyle() : Style::lightStyle();
}

} // namespace

SchemaPage::SchemaPage(QWidget *parent) : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    setStyleSheet(QStringLiteral("#SchemaPanel { background: %1; border: 1px solid %2; border-radius: 12px; }"
                                 "#SchemaCanvas { border: 1px solid %2; border-radius: 12px; }"
                                 "#SchemaStatus, #SchemaZoom { color: %3; }"
                                 "#SchemaMessage { color: %4; font-weight: 600; }")
                      .arg(theme::surface.name(), theme::border.name(), theme::textMuted.name(),
                           theme::accentAlt.name()));

    m_scene = new Scene(this);
    m_scene->setStyle(sceneStyleForTheme());

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 12);
    root->setSpacing(10);

    // ----- En-tête : fichier, historique, export -----
    QHBoxLayout *header =
        ui::pageHeader(QStringLiteral("schema/schema"), kAccent, tr("Plan de feu et régie"),
                       tr("Dessinez vos synoptiques de régie vidéo et vos plans de feu, câblés et légendés."),
                       &m_subtitle);

    auto *newMenu = new QMenu(this);
    newMenu->addAction(icons::icon(QStringLiteral("schema/monitor")), tr("Synoptique de régie vidéo"), this,
                       [this] { if (confirmDiscard()) newDocument(Mode::Video); });
    newMenu->addAction(icons::icon(QStringLiteral("schema/bulb")), tr("Plan de feu"), this,
                       [this] { if (confirmDiscard()) newDocument(Mode::Lighting); });
    newMenu->addSeparator();
    newMenu->addAction(tr("Exemple : régie multicaméra"), this,
                       [this] { if (confirmDiscard()) newDocument(Mode::Video, true); });
    newMenu->addAction(tr("Exemple : plan de feu de théâtre"), this,
                       [this] { if (confirmDiscard()) newDocument(Mode::Lighting, true); });
    auto *newButton = menuButton(tr("Nouveau"), QStringLiteral("file-plus"), newMenu);
    auto *openButton = ui::iconButton(QStringLiteral("folder"), tr("Ouvrir un schéma (Ctrl+O)"));
    auto *saveButton = ui::iconButton(QStringLiteral("save"), tr("Enregistrer (Ctrl+S)"));
    m_undo = ui::iconButton(QStringLiteral("undo"), tr("Annuler (Ctrl+Z)"));
    m_redo = ui::iconButton(QStringLiteral("redo"), tr("Rétablir (Ctrl+Y)"));

    auto *exportMenu = new QMenu(this);
    exportMenu->addAction(tr("Image PNG (haute définition)…"), this, [this] { exportDialog(QStringLiteral("png")); });
    exportMenu->addAction(tr("Dessin vectoriel SVG…"), this, [this] { exportDialog(QStringLiteral("svg")); });
    exportMenu->addAction(tr("Document PDF (A3)…"), this, [this] { exportDialog(QStringLiteral("pdf")); });
    exportMenu->addSeparator();
    QAction *darkExport = exportMenu->addAction(tr("Exporter sur fond sombre"));
    darkExport->setCheckable(true);
    connect(darkExport, &QAction::toggled, this, [this](bool on) { m_darkExport = on; });
    auto *exportButton = menuButton(tr("Exporter"), QStringLiteral("download"), exportMenu, true);

    header->addWidget(newButton, 0, Qt::AlignVCenter);
    header->addWidget(openButton, 0, Qt::AlignVCenter);
    header->addWidget(saveButton, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(m_undo, 0, Qt::AlignVCenter);
    header->addWidget(m_redo, 0, Qt::AlignVCenter);
    header->addSpacing(8);
    header->addWidget(exportButton, 0, Qt::AlignVCenter);
    root->addLayout(header);

    connect(openButton, &QPushButton::clicked, this, &SchemaPage::openDialog);
    connect(saveButton, &QPushButton::clicked, this, [this] { save(false); });
    connect(m_undo, &QPushButton::clicked, m_scene, &Scene::undo);
    connect(m_redo, &QPushButton::clicked, m_scene, &Scene::redo);

    // ----- Barre d'outils du canevas -----
    auto *bar = new QHBoxLayout;
    bar->setSpacing(6);
    auto *addMenu = new QMenu(this);
    addMenu->addAction(icons::icon(QStringLiteral("type")), tr("Texte"), this,
                       [this] { m_scene->addNote(NoteKind::Text, m_view->centerScene()); m_inspector->focusText(); });
    addMenu->addAction(tr("Zone (plateau, régie, car…)"), this,
                       [this] { m_scene->addNote(NoteKind::Zone, m_view->centerScene() - QPointF(200, 130)); });
    addMenu->addAction(tr("Légende"), this, [this] { m_scene->addNote(NoteKind::Legend, m_view->centerScene()); });
    addMenu->addAction(tr("Cartouche"), this, [this] { m_scene->addNote(NoteKind::TitleBlock, m_view->centerScene()); });
    bar->addWidget(menuButton(tr("Annoter"), QStringLiteral("plus"), addMenu));

    // Câbles de couleur libres : outil de tracé, couleur et épaisseur.
    m_lineButton = ui::button(tr("Tracer un câble"), QStringLiteral("pen"));
    m_lineButton->setCheckable(true);
    m_lineButton->setToolTip(tr("Glissez d'un appareil à un autre pour tracer un câble de couleur (L). "
                                "Échap pour terminer."));
    connect(m_lineButton, &QPushButton::toggled, m_scene, &Scene::setLineTool);
    connect(m_scene, &Scene::lineToolChanged, m_lineButton, [this](bool on) {
        const QSignalBlocker block(m_lineButton);
        m_lineButton->setChecked(on);
        if (on)
            m_view->setFocus();
    });
    bar->addWidget(m_lineButton);

    auto *lineMenu = new QMenu(this);
    {
        auto *box = new QWidget;
        auto *v = new QVBoxLayout(box);
        v->setContentsMargins(10, 8, 10, 8);
        v->setSpacing(8);
        auto *g = new QGridLayout;
        g->setSpacing(5);
        const auto colors = Scene::linePalette();
        for (int i = 0; i < colors.size(); ++i) {
            const QColor c = colors[i];
            auto *b = new QPushButton;
            b->setFixedSize(24, 24);
            b->setToolTip(c.name());
            b->setStyleSheet(QStringLiteral("QPushButton { background: %1; border-radius: 12px; "
                                            "border: 1px solid rgba(128,128,128,0.7); padding: 0; min-height: 0; }")
                                 .arg(c.name()));
            connect(b, &QPushButton::clicked, this, [this, c, lineMenu] {
                m_scene->setLineColor(c);
                // Applique aussi la couleur aux traits sélectionnés.
                bool changed = false;
                for (const auto &u : m_scene->selectedCables())
                    if (Cable *cab = m_scene->doc().cable(u); cab && cab->isSimple()) {
                        cab->color = c;
                        m_scene->refreshCable(u);
                        changed = true;
                    }
                if (changed) {
                    m_scene->commit();
                    m_inspector->scheduleRefresh();
                }
                updateLineColorButton();
                lineMenu->close();
                if (!m_scene->lineTool() && !changed)
                    m_scene->setLineTool(true);
            });
            g->addWidget(b, i / 6, i % 6);
        }
        v->addLayout(g);
        auto *other = new QPushButton(tr("Autre couleur…"));
        connect(other, &QPushButton::clicked, this, [this, lineMenu] {
            lineMenu->close();
            const QColor c = QColorDialog::getColor(m_scene->lineColor(), this, tr("Couleur des câbles"));
            if (c.isValid()) {
                m_scene->setLineColor(c);
                updateLineColorButton();
            }
        });
        v->addWidget(other);
        auto *widths = new QHBoxLayout;
        widths->setSpacing(4);
        const QList<QPair<QString, double>> sizes = {{tr("Fin"), 2}, {tr("Moyen"), 3}, {tr("Épais"), 5}};
        for (const auto &sz : sizes) {
            auto *b = new QPushButton(sz.first);
            const double w = sz.second;
            connect(b, &QPushButton::clicked, this, [this, w, lineMenu] {
                m_scene->setLineWidth(w);
                updateLineColorButton();
                lineMenu->close();
            });
            widths->addWidget(b);
        }
        v->addLayout(widths);
        auto *wa = new QWidgetAction(lineMenu);
        wa->setDefaultWidget(box);
        lineMenu->addAction(wa);
    }
    m_lineColorButton = new QPushButton;
    m_lineColorButton->setMenu(lineMenu);
    m_lineColorButton->setToolTip(tr("Couleur et épaisseur des câbles tracés"));
    bar->addWidget(m_lineColorButton);
    {
        QSettings st;
        const QColor saved(st.value(QStringLiteral("schema/lineColor")).toString());
        if (saved.isValid())
            m_scene->setLineColor(saved);
        m_scene->setLineWidth(std::clamp(st.value(QStringLiteral("schema/lineWidth"), 3.0).toDouble(), 1.0, 12.0));
    }
    updateLineColorButton();

    m_detailedButton = ui::button(tr("Ports"), QStringLiteral("schema/plug"));
    m_detailedButton->setCheckable(true);
    m_detailedButton->setToolTip(tr("Vue détaillée : affiche les appareils en boîtiers avec leurs entrées et sorties, "
                                    "au lieu des photos"));
    connect(m_detailedButton, &QPushButton::toggled, this, [this](bool on) {
        if (on != m_scene->doc().detailedView)
            m_scene->setDetailedView(on);
    });
    bar->addWidget(m_detailedButton);

    auto *alignMenu = new QMenu(this);
    alignMenu->addAction(tr("Aligner à gauche"), this, [this] { m_scene->align(Align::Left); });
    alignMenu->addAction(tr("Centrer horizontalement"), this, [this] { m_scene->align(Align::HCenter); });
    alignMenu->addAction(tr("Aligner à droite"), this, [this] { m_scene->align(Align::Right); });
    alignMenu->addSeparator();
    alignMenu->addAction(tr("Aligner en haut"), this, [this] { m_scene->align(Align::Top); });
    alignMenu->addAction(tr("Centrer verticalement"), this, [this] { m_scene->align(Align::VCenter); });
    alignMenu->addAction(tr("Aligner en bas"), this, [this] { m_scene->align(Align::Bottom); });
    alignMenu->addSeparator();
    alignMenu->addAction(tr("Répartir horizontalement"), this, [this] { m_scene->distribute(Qt::Horizontal); });
    alignMenu->addAction(tr("Répartir verticalement"), this, [this] { m_scene->distribute(Qt::Vertical); });
    bar->addWidget(menuButton(tr("Aligner"), QStringLiteral("schema/align"), alignMenu));

    auto *rotate = ui::button(tr("Pivoter"), QStringLiteral("schema/rotate"));
    rotate->setToolTip(tr("Pivote les projecteurs et structures sélectionnés de 15° (R, Maj+R dans l'autre sens)"));
    connect(rotate, &QPushButton::clicked, this, [this] { m_scene->rotateSelection(15); });
    bar->addWidget(rotate);

    m_numberButton = ui::button(tr("Numéroter"), QStringLiteral("schema/hash"));
    m_numberButton->setToolTip(tr("Numérote les circuits de la face au lointain, de jardin à cour"));
    connect(m_numberButton, &QPushButton::clicked, m_scene, &Scene::autoNumber);
    bar->addWidget(m_numberButton);
    m_addressButton = ui::button(tr("Adresser"), QStringLiteral("schema/plug"));
    m_addressButton->setToolTip(tr("Attribue les adresses DMX dans l'ordre des circuits, sans chevauchement"));
    connect(m_addressButton, &QPushButton::clicked, m_scene, &Scene::autoAddress);
    bar->addWidget(m_addressButton);

    bar->addStretch(1);
    m_message = new QLabel;
    m_message->setObjectName(QStringLiteral("SchemaMessage"));
    bar->addWidget(m_message);
    bar->addSpacing(10);

    auto *grid = ui::iconButton(QStringLiteral("schema/grid"), tr("Afficher la grille"));
    grid->setCheckable(true);
    grid->setChecked(true);
    connect(grid, &QPushButton::toggled, m_scene, &Scene::setShowGrid);
    bar->addWidget(grid);
    auto *zoomOut = ui::iconButton(QStringLiteral("zoom-out"), tr("Zoom arrière (Ctrl+molette)"));
    m_zoomLabel = new QLabel(QStringLiteral("100 %"));
    m_zoomLabel->setObjectName(QStringLiteral("SchemaZoom"));
    m_zoomLabel->setMinimumWidth(48);
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    auto *zoomIn = ui::iconButton(QStringLiteral("zoom-in"), tr("Zoom avant (Ctrl+molette)"));
    auto *fit = ui::iconButton(QStringLiteral("schema/fit"), tr("Tout afficher (Ctrl+0)"));
    bar->addWidget(zoomOut);
    bar->addWidget(m_zoomLabel);
    bar->addWidget(zoomIn);
    bar->addWidget(fit);
    root->addLayout(bar);

    // ----- Corps : bibliothèque | canevas | inspecteur -----
    m_library = new LibraryPanel;
    m_view = new View(m_scene);
    m_view->setObjectName(QStringLiteral("SchemaCanvas"));
    m_inspector = new Inspector(m_scene);
    auto *split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(10);
    auto *libFrame = panelFrame(m_library);
    libFrame->setMinimumWidth(230);
    auto *inspFrame = panelFrame(m_inspector);
    inspFrame->setMinimumWidth(260);
    split->addWidget(libFrame);
    split->addWidget(m_view);
    split->addWidget(inspFrame);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setSizes({280, 900, 300});
    root->addWidget(split, 1);

    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("SchemaStatus"));
    root->addWidget(m_status);

    connect(zoomOut, &QPushButton::clicked, m_view, [this] { m_view->zoomBy(1 / 1.25); });
    connect(zoomIn, &QPushButton::clicked, m_view, [this] { m_view->zoomBy(1.25); });
    connect(fit, &QPushButton::clicked, m_view, &View::fitAll);
    connect(m_view, &View::zoomChanged, this,
            [this](double z) { m_zoomLabel->setText(QStringLiteral("%1 %").arg(int(std::round(z * 100)))); });
    connect(m_library, &LibraryPanel::templateActivated, this, [this](const QString &id) {
        m_scene->addFromTemplate(id, m_view->centerScene());
        m_view->setFocus();
    });
    connect(m_scene, &QGraphicsScene::selectionChanged, m_inspector, &Inspector::scheduleRefresh);
    connect(m_scene, &Scene::documentChanged, this, &SchemaPage::documentChanged);
    connect(m_scene, &Scene::historyChanged, this, [this] {
        m_undo->setEnabled(m_scene->canUndo());
        m_redo->setEnabled(m_scene->canRedo());
        updateStatus();
    });
    connect(m_scene, &Scene::message, this, &SchemaPage::showMessage);
    connect(m_scene, &Scene::editRequested, this, [this] { m_inspector->focusText(); });
    connect(AppEvents::instance(), &AppEvents::appearanceChanged, this, [this] {
        Style s = sceneStyleForTheme();
        s.showAddresses = m_scene->style().showAddresses;
        s.showGels = m_scene->style().showGels;
        s.showCableLabels = m_scene->style().showCableLabels;
        m_scene->setStyle(s);
        m_library->setMode(m_mode);
    });

    // ----- Raccourcis -----
    auto addShortcut = [this](QWidget *on, const QKeySequence &seq, auto fn) {
        auto *a = new QAction(on);
        a->setShortcut(seq);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, fn);
        on->addAction(a);
    };
    addShortcut(this, QKeySequence::Open, [this] { openDialog(); });
    addShortcut(this, QKeySequence::Save, [this] { save(false); });
    addShortcut(this, QKeySequence::SaveAs, [this] { save(true); });
    addShortcut(this, QKeySequence::Undo, [this] { m_scene->undo(); });
    addShortcut(this, QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { m_scene->redo(); });
    addShortcut(this, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), [this] { m_scene->redo(); });
    addShortcut(this, QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_view->fitAll(); });
    addShortcut(this, QKeySequence::ZoomIn, [this] { m_view->zoomBy(1.25); });
    addShortcut(this, QKeySequence::ZoomOut, [this] { m_view->zoomBy(1 / 1.25); });
    addShortcut(m_view, QKeySequence::Copy, [this] { m_scene->copySelection(); });
    addShortcut(m_view, QKeySequence::Cut, [this] {
        m_scene->copySelection();
        m_scene->deleteSelection();
    });
    addShortcut(m_view, QKeySequence::Paste, [this] {
        const QPointF at = m_view->mapToScene(m_view->mapFromGlobal(QCursor::pos()));
        m_scene->paste(m_view->rect().contains(m_view->mapFromGlobal(QCursor::pos())) ? &at : nullptr);
    });
    addShortcut(m_view, QKeySequence(Qt::CTRL | Qt::Key_D), [this] { m_scene->duplicateSelection(); });
    addShortcut(m_view, QKeySequence(Qt::Key_L), [this] { m_scene->setLineTool(!m_scene->lineTool()); });
    addShortcut(m_view, QKeySequence::SelectAll, [this] {
        for (auto *it : m_scene->items())
            if (it->flags() & QGraphicsItem::ItemIsSelectable)
                it->setSelected(true);
    });

    m_messageTimer = new QTimer(this);
    m_messageTimer->setSingleShot(true);
    connect(m_messageTimer, &QTimer::timeout, m_message, &QLabel::clear);
    m_autosave = new QTimer(this);
    m_autosave->setSingleShot(true);
    m_autosave->setInterval(1500);
    connect(m_autosave, &QTimer::timeout, this, &SchemaPage::autosave);

    // Reprend le dernier schéma (sauvegarde automatique), sinon l'exemple de régie.
    bool restored = false;
    if (QFileInfo::exists(autosavePath())) {
        if (auto d = Document::load(autosavePath())) {
            m_scene->setDocument(*d);
            m_path = QSettings().value(QStringLiteral("schema/currentPath")).toString();
            m_scene->setModified(QSettings().value(QStringLiteral("schema/modified")).toBool());
            restored = true;
            // Première ouverture depuis l'arrivée de la vue photos : on y passe une fois.
            QSettings st;
            if (!st.value(QStringLiteral("schema/photoViewIntroduced")).toBool()) {
                st.setValue(QStringLiteral("schema/photoViewIntroduced"), true);
                if (m_scene->doc().mode == Mode::Video && m_scene->doc().detailedView) {
                    Document d2 = m_scene->doc();
                    d2.setDetailedView(false);
                    const bool modified = m_scene->isModified();
                    m_scene->setDocument(d2);
                    m_scene->setModified(modified);
                }
            }
        }
    }
    if (!restored)
        m_scene->setDocument(Document::example(Mode::Video));
    updateMode();
    m_inspector->refresh();
    updateStatus();
    QTimer::singleShot(0, m_view, &View::fitAll);
}

QString SchemaPage::autosavePath() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dir.isEmpty() ? QString() : dir + QStringLiteral("/schema/autosave.mtschema");
}

void SchemaPage::scheduleAutosave()
{
    m_autosave->start();
}

void SchemaPage::autosave()
{
    const QString path = autosavePath();
    if (path.isEmpty())
        return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    m_scene->doc().save(path);
    QSettings s;
    s.setValue(QStringLiteral("schema/currentPath"), m_path);
    s.setValue(QStringLiteral("schema/modified"), m_scene->isModified());
}

void SchemaPage::updateLineColorButton()
{
    const qreal dpr = devicePixelRatioF();
    QPixmap pm(QSize(34, 18) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(m_scene->lineColor(), std::min(8.0, m_scene->lineWidth() + 1), Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(5, 9), QPointF(29, 9));
    p.end();
    m_lineColorButton->setIcon(QIcon(pm));
    m_lineColorButton->setIconSize(QSize(34, 18));
    QSettings st;
    st.setValue(QStringLiteral("schema/lineColor"), m_scene->lineColor().name());
    st.setValue(QStringLiteral("schema/lineWidth"), m_scene->lineWidth());
}

void SchemaPage::documentChanged()
{
    {
        const QSignalBlocker block(m_detailedButton);
        m_detailedButton->setChecked(m_scene->doc().detailedView);
    }
    if (m_scene->doc().mode != m_mode)
        updateMode();
    updateStatus();
    scheduleAutosave();
}

void SchemaPage::updateMode()
{
    m_mode = m_scene->doc().mode;
    m_library->setMode(m_mode);
    const bool lighting = m_mode == Mode::Lighting;
    m_numberButton->setVisible(lighting);
    m_addressButton->setVisible(lighting);
    m_detailedButton->setVisible(!lighting);
    m_detailedButton->setChecked(m_scene->doc().detailedView);
    m_undo->setEnabled(m_scene->canUndo());
    m_redo->setEnabled(m_scene->canRedo());
}

void SchemaPage::updateStatus()
{
    const Document &d = m_scene->doc();
    int devices = 0;
    for (const auto &e : d.elements)
        if (e.tmpl() && e.tmpl()->kind == Kind::Device)
            ++devices;
    QStringList parts;
    parts << (m_path.isEmpty() ? tr("Schéma non enregistré") : QFileInfo(m_path).fileName())
                 + (m_scene->isModified() ? tr(" (modifié)") : QString());
    if (d.mode == Mode::Lighting)
        parts << tr("%n projecteur(s)", nullptr, d.fixtureCount())
              << QStringLiteral("%1 kW").arg(d.totalPower() / 1000.0, 0, 'f', 1);
    if (d.mode == Mode::Video || devices > 0)
        parts << tr("%n appareil(s)", nullptr, devices) << tr("%n câble(s)", nullptr, int(d.cables.size()));
    const int warnings = int(d.checks().size());
    if (warnings)
        parts << tr("%n avertissement(s)", nullptr, warnings);
    m_status->setText(parts.join(QStringLiteral("  ·  ")));
}

void SchemaPage::showMessage(const QString &text)
{
    m_message->setText(text);
    m_messageTimer->start(6000);
}

bool SchemaPage::confirmDiscard()
{
    if (!m_scene->isModified())
        return true;
    QMessageBox box(QMessageBox::Question, tr("Schéma modifié"),
                    tr("Enregistrer les modifications de « %1 » ?")
                        .arg(m_scene->doc().title.isEmpty() ? tr("Sans titre") : m_scene->doc().title),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(tr("Enregistrer"));
    box.button(QMessageBox::Discard)->setText(tr("Ne pas enregistrer"));
    box.button(QMessageBox::Cancel)->setText(tr("Annuler"));
    const int r = box.exec();
    if (r == QMessageBox::Cancel)
        return false;
    if (r == QMessageBox::Save)
        return save(false);
    return true;
}

void SchemaPage::newDocument(Mode mode, bool example)
{
    m_scene->setDocument(example ? Document::example(mode) : Document::blank(mode));
    m_path.clear();
    updateMode();
    m_inspector->refresh();
    updateStatus();
    scheduleAutosave();
    QTimer::singleShot(0, m_view, &View::fitAll);
}

bool SchemaPage::openFile(const QString &path)
{
    QString err;
    const auto d = Document::load(path, &err);
    if (!d) {
        QMessageBox::warning(this, tr("Ouverture impossible"), tr("Impossible d'ouvrir %1 :\n%2").arg(path, err));
        return false;
    }
    m_scene->setDocument(*d);
    m_path = path;
    rememberDir(path);
    updateMode();
    m_inspector->refresh();
    updateStatus();
    scheduleAutosave();
    QTimer::singleShot(0, m_view, &View::fitAll);
    return true;
}

void SchemaPage::openDialog()
{
    if (!confirmDiscard())
        return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Ouvrir un schéma"), lastDir(),
                                                      tr("Schémas Multitonic (*.mtschema)"));
    if (!path.isEmpty())
        openFile(path);
}

void SchemaPage::openFiles(const QStringList &files)
{
    for (const auto &f : files)
        if (f.endsWith(QStringLiteral(".mtschema"), Qt::CaseInsensitive)) {
            if (confirmDiscard())
                openFile(f);
            return;
        }
}

bool SchemaPage::saveTo(const QString &path)
{
    QString err;
    if (!m_scene->doc().save(path, &err)) {
        QMessageBox::warning(this, tr("Enregistrement impossible"), err);
        return false;
    }
    m_path = path;
    rememberDir(path);
    m_scene->setModified(false);
    autosave();
    showMessage(tr("Enregistré : %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool SchemaPage::save(bool saveAs)
{
    QString path = m_path;
    if (saveAs || path.isEmpty()) {
        const QString base = m_scene->doc().title.isEmpty() ? tr("Schéma") : m_scene->doc().title;
        QString safe = base;
        safe.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("-"));
        path = QFileDialog::getSaveFileName(this, tr("Enregistrer le schéma"),
                                            QDir(lastDir()).filePath(safe + QStringLiteral(".mtschema")),
                                            tr("Schémas Multitonic (*.mtschema)"));
        if (path.isEmpty())
            return false;
        if (!path.endsWith(QStringLiteral(".mtschema"), Qt::CaseInsensitive))
            path += QStringLiteral(".mtschema");
    }
    return saveTo(path);
}

bool SchemaPage::exportFile(const QString &path, bool light)
{
    ExportOptions o;
    o.light = light;
    QString err;
    if (!exportTo(m_scene, path, o, &err)) {
        QMessageBox::warning(this, tr("Export impossible"), err);
        return false;
    }
    showMessage(tr("Exporté : %1").arg(QFileInfo(path).fileName()));
    return true;
}

void SchemaPage::exportDialog(const QString &format)
{
    const QString base = m_scene->doc().title.isEmpty() ? tr("Schéma") : m_scene->doc().title;
    QString safe = base;
    safe.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("-"));
    const QString filter = format == QLatin1String("svg")   ? tr("Dessin SVG (*.svg)")
                           : format == QLatin1String("pdf") ? tr("Document PDF (*.pdf)")
                                                            : tr("Image PNG (*.png)");
    QString path = QFileDialog::getSaveFileName(this, tr("Exporter le schéma"),
                                                QDir(lastDir()).filePath(safe + QLatin1Char('.') + format), filter);
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1Char('.') + format, Qt::CaseInsensitive))
        path += QLatin1Char('.') + format;
    rememberDir(path);
    exportFile(path, !m_darkExport);
}

} // namespace mt::schema
