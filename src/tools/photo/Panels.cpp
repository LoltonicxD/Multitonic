#include "tools/photo/Panels.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/photo/Adjustments.h"
#include "tools/photo/Editor.h"
#include "tools/photo/LayerStyles.h"
#include "tools/photo/Widgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace mt::photo {

namespace {

constexpr int kIdRole = Qt::UserRole + 1;
constexpr int kMaskRole = Qt::UserRole + 2;
constexpr int kRowHeight = 50;

struct Zones
{
    QRect eye, thumb, mask, text;
};

Zones zonesFor(const QRect &r, bool hasMask)
{
    Zones z;
    const int cy = r.center().y();
    z.eye = QRect(r.left() + 4, cy - 10, 20, 20);
    z.thumb = QRect(r.left() + 30, cy - 19, 38, 38);
    z.mask = hasMask ? QRect(z.thumb.right() + 6, cy - 19, 38, 38) : QRect();
    const int textLeft = (hasMask ? z.mask.right() : z.thumb.right()) + 10;
    z.text = QRect(textLeft, r.top(), r.right() - textLeft - 4, r.height());
    return z;
}

QString typeLabel(const Layer &l)
{
    switch (l.type) {
    case LayerType::Pixel: return QObject::tr("Calque de pixels");
    case LayerType::Text: return QObject::tr("Texte");
    case LayerType::Shape: return shapeKindName(l.shape.kind);
    case LayerType::Fill: return QObject::tr("Remplissage");
    case LayerType::Adjustment: return adjustmentName(l.adjustment.kind);
    case LayerType::Group: return QObject::tr("Groupe · %n calque(s)", nullptr, int(l.children.size()));
    }
    return {};
}

QPixmap checker(const QSize &s)
{
    QPixmap pm(s);
    QPainter p(&pm);
    for (int y = 0; y < s.height(); y += 5)
        for (int x = 0; x < s.width(); x += 5)
            p.fillRect(x, y, 5, 5, ((x + y) / 5) % 2 ? QColor(0xCC, 0xCC, 0xCC) : Qt::white);
    return pm;
}

class LayerDelegate : public QStyledItemDelegate
{
public:
    explicit LayerDelegate(LayerTree *tree) : QStyledItemDelegate(tree), m_tree(tree) {}

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {200, kRowHeight}; }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        Editor *ed = m_tree->editor();
        if (!ed)
            return;
        const Layer *l = ed->doc().find(index.data(kIdRole).toString());
        if (!l)
            return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = opt.rect;
        const bool active = l->id == ed->doc().activeId;
        if (active) {
            QColor c = theme::accent;
            c.setAlpha(60);
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), 7, 7);
        } else if (opt.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(theme::surfaceRaised);
            p->drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), 7, 7);
        }
        if (l->tag.isValid()) {
            p->setPen(Qt::NoPen);
            p->setBrush(l->tag);
            p->drawRoundedRect(QRectF(r.left() + 1, r.top() + 6, 3, r.height() - 12), 1.5, 1.5);
        }
        const Zones z = zonesFor(r, l->hasMask());
        p->drawPixmap(z.eye, icons::pixmap(l->visible ? "photo/eye" : "photo/eye-off", l->visible ? theme::text : theme::textMuted, 20));
        // Vignette du contenu.
        auto drawThumb = [&](const QRect &box, const QPixmap &pm, bool selected) {
            p->drawPixmap(box, checker(box.size()));
            if (!pm.isNull()) {
                const QSize s = pm.size().scaled(box.size(), Qt::KeepAspectRatio);
                const QRect t(box.center() - QPoint(s.width() / 2, s.height() / 2), s);
                p->drawPixmap(t, pm);
            }
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(selected ? theme::accent : theme::border, selected ? 2 : 1));
            p->drawRoundedRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        };
        if (l->type == LayerType::Group || l->type == LayerType::Adjustment) {
            p->setPen(QPen(theme::border, 1));
            p->setBrush(theme::surfaceRaised);
            p->drawRoundedRect(QRectF(z.thumb).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            p->drawPixmap(z.thumb.adjusted(9, 9, -9, -9),
                          icons::pixmap(l->type == LayerType::Group ? "photo/folder" : "photo/adjust", theme::textMuted, 20));
            if (active && !ed->editingMask()) {
                p->setPen(QPen(theme::accent, 2));
                p->setBrush(Qt::NoBrush);
                p->drawRoundedRect(QRectF(z.thumb).adjusted(1, 1, -1, -1), 4, 4);
            }
        } else {
            drawThumb(z.thumb, index.data(Qt::DecorationRole).value<QPixmap>(), active && !ed->editingMask());
        }
        if (l->hasMask()) {
            drawThumb(z.mask, index.data(kMaskRole).value<QPixmap>(), active && ed->editingMask());
            if (!l->maskEnabled) {
                p->setPen(QPen(theme::danger, 2));
                p->drawLine(z.mask.topLeft() + QPoint(4, 4), z.mask.bottomRight() - QPoint(4, 4));
                p->drawLine(z.mask.topRight() + QPoint(-4, 4), z.mask.bottomLeft() + QPoint(4, -4));
            }
        }
        if (l->clipped) {
            p->setPen(QPen(theme::textMuted, 1.6));
            const QPoint a(z.thumb.left() - 5, z.thumb.top() + 4);
            p->drawLine(a, a + QPoint(0, 12));
            p->drawLine(a + QPoint(0, 12), a + QPoint(-3, 8));
            p->drawLine(a + QPoint(0, 12), a + QPoint(3, 8));
        }
        // Textes.
        QRect tr = z.text;
        int right = tr.right();
        QFont f = opt.font;
        if (l->style.any()) {
            const QRect fx(right - 18, r.center().y() - 9, 18, 18);
            p->drawPixmap(fx, icons::pixmap("photo/fx", theme::accentAlt, 18));
            right = fx.left() - 4;
        }
        if (l->locked || l->lockAlpha || l->lockPosition) {
            const QRect lk(right - 14, r.center().y() - 7, 14, 14);
            p->drawPixmap(lk, icons::pixmap("photo/lock", l->locked ? theme::text : theme::textMuted, 14));
            right = lk.left() - 4;
        }
        tr.setRight(right);
        f.setBold(active);
        p->setFont(f);
        p->setPen(l->visible ? theme::text : theme::textMuted);
        const QRect nameRect(tr.left(), r.top() + 7, tr.width(), r.height() / 2 - 5);
        p->drawText(nameRect, Qt::AlignLeft | Qt::AlignBottom, p->fontMetrics().elidedText(l->name, Qt::ElideRight, tr.width()));
        QFont small = opt.font;
        small.setPointSizeF(std::max(6.5, small.pointSizeF() - 1.5));
        p->setFont(small);
        p->setPen(theme::textMuted);
        QString sub = typeLabel(*l);
        if (l->blend != BlendMode::Normal && l->blend != BlendMode::PassThrough)
            sub += QStringLiteral(" · ") + blendModeName(l->blend);
        if (l->opacity < 0.999)
            sub += QStringLiteral(" · %1 %").arg(int(std::round(l->opacity * 100)));
        const QRect subRect(tr.left(), r.center().y() + 2, tr.width(), r.height() / 2 - 6);
        p->drawText(subRect, Qt::AlignLeft | Qt::AlignTop, QFontMetrics(small).elidedText(sub, Qt::ElideRight, tr.width()));
        p->restore();
    }

private:
    LayerTree *m_tree;
};

QToolButton *smallButton(const QString &icon, const QString &tip)
{
    auto *b = new QToolButton;
    b->setIcon(icons::icon(icon, theme::text));
    b->setIconSize(QSize(17, 17));
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoRaise(true);
    return b;
}

} // namespace

// ---------------------------------------------------------------------------
// LayerTree
// ---------------------------------------------------------------------------

LayerTree::LayerTree(QWidget *parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setColumnCount(1);
    setItemDelegate(new LayerDelegate(this));
    setIndentation(14);
    setRootIsDecorated(true);
    setUniformRowHeights(true);
    setDragDropMode(QAbstractItemView::InternalMove);
    setDefaultDropAction(Qt::MoveAction);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMouseTracking(true);
    setAnimated(true);
    setExpandsOnDoubleClick(false);
    setFocusPolicy(Qt::NoFocus);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
}

void LayerTree::mousePressEvent(QMouseEvent *e)
{
    QTreeWidgetItem *item = itemAt(e->position().toPoint());
    if (!item || !m_editor) {
        QTreeWidget::mousePressEvent(e);
        return;
    }
    const QString id = item->data(0, kIdRole).toString();
    const Layer *l = m_editor->doc().find(id);
    if (!l)
        return;
    const QRect r = visualItemRect(item);
    const Zones z = zonesFor(r, l->hasMask());
    const QPoint pos = e->position().toPoint();
    if (e->button() == Qt::LeftButton) {
        if (z.eye.adjusted(-3, -6, 3, 6).contains(pos)) {
            if (e->modifiers() & Qt::AltModifier)
                m_editor->soloLayer(id);
            else
                m_editor->setVisible(id, !l->visible);
            return;
        }
        if (z.thumb.contains(pos) && (e->modifiers() & Qt::ControlModifier)) {
            m_editor->selectLayerAlpha(id, (e->modifiers() & Qt::ShiftModifier) ? sel::Mode::Add : sel::Mode::Replace);
            return;
        }
        if (!z.mask.isNull() && z.mask.contains(pos)) {
            if (e->modifiers() & Qt::ShiftModifier) {
                m_editor->setActive(id);
                m_editor->toggleMaskEnabled();
                return;
            }
            m_editor->setActive(id);
            m_editor->setEditingMask(true);
            QTreeWidget::mousePressEvent(e);
            return;
        }
        m_editor->setActive(id);
        m_editor->setEditingMask(false);
    }
    QTreeWidget::mousePressEvent(e);
}

void LayerTree::mouseDoubleClickEvent(QMouseEvent *e)
{
    QTreeWidgetItem *item = itemAt(e->position().toPoint());
    if (!item || !m_editor)
        return;
    const QString id = item->data(0, kIdRole).toString();
    const Layer *l = m_editor->doc().find(id);
    if (!l)
        return;
    const Zones z = zonesFor(visualItemRect(item), l->hasMask());
    const QPoint pos = e->position().toPoint();
    if (z.text.contains(pos)) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Renommer le calque"), tr("Nom du calque :"), QLineEdit::Normal, l->name, &ok);
        if (ok)
            m_editor->rename(id, name);
        return;
    }
    if (z.thumb.contains(pos)) {
        if (l->type == LayerType::Group)
            item->setExpanded(!item->isExpanded());
        else if (l->type == LayerType::Pixel)
            emit styleRequested(id);
        else
            emit propertiesRequested();
    }
}

void LayerTree::dropEvent(QDropEvent *e)
{
    QTreeWidgetItem *moving = currentItem();
    const QString id = moving ? moving->data(0, kIdRole).toString() : QString();
    QTreeWidget::dropEvent(e);
    if (!m_editor || id.isEmpty())
        return;
    // Retrouve la nouvelle place de l'élément déplacé dans l'arbre.
    QTreeWidgetItem *found = nullptr;
    QTreeWidgetItemIterator it(this);
    while (*it) {
        if ((*it)->data(0, kIdRole).toString() == id) {
            found = *it;
            break;
        }
        ++it;
    }
    if (!found)
        return;
    QTreeWidgetItem *parent = found->parent();
    const int visual = parent ? parent->indexOfChild(found) : indexOfTopLevelItem(found);
    const int count = parent ? parent->childCount() : topLevelItemCount();
    const QString parentId = parent ? parent->data(0, kIdRole).toString() : QString();
    const QString editorParent = parentId;
    // L'arbre affiche le haut de la pile en premier : on inverse l'indice.
    QTimer::singleShot(0, m_editor, [ed = m_editor, id, editorParent, idx = count - 1 - visual] {
        if (ed)
            ed->moveLayer(id, editorParent, idx);
    });
}

QMenu *LayerTree::buildMenu(const QString &id)
{
    auto *menu = new QMenu(this);
    Editor *ed = m_editor;
    const Layer *l = ed->doc().find(id);
    if (!l)
        return menu;
    menu->addAction(tr("Propriétés du calque…"), this, [this] { emit propertiesRequested(); });
    menu->addAction(icons::icon("photo/fx", theme::text), tr("Options de fusion et styles…"), this, [this, id] { emit styleRequested(id); });
    menu->addSeparator();
    menu->addAction(tr("Dupliquer le calque"), ed, &Editor::duplicateLayer);
    menu->addAction(tr("Supprimer le calque"), ed, &Editor::deleteLayer);
    menu->addAction(tr("Renommer…"), this, [this, id] {
        bool ok = false;
        const Layer *ll = m_editor->doc().find(id);
        const QString name = QInputDialog::getText(this, tr("Renommer le calque"), tr("Nom du calque :"), QLineEdit::Normal,
                                                   ll ? ll->name : QString(), &ok);
        if (ok)
            m_editor->rename(id, name);
    });
    menu->addSeparator();
    menu->addAction(tr("Grouper"), ed, &Editor::groupActive);
    if (l->isGroup())
        menu->addAction(tr("Dissocier"), ed, &Editor::ungroup);
    menu->addAction(l->clipped ? tr("Annuler le masque d'écrêtage") : tr("Créer un masque d'écrêtage"), ed, &Editor::toggleClipping);
    if (l->isVector() || l->style.any())
        menu->addAction(tr("Pixelliser"), ed, &Editor::rasterizeActive);
    menu->addSeparator();
    if (l->hasMask()) {
        menu->addAction(l->maskEnabled ? tr("Désactiver le masque") : tr("Activer le masque"), ed, &Editor::toggleMaskEnabled);
        menu->addAction(tr("Inverser le masque"), ed, &Editor::invertMask);
        menu->addAction(tr("Appliquer le masque"), ed, &Editor::applyMask);
        menu->addAction(tr("Supprimer le masque"), ed, &Editor::deleteMask);
    } else {
        menu->addAction(tr("Ajouter un masque (tout afficher)"), ed, [ed] { ed->addMask(0); });
        menu->addAction(tr("Ajouter un masque (tout masquer)"), ed, [ed] { ed->addMask(1); });
    }
    menu->addSeparator();
    menu->addAction(tr("Copier le style"), ed, &Editor::copyStyle);
    auto *paste = menu->addAction(tr("Coller le style"), ed, &Editor::pasteStyle);
    paste->setEnabled(ed->hasCopiedStyle());
    menu->addAction(tr("Effacer le style"), ed, &Editor::clearStyle);
    menu->addSeparator();
    auto *colors = menu->addMenu(tr("Couleur d'étiquette"));
    const QVector<QPair<QString, QColor>> tags{{tr("Aucune"), QColor()}, {tr("Rouge"), QColor(0xF8, 0x71, 0x71)},
                                               {tr("Orange"), QColor(0xFB, 0x92, 0x3C)}, {tr("Jaune"), QColor(0xFA, 0xCC, 0x15)},
                                               {tr("Vert"), QColor(0x4A, 0xDE, 0x80)}, {tr("Bleu"), QColor(0x60, 0xA5, 0xFA)},
                                               {tr("Violet"), QColor(0xA7, 0x8B, 0xFA)}, {tr("Gris"), QColor(0x9C, 0xA3, 0xAF)}};
    for (const auto &[name, c] : tags) {
        QPixmap pm(12, 12);
        pm.fill(c.isValid() ? c : Qt::transparent);
        colors->addAction(QIcon(pm), name, ed, [ed, id, c = c] { ed->setTag(id, c); });
    }
    menu->addSeparator();
    menu->addAction(tr("Fusionner avec le calque inférieur"), ed, &Editor::mergeDown);
    menu->addAction(tr("Fusionner les calques visibles"), ed, &Editor::mergeVisible);
    menu->addAction(tr("Aplatir l'image"), ed, &Editor::flattenImage);
    return menu;
}

void LayerTree::contextMenuEvent(QContextMenuEvent *e)
{
    QTreeWidgetItem *item = itemAt(e->pos());
    if (!item || !m_editor)
        return;
    const QString id = item->data(0, kIdRole).toString();
    m_editor->setActive(id);
    QMenu *menu = buildMenu(id);
    menu->exec(e->globalPos());
    menu->deleteLater();
}

// ---------------------------------------------------------------------------
// LayersPanel
// ---------------------------------------------------------------------------

LayersPanel::LayersPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 10, 8);
    v->setSpacing(8);
    auto *title = ui::label(tr("Calques"), "SectionTitle");
    title->setStyleSheet(QStringLiteral("font-weight: 700;"));
    v->addWidget(title);

    auto *row1 = new QHBoxLayout;
    m_blend = new QComboBox;
    m_blend->setToolTip(tr("Mode de fusion du calque"));
    m_blend->setMaxVisibleItems(32);
    row1->addWidget(m_blend, 1);
    v->addLayout(row1);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    m_opacity = new SliderField(0, 100, 100, 0, QStringLiteral(" %"));
    m_fill = new SliderField(0, 100, 100, 0, QStringLiteral(" %"));
    grid->addWidget(new QLabel(tr("Opacité")), 0, 0);
    grid->addWidget(m_opacity, 0, 1);
    grid->addWidget(new QLabel(tr("Fond")), 1, 0);
    grid->addWidget(m_fill, 1, 1);
    v->addLayout(grid);

    auto *locks = new QHBoxLayout;
    locks->setSpacing(2);
    locks->addWidget(new QLabel(tr("Verrou :")));
    m_lockAlpha = smallButton("photo/gradient", tr("Verrouiller les pixels transparents"));
    m_lockPos = smallButton("photo/move", tr("Verrouiller la position"));
    m_lockAll = smallButton("photo/lock", tr("Tout verrouiller"));
    for (QToolButton *b : {m_lockAlpha, m_lockPos, m_lockAll}) {
        b->setCheckable(true);
        locks->addWidget(b);
    }
    locks->addStretch(1);
    v->addLayout(locks);

    m_tree = new LayerTree;
    v->addWidget(m_tree, 1);

    auto *bar = new QHBoxLayout;
    bar->setSpacing(2);
    auto *fx = smallButton("photo/fx", tr("Styles de calque"));
    auto *mask = smallButton("photo/mask", tr("Ajouter un masque de fusion"));
    auto *adj = smallButton("photo/adjust", tr("Nouveau calque de remplissage ou de réglage"));
    auto *group = smallButton("photo/folder", tr("Nouveau groupe"));
    auto *add = smallButton("file-plus", tr("Nouveau calque (Ctrl+Maj+N)"));
    auto *del = smallButton("trash", tr("Supprimer le calque"));
    fx->setPopupMode(QToolButton::InstantPopup);
    adj->setPopupMode(QToolButton::InstantPopup);
    auto *fxMenu = new QMenu(fx);
    fx->setMenu(fxMenu);
    connect(fxMenu, &QMenu::aboutToShow, this, [this, fxMenu] {
        fxMenu->clear();
        if (!m_editor || !m_editor->active())
            return;
        const QString id = m_editor->active()->id;
        fxMenu->addAction(tr("Options de fusion et styles…"), this, [this, id] { emit styleRequested(id); });
        fxMenu->addSeparator();
        for (int i = 0; i < int(Effect::Count); ++i)
            fxMenu->addAction(effectName(Effect(i)) + QStringLiteral("…"), this, [this, id, i] {
                if (!m_editor)
                    return;
                Layer *l = m_editor->doc().find(id);
                if (!l)
                    return;
                LayerStyle st = l->style;
                enableEffect(st, Effect(i));
                m_editor->setStyle(id, st);
                emit styleRequested(id);
            });
        fxMenu->addSeparator();
        auto *presets = fxMenu->addMenu(tr("Styles prédéfinis"));
        for (const StylePreset &p : stylePresets())
            presets->addAction(p.name, this, [this, id, st = p.style] {
                if (m_editor)
                    m_editor->setStyle(id, st);
            });
        fxMenu->addAction(tr("Effacer le style"), m_editor.data(), &Editor::clearStyle);
    });
    auto *adjMenu = new QMenu(adj);
    adj->setMenu(adjMenu);
    connect(adjMenu, &QMenu::aboutToShow, this, [this, adjMenu] {
        adjMenu->clear();
        if (!m_editor)
            return;
        adjMenu->addAction(tr("Couleur unie…"), m_editor.data(), [e = m_editor] { e->addFillLayer(FillKind::Solid); });
        adjMenu->addAction(tr("Dégradé…"), m_editor.data(), [e = m_editor] { e->addFillLayer(FillKind::Gradient); });
        adjMenu->addAction(tr("Motif…"), m_editor.data(), [e = m_editor] { e->addFillLayer(FillKind::Pattern); });
        adjMenu->addSeparator();
        for (const AdjustmentInfo &a : adjustmentKinds())
            adjMenu->addAction(a.name + QStringLiteral("…"), m_editor.data(), [e = m_editor, k = a.key] { e->addAdjustmentLayer(k); });
    });
    for (QToolButton *b : {fx, mask, adj, group, add, del})
        bar->addWidget(b);
    bar->insertStretch(0, 1);
    v->addLayout(bar);

    connect(mask, &QToolButton::clicked, this, [this] {
        if (m_editor)
            m_editor->addMask(0);
    });
    connect(group, &QToolButton::clicked, this, [this] {
        if (m_editor)
            m_editor->newGroup();
    });
    connect(add, &QToolButton::clicked, this, [this] {
        if (m_editor)
            m_editor->newLayer();
    });
    connect(del, &QToolButton::clicked, this, [this] {
        if (m_editor)
            m_editor->deleteLayer();
    });
    connect(m_blend, &QComboBox::activated, this, [this](int i) {
        if (m_block || !m_editor)
            return;
        const QVariant v = m_blend->itemData(i);
        if (v.isValid())
            m_editor->setBlend(BlendMode(v.toInt()));
    });
    connect(m_opacity, &SliderField::valueChanged, this, [this](double v) {
        if (!m_block && m_editor)
            m_editor->setOpacity(v / 100.0);
    });
    connect(m_fill, &SliderField::valueChanged, this, [this](double v) {
        if (!m_block && m_editor)
            m_editor->setFillOpacity(v / 100.0);
    });
    connect(m_lockAlpha, &QToolButton::toggled, this, [this](bool on) {
        if (!m_block && m_editor && m_editor->active())
            m_editor->setLockAlpha(m_editor->active()->id, on);
    });
    connect(m_lockAll, &QToolButton::toggled, this, [this](bool on) {
        if (!m_block && m_editor && m_editor->active())
            m_editor->setLocked(m_editor->active()->id, on);
    });
    connect(m_lockPos, &QToolButton::toggled, this, [this](bool on) {
        if (m_block || !m_editor || !m_editor->active())
            return;
        Layer *l = m_editor->active();
        l->lockPosition = on;
        m_editor->commit(on ? tr("Verrouiller la position") : tr("Déverrouiller la position"));
        emit m_editor->layersChanged();
    });
    connect(m_tree, &LayerTree::styleRequested, this, &LayersPanel::styleRequested);
    connect(m_tree, &LayerTree::propertiesRequested, this, &LayersPanel::propertiesRequested);
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *it) {
        if (m_editor)
            if (Layer *l = m_editor->doc().find(it->data(0, kIdRole).toString()))
                l->expanded = true;
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *it) {
        if (m_editor)
            if (Layer *l = m_editor->doc().find(it->data(0, kIdRole).toString()))
                l->expanded = false;
    });
}

void LayersPanel::setEditor(Editor *editor)
{
    if (m_editor)
        disconnect(m_editor, nullptr, this, nullptr);
    m_editor = editor;
    m_tree->setEditor(editor);
    if (editor) {
        connect(editor, &Editor::layersChanged, this, &LayersPanel::rebuild);
        connect(editor, &Editor::activeChanged, this, [this] {
            syncControls();
            m_tree->viewport()->update();
        });
    }
    rebuild();
}

void LayersPanel::addItems(const QVector<Layer> &list, QTreeWidgetItem *parent)
{
    // Haut de la pile en premier.
    for (int i = int(list.size()) - 1; i >= 0; --i) {
        const Layer &l = list[i];
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        item->setData(0, kIdRole, l.id);
        item->setData(0, Qt::DisplayRole, l.name);
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
        if (l.isGroup())
            flags |= Qt::ItemIsDropEnabled;
        item->setFlags(flags);
        const QImage th = m_editor->thumbnail(l, 76);
        if (!th.isNull())
            item->setData(0, Qt::DecorationRole, QPixmap::fromImage(th));
        if (l.hasMask())
            item->setData(0, kMaskRole, QPixmap::fromImage(l.mask.scaled(76, 76, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        if (l.isGroup()) {
            addItems(l.children, item);
            item->setExpanded(l.expanded);
        }
        if (l.id == m_editor->doc().activeId)
            m_tree->setCurrentItem(item);
    }
}

void LayersPanel::rebuild()
{
    const int scroll = m_tree->verticalScrollBar() ? m_tree->verticalScrollBar()->value() : 0;
    m_tree->clear();
    if (m_editor) {
        m_tree->invisibleRootItem()->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
        addItems(m_editor->doc().layers, nullptr);
    }
    if (m_tree->verticalScrollBar())
        m_tree->verticalScrollBar()->setValue(scroll);
    syncControls();
}

void LayersPanel::syncControls()
{
    m_block = true;
    const Layer *l = m_editor ? m_editor->active() : nullptr;
    const bool group = l && l->isGroup();
    m_blend->clear();
    for (BlendMode m : blendModeMenu(group)) {
        if (m == BlendMode::Count)
            m_blend->insertSeparator(m_blend->count());
        else
            m_blend->addItem(blendModeName(m), int(m));
    }
    if (l) {
        m_blend->setCurrentIndex(std::max(0, m_blend->findData(int(l->blend))));
        m_opacity->setValue(std::round(l->opacity * 100));
        m_fill->setValue(std::round(l->fillOpacity * 100));
        m_lockAlpha->setChecked(l->lockAlpha);
        m_lockAll->setChecked(l->locked);
        m_lockPos->setChecked(l->lockPosition);
    }
    for (QWidget *w : std::initializer_list<QWidget *>{m_blend, m_opacity, m_fill, m_lockAlpha, m_lockAll, m_lockPos})
        w->setEnabled(l != nullptr);
    m_fill->setEnabled(l && !group && l->type != LayerType::Adjustment);
    m_block = false;
}

// ---------------------------------------------------------------------------
// PropertiesPanel
// ---------------------------------------------------------------------------

PropertiesPanel::PropertiesPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    v->addWidget(m_scroll);
}

void PropertiesPanel::setEditor(Editor *editor)
{
    if (m_editor)
        disconnect(m_editor, nullptr, this, nullptr);
    m_editor = editor;
    m_layerId.clear();
    if (editor) {
        connect(editor, &Editor::activeChanged, this, [this] {
            if (!m_editor)
                return;
            const Layer *l = m_editor->active();
            if (!l || l->id != m_layerId)
                rebuild();
        });
        connect(editor, &Editor::historyChanged, this, [this] {
            if (m_selfEdit == 0)
                rebuild();
        });
    }
    rebuild();
}

void PropertiesPanel::focusText()
{
    if (m_textEdit) {
        m_textEdit->setFocus();
        if (auto *t = qobject_cast<QPlainTextEdit *>(m_textEdit.data()))
            t->selectAll();
    }
}

void PropertiesPanel::rebuild()
{
    auto *content = new QWidget;
    content->setAutoFillBackground(false);
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(10, 10, 14, 10);
    v->setSpacing(10);
    const Layer *l = m_editor ? m_editor->active() : nullptr;
    m_layerId = l ? l->id : QString();
    if (!l) {
        v->addWidget(ui::label(tr("Aucun calque sélectionné."), "PageSubtitle"));
    } else {
        auto *title = ui::label(l->name, "SectionTitle");
        title->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 11pt;"));
        title->setWordWrap(true);
        v->addWidget(title);
        QWidget *body = nullptr;
        switch (l->type) {
        case LayerType::Text: body = buildText(*l); break;
        case LayerType::Shape: body = buildShape(*l); break;
        case LayerType::Fill: body = buildFill(*l); break;
        case LayerType::Adjustment: body = buildAdjustment(*l); break;
        case LayerType::Pixel: body = buildPixel(*l); break;
        case LayerType::Group: {
            auto *lbl = ui::label(tr("Groupe de %n calque(s). Le mode « Transfert » laisse chaque calque se fondre directement "
                                     "dans l'image ; un autre mode fusionne d'abord le groupe.", nullptr, int(l->children.size())),
                                  "PageSubtitle");
            lbl->setWordWrap(true);
            body = lbl;
            break;
        }
        }
        if (body)
            v->addWidget(body);
        addCommon(v, *l);
    }
    v->addStretch(1);
    m_scroll->setWidget(content);
}

void PropertiesPanel::addCommon(QVBoxLayout *v, const Layer &l)
{
    if (l.type != LayerType::Adjustment && l.type != LayerType::Group) {
        auto *fx = ui::button(l.style.any() ? tr("Modifier les effets (fx)…") : tr("Ajouter des effets (fx)…"), "photo/fx");
        const QString id = l.id;
        connect(fx, &QPushButton::clicked, this, [this, id] { emit styleRequested(id); });
        v->addWidget(fx);
    }
    if (l.hasMask()) {
        auto *t = ui::label(tr("Masque de fusion"), "SectionTitle");
        t->setStyleSheet(QStringLiteral("font-weight: 700; padding-top: 6px;"));
        v->addWidget(t);
        auto *row = new QGridLayout;
        auto *edit = ui::button(m_editor->editingMask() ? tr("Peindre le calque") : tr("Peindre le masque"), "photo/brush");
        auto *toggle = ui::button(l.maskEnabled ? tr("Désactiver") : tr("Activer"), "photo/eye");
        auto *invert = ui::button(tr("Inverser"), "photo/swap");
        auto *apply = ui::button(tr("Appliquer"), "check");
        auto *del = ui::button(tr("Supprimer"), "trash");
        row->addWidget(edit, 0, 0, 1, 2);
        row->addWidget(toggle, 1, 0);
        row->addWidget(invert, 1, 1);
        row->addWidget(apply, 2, 0);
        row->addWidget(del, 2, 1);
        v->addLayout(row);
        Editor *ed = m_editor;
        connect(edit, &QPushButton::clicked, ed, [ed] { ed->setEditingMask(!ed->editingMask()); });
        connect(toggle, &QPushButton::clicked, ed, &Editor::toggleMaskEnabled);
        connect(invert, &QPushButton::clicked, ed, &Editor::invertMask);
        connect(apply, &QPushButton::clicked, ed, &Editor::applyMask);
        connect(del, &QPushButton::clicked, ed, &Editor::deleteMask);
        auto *hint = ui::label(tr("Noir masque, blanc révèle : peignez en niveaux de gris dans le masque."), "PageSubtitle");
        hint->setWordWrap(true);
        v->addWidget(hint);
    }
}

QWidget *PropertiesPanel::buildPixel(const Layer &l)
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    const QRectF b = layerBounds(l, m_editor->doc().size);
    auto *info = ui::label(tr("Calque de pixels · %1 × %2 px · position %3, %4")
                               .arg(l.image.width()).arg(l.image.height()).arg(int(b.x())).arg(int(b.y())),
                           "PageSubtitle");
    info->setWordWrap(true);
    v->addWidget(info);
    auto *hint = ui::label(tr("Peignez avec les outils de gauche, ou appliquez un réglage (Image › Réglages) ou un filtre."),
                           "PageSubtitle");
    hint->setWordWrap(true);
    v->addWidget(hint);
    return w;
}

QWidget *PropertiesPanel::buildText(const Layer &l)
{
    auto *w = new QWidget;
    auto *grid = new QGridLayout(w);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    const QString id = l.id;
    auto edit = [this, id](const std::function<void(TextData &)> &fn, const QString &key = QStringLiteral("text")) {
        if (!m_editor)
            return;
        const Layer *cur = m_editor->doc().find(id);
        if (!cur)
            return;
        TextData t = cur->text;
        fn(t);
        ++m_selfEdit;
        m_editor->setText(id, t, key);
        --m_selfEdit;
    };
    auto *text = new QPlainTextEdit(l.text.text);
    text->setFixedHeight(80);
    m_textEdit = text;
    grid->addWidget(text, 0, 0, 1, 2);
    connect(text, &QPlainTextEdit::textChanged, this, [text, edit] { edit([&](TextData &t) { t.text = text->toPlainText(); }); });

    auto *font = new QFontComboBox;
    font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    font->setMinimumContentsLength(6);
    font->setCurrentFont(QFont(l.text.family));
    grid->addWidget(new QLabel(tr("Police")), 1, 0);
    grid->addWidget(font, 1, 1);
    connect(font, &QFontComboBox::currentFontChanged, this, [edit](const QFont &f) { edit([&](TextData &t) { t.family = f.family(); }, "font"); });

    auto *size = new SliderField(4, 1000, l.text.size, 0, QStringLiteral(" px"));
    grid->addWidget(new QLabel(tr("Taille")), 2, 0);
    grid->addWidget(size, 2, 1);
    connect(size, &SliderField::valueChanged, this, [edit](double v) { edit([&](TextData &t) { t.size = v; }, "size"); });

    auto *color = new ColorButton(l.text.color);
    grid->addWidget(new QLabel(tr("Couleur")), 3, 0);
    grid->addWidget(color, 3, 1, Qt::AlignLeft);
    connect(color, &ColorButton::colorChanged, this, [edit](const QColor &c) { edit([&](TextData &t) { t.color = c; }, "color"); });

    auto *styles = new QHBoxLayout;
    auto toggle = [&](const QString &label, bool on, const QString &tip, std::function<void(TextData &, bool)> fn) {
        auto *b = new QToolButton;
        b->setText(label);
        b->setCheckable(true);
        b->setChecked(on);
        b->setToolTip(tip);
        b->setFixedSize(30, 28);
        styles->addWidget(b);
        connect(b, &QToolButton::toggled, this, [edit, fn](bool v) { edit([&](TextData &t) { fn(t, v); }, "style"); });
        return b;
    };
    QFont bf;
    auto *bb = toggle(QStringLiteral("G"), l.text.bold, tr("Gras"), [](TextData &t, bool v) { t.bold = v; });
    bf.setBold(true);
    bb->setFont(bf);
    auto *ib = toggle(QStringLiteral("I"), l.text.italic, tr("Italique"), [](TextData &t, bool v) { t.italic = v; });
    QFont itf;
    itf.setItalic(true);
    ib->setFont(itf);
    auto *ub = toggle(QStringLiteral("S"), l.text.underline, tr("Souligné"), [](TextData &t, bool v) { t.underline = v; });
    QFont uf;
    uf.setUnderline(true);
    ub->setFont(uf);
    auto *sb = toggle(QStringLiteral("B"), l.text.strikeout, tr("Barré"), [](TextData &t, bool v) { t.strikeout = v; });
    QFont sf;
    sf.setStrikeOut(true);
    sb->setFont(sf);
    toggle(QStringLiteral("TT"), l.text.allCaps, tr("Capitales"), [](TextData &t, bool v) { t.allCaps = v; });
    styles->addStretch(1);
    grid->addLayout(styles, 4, 0, 1, 2);

    auto *align = new QComboBox;
    align->addItems({tr("Aligné à gauche"), tr("Centré"), tr("Aligné à droite")});
    align->setCurrentIndex(l.text.align);
    grid->addWidget(new QLabel(tr("Alignement")), 5, 0);
    grid->addWidget(align, 5, 1);
    connect(align, &QComboBox::currentIndexChanged, this, [edit](int i) { edit([&](TextData &t) { t.align = i; }, "align"); });

    auto *spacing = new SliderField(-50, 200, l.text.letterSpacing, 0, QStringLiteral(" px"));
    grid->addWidget(new QLabel(tr("Interlettrage")), 6, 0);
    grid->addWidget(spacing, 6, 1);
    connect(spacing, &SliderField::valueChanged, this, [edit](double v) { edit([&](TextData &t) { t.letterSpacing = v; }, "spacing"); });

    auto *line = new SliderField(0.5, 4, l.text.lineHeight, 2);
    grid->addWidget(new QLabel(tr("Interligne")), 7, 0);
    grid->addWidget(line, 7, 1);
    connect(line, &SliderField::valueChanged, this, [edit](double v) { edit([&](TextData &t) { t.lineHeight = v; }, "line"); });

    auto *box = new SliderField(0, 8000, l.text.boxWidth, 0, QStringLiteral(" px"));
    grid->addWidget(new QLabel(tr("Largeur du paragraphe")), 8, 0);
    grid->addWidget(box, 8, 1);
    connect(box, &SliderField::valueChanged, this, [edit](double v) { edit([&](TextData &t) { t.boxWidth = v; }, "box"); });

    auto *rot = new SliderField(-180, 180, l.text.rotation, 0, QStringLiteral("°"));
    grid->addWidget(new QLabel(tr("Rotation")), 9, 0);
    grid->addWidget(rot, 9, 1);
    connect(rot, &SliderField::valueChanged, this, [edit](double v) { edit([&](TextData &t) { t.rotation = v; }, "rot"); });

    auto *aa = new QCheckBox(tr("Lissage (anticrénelage)"));
    aa->setChecked(l.text.antialias);
    grid->addWidget(aa, 10, 0, 1, 2);
    connect(aa, &QCheckBox::toggled, this, [edit](bool on) { edit([&](TextData &t) { t.antialias = on; }, "aa"); });
    auto *hint = ui::label(tr("Déplacez le texte avec l'outil Déplacement (V), redimensionnez-le avec Ctrl+T."), "PageSubtitle");
    hint->setWordWrap(true);
    grid->addWidget(hint, 11, 0, 1, 2);
    return w;
}

QWidget *PropertiesPanel::buildShape(const Layer &l)
{
    auto *w = new QWidget;
    auto *grid = new QGridLayout(w);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    const QString id = l.id;
    auto edit = [this, id](const std::function<void(ShapeData &)> &fn, const QString &key) {
        if (!m_editor)
            return;
        const Layer *cur = m_editor->doc().find(id);
        if (!cur)
            return;
        ShapeData s = cur->shape;
        fn(s);
        ++m_selfEdit;
        m_editor->setShape(id, s, key);
        --m_selfEdit;
    };
    int row = 0;
    auto *kind = new QComboBox;
    for (int k = 0; k <= int(ShapeKind::Heart); ++k)
        kind->addItem(shapeKindName(ShapeKind(k)));
    kind->setCurrentIndex(int(l.shape.kind));
    grid->addWidget(new QLabel(tr("Forme")), row, 0);
    grid->addWidget(kind, row++, 1);
    connect(kind, &QComboBox::currentIndexChanged, this, [edit](int i) { edit([&](ShapeData &s) { s.kind = ShapeKind(i); }, "kind"); });

    auto *fill = new QCheckBox(tr("Remplissage"));
    fill->setChecked(l.shape.fill);
    auto *fillColor = new ColorButton(l.shape.fillColor);
    grid->addWidget(fill, row, 0);
    grid->addWidget(fillColor, row++, 1, Qt::AlignLeft);
    connect(fill, &QCheckBox::toggled, this, [edit](bool on) { edit([&](ShapeData &s) { s.fill = on; }, "fill"); });
    connect(fillColor, &ColorButton::colorChanged, this, [edit](const QColor &c) { edit([&](ShapeData &s) { s.fillColor = c; }, "fillc"); });

    auto *stroke = new QCheckBox(tr("Contour"));
    stroke->setChecked(l.shape.stroke);
    auto *strokeColor = new ColorButton(l.shape.strokeColor);
    grid->addWidget(stroke, row, 0);
    grid->addWidget(strokeColor, row++, 1, Qt::AlignLeft);
    connect(stroke, &QCheckBox::toggled, this, [edit](bool on) { edit([&](ShapeData &s) { s.stroke = on; }, "stroke"); });
    connect(strokeColor, &ColorButton::colorChanged, this, [edit](const QColor &c) { edit([&](ShapeData &s) { s.strokeColor = c; }, "strokec"); });

    auto *width = new SliderField(0.5, 200, l.shape.strokeWidth, 1, QStringLiteral(" px"));
    grid->addWidget(new QLabel(tr("Épaisseur")), row, 0);
    grid->addWidget(width, row++, 1);
    connect(width, &SliderField::valueChanged, this, [edit](double v) { edit([&](ShapeData &s) { s.strokeWidth = v; }, "width"); });

    auto *dash = new QComboBox;
    dash->addItems({tr("Trait plein"), tr("Tirets"), tr("Pointillés")});
    dash->setCurrentIndex(l.shape.dash);
    grid->addWidget(new QLabel(tr("Style du trait")), row, 0);
    grid->addWidget(dash, row++, 1);
    connect(dash, &QComboBox::currentIndexChanged, this, [edit](int i) { edit([&](ShapeData &s) { s.dash = i; }, "dash"); });

    if (l.shape.kind == ShapeKind::RoundedRect) {
        auto *rad = new SliderField(0, 1000, l.shape.radius, 0, QStringLiteral(" px"));
        grid->addWidget(new QLabel(tr("Arrondi")), row, 0);
        grid->addWidget(rad, row++, 1);
        connect(rad, &SliderField::valueChanged, this, [edit](double v) { edit([&](ShapeData &s) { s.radius = v; }, "radius"); });
    }
    if (l.shape.kind == ShapeKind::Polygon || l.shape.kind == ShapeKind::Star) {
        auto *sides = new SliderField(3, 50, l.shape.sides);
        grid->addWidget(new QLabel(l.shape.kind == ShapeKind::Star ? tr("Branches") : tr("Côtés")), row, 0);
        grid->addWidget(sides, row++, 1);
        connect(sides, &SliderField::valueChanged, this, [edit](double v) { edit([&](ShapeData &s) { s.sides = int(v); }, "sides"); });
    }
    if (l.shape.kind == ShapeKind::Star) {
        auto *inner = new SliderField(5, 100, l.shape.innerRatio * 100, 0, QStringLiteral(" %"));
        grid->addWidget(new QLabel(tr("Creux")), row, 0);
        grid->addWidget(inner, row++, 1);
        connect(inner, &SliderField::valueChanged, this, [edit](double v) { edit([&](ShapeData &s) { s.innerRatio = v / 100; }, "inner"); });
    }
    auto *rot = new SliderField(-180, 180, l.shape.rotation, 0, QStringLiteral("°"));
    grid->addWidget(new QLabel(tr("Rotation")), row, 0);
    grid->addWidget(rot, row++, 1);
    connect(rot, &SliderField::valueChanged, this, [edit](double v) { edit([&](ShapeData &s) { s.rotation = v; }, "rot"); });

    const QRectF r = l.shape.rect;
    const char *labels[] = {"X", "Y", QT_TR_NOOP("Largeur"), QT_TR_NOOP("Hauteur")};
    const double vals[] = {r.x(), r.y(), r.width(), r.height()};
    for (int i = 0; i < 4; ++i) {
        auto *f = new SliderField(i < 2 ? -10000 : -10000, 10000, vals[i], 0, QStringLiteral(" px"));
        grid->addWidget(new QLabel(tr(labels[i])), row, 0);
        grid->addWidget(f, row++, 1);
        connect(f, &SliderField::valueChanged, this, [edit, i](double v) {
            edit([&](ShapeData &s) {
                QRectF rr = s.rect;
                if (i == 0)
                    rr.moveLeft(v);
                else if (i == 1)
                    rr.moveTop(v);
                else if (i == 2)
                    rr.setWidth(v);
                else
                    rr.setHeight(v);
                s.rect = rr;
            }, "geom");
        });
    }
    return w;
}

QWidget *PropertiesPanel::buildFill(const Layer &l)
{
    auto *w = new QWidget;
    auto *grid = new QGridLayout(w);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    const QString id = l.id;
    auto edit = [this, id](const std::function<void(FillData &)> &fn, const QString &key, bool rebuildAfter = false) {
        if (!m_editor)
            return;
        const Layer *cur = m_editor->doc().find(id);
        if (!cur)
            return;
        FillData f = cur->fill;
        fn(f);
        ++m_selfEdit;
        m_editor->setFill(id, f, key);
        --m_selfEdit;
        if (rebuildAfter)
            QTimer::singleShot(0, this, &PropertiesPanel::rebuild);
    };
    int row = 0;
    auto *kind = new QComboBox;
    kind->addItems({tr("Couleur unie"), tr("Dégradé"), tr("Motif (damier)")});
    kind->setCurrentIndex(int(l.fill.kind));
    grid->addWidget(new QLabel(tr("Type")), row, 0);
    grid->addWidget(kind, row++, 1);
    connect(kind, &QComboBox::currentIndexChanged, this, [edit](int i) { edit([&](FillData &f) { f.kind = FillKind(i); }, "kind", true); });
    if (l.fill.kind == FillKind::Solid) {
        auto *c = new ColorButton(l.fill.color);
        grid->addWidget(new QLabel(tr("Couleur")), row, 0);
        grid->addWidget(c, row++, 1, Qt::AlignLeft);
        connect(c, &ColorButton::colorChanged, this, [edit](const QColor &col) { edit([&](FillData &f) { f.color = col; }, "color"); });
    } else if (l.fill.kind == FillKind::Gradient) {
        auto *c1 = new ColorButton(l.fill.gradient.stops.first().second);
        auto *c2 = new ColorButton(l.fill.gradient.stops.last().second);
        grid->addWidget(new QLabel(tr("Départ")), row, 0);
        grid->addWidget(c1, row++, 1, Qt::AlignLeft);
        grid->addWidget(new QLabel(tr("Arrivée")), row, 0);
        grid->addWidget(c2, row++, 1, Qt::AlignLeft);
        connect(c1, &ColorButton::colorChanged, this, [edit](const QColor &col) { edit([&](FillData &f) { f.gradient.stops.first().second = col; }, "c1"); });
        connect(c2, &ColorButton::colorChanged, this, [edit](const QColor &col) { edit([&](FillData &f) { f.gradient.stops.last().second = col; }, "c2"); });
        auto *gk = new QComboBox;
        for (int k = 0; k <= int(GradientKind::Diamond); ++k)
            gk->addItem(gradientKindName(GradientKind(k)));
        gk->setCurrentIndex(int(l.fill.gradient.kind));
        grid->addWidget(new QLabel(tr("Style")), row, 0);
        grid->addWidget(gk, row++, 1);
        connect(gk, &QComboBox::currentIndexChanged, this, [edit](int i) { edit([&](FillData &f) { f.gradient.kind = GradientKind(i); }, "gk"); });
        auto *angle = new SliderField(-180, 180, l.fill.angle, 0, QStringLiteral("°"));
        grid->addWidget(new QLabel(tr("Angle")), row, 0);
        grid->addWidget(angle, row++, 1);
        connect(angle, &SliderField::valueChanged, this, [edit](double v) { edit([&](FillData &f) { f.angle = v; }, "angle"); });
        auto *scale = new SliderField(10, 300, l.fill.scale, 0, QStringLiteral(" %"));
        grid->addWidget(new QLabel(tr("Échelle")), row, 0);
        grid->addWidget(scale, row++, 1);
        connect(scale, &SliderField::valueChanged, this, [edit](double v) { edit([&](FillData &f) { f.scale = v; }, "scale"); });
        auto *rev = new QCheckBox(tr("Inverser"));
        rev->setChecked(l.fill.gradient.reverse);
        grid->addWidget(rev, row++, 0, 1, 2);
        connect(rev, &QCheckBox::toggled, this, [edit](bool on) { edit([&](FillData &f) { f.gradient.reverse = on; }, "rev"); });
    } else {
        auto *c1 = new ColorButton(l.fill.color);
        auto *c2 = new ColorButton(l.fill.color2);
        grid->addWidget(new QLabel(tr("Couleur 1")), row, 0);
        grid->addWidget(c1, row++, 1, Qt::AlignLeft);
        grid->addWidget(new QLabel(tr("Couleur 2")), row, 0);
        grid->addWidget(c2, row++, 1, Qt::AlignLeft);
        connect(c1, &ColorButton::colorChanged, this, [edit](const QColor &col) { edit([&](FillData &f) { f.color = col; }, "p1"); });
        connect(c2, &ColorButton::colorChanged, this, [edit](const QColor &col) { edit([&](FillData &f) { f.color2 = col; }, "p2"); });
        auto *size = new SliderField(2, 512, l.fill.patternSize, 0, QStringLiteral(" px"));
        grid->addWidget(new QLabel(tr("Taille des cases")), row, 0);
        grid->addWidget(size, row++, 1);
        connect(size, &SliderField::valueChanged, this, [edit](double v) { edit([&](FillData &f) { f.patternSize = int(v); }, "ps"); });
    }
    return w;
}

QWidget *PropertiesPanel::buildAdjustment(const Layer &l)
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    const ParamList defs = adjustmentParams(l.adjustment.kind);
    if (defs.isEmpty()) {
        auto *lbl = ui::label(tr("Ce réglage n'a pas d'option."), "PageSubtitle");
        v->addWidget(lbl);
        return w;
    }
    auto *form = new ParamForm(defs, l.adjustment.params);
    // Histogramme : image fusionnée sous le calque (approximation : image complète).
    form->setHistogramSource(m_editor->composite());
    v->addWidget(form);
    const QString id = l.id;
    const QString kind = l.adjustment.kind;
    connect(form, &ParamForm::changed, this, [this, id, kind](const QVariantMap &values) {
        if (!m_editor)
            return;
        Adjustment a;
        a.kind = kind;
        a.params = values;
        ++m_selfEdit;
        m_editor->setAdjustment(id, a, QStringLiteral("adj"));
        --m_selfEdit;
    });
    auto *reset = ui::button(tr("Réinitialiser"), "refresh");
    connect(reset, &QPushButton::clicked, this, [this, id, kind] {
        if (m_editor)
            m_editor->setAdjustment(id, makeAdjustment(kind));
    });
    v->addWidget(reset, 0, Qt::AlignLeft);
    return w;
}

// ---------------------------------------------------------------------------
// HistoryPanel
// ---------------------------------------------------------------------------

HistoryPanel::HistoryPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    m_list = new QListWidget;
    m_list->setFocusPolicy(Qt::NoFocus);
    v->addWidget(m_list);
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_block && m_editor && row >= 0 && row != m_editor->historyIndex())
            m_editor->jumpTo(row);
    });
}

void HistoryPanel::setEditor(Editor *editor)
{
    if (m_editor)
        disconnect(m_editor, nullptr, this, nullptr);
    m_editor = editor;
    if (editor)
        connect(editor, &Editor::historyChanged, this, &HistoryPanel::rebuild);
    rebuild();
}

void HistoryPanel::rebuild()
{
    m_block = true;
    m_list->clear();
    if (m_editor) {
        const auto &h = m_editor->history();
        for (int i = 0; i < h.size(); ++i) {
            auto *item = new QListWidgetItem(icons::icon(i == 0 ? "photo/photo-editor" : "photo/history",
                                                         i <= m_editor->historyIndex() ? theme::text : theme::textMuted),
                                             h[i].name);
            if (i > m_editor->historyIndex())
                item->setForeground(theme::textMuted);
            m_list->addItem(item);
        }
        m_list->setCurrentRow(m_editor->historyIndex());
        m_list->scrollToItem(m_list->currentItem());
    }
    m_block = false;
}

} // namespace mt::photo
