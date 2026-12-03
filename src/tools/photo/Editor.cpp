#include "tools/photo/Editor.h"

#include "tools/photo/Adjustments.h"
#include "tools/photo/Filters.h"
#include "tools/photo/ImageOps.h"
#include "tools/photo/LayerStyles.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <functional>

namespace mt::photo {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

constexpr int kMaxHistory = 60;

// Presse-papiers interne : garde la position d'origine des pixels copiés.
struct InternalClipboard
{
    QImage image;
    QPoint pos;
    qint64 key = 0;
};
InternalClipboard &clipboardData()
{
    static InternalClipboard c;
    return c;
}

} // namespace

// ---------------------------------------------------------------------------
// Outils et espace de travail
// ---------------------------------------------------------------------------

QVector<ToolInfo> toolInfos()
{
    using T = ToolKind;
    return {
        {T::Move, "photo/move", tr("Déplacement"), "V"},
        {T::MarqueeRect, "photo/marquee-rect", tr("Rectangle de sélection"), "M"},
        {T::MarqueeEllipse, "photo/marquee-ellipse", tr("Ellipse de sélection"), "M"},
        {T::Lasso, "photo/lasso", tr("Lasso"), "L"},
        {T::PolyLasso, "photo/lasso-poly", tr("Lasso polygonal"), "L"},
        {T::MagicWand, "photo/wand", tr("Baguette magique"), "W"},
        {T::Crop, "photo/crop", tr("Recadrage"), "C"},
        {T::Eyedropper, "photo/eyedropper", tr("Pipette"), "I"},
        {T::Brush, "photo/brush", tr("Pinceau"), "B"},
        {T::Pencil, "photo/pencil", tr("Crayon"), "B"},
        {T::Eraser, "photo/eraser", tr("Gomme"), "E"},
        {T::CloneStamp, "photo/stamp", tr("Tampon de duplication"), "S"},
        {T::Healing, "photo/healing", tr("Correcteur"), "J"},
        {T::Dodge, "photo/dodge", tr("Densité − (éclaircir)"), "O"},
        {T::Burn, "photo/burn", tr("Densité + (assombrir)"), "O"},
        {T::Sponge, "photo/sponge", tr("Éponge"), "O"},
        {T::Blur, "photo/blur", tr("Goutte d'eau (flou)"), "R"},
        {T::Sharpen, "photo/sharpen", tr("Netteté"), "R"},
        {T::Smudge, "photo/smudge", tr("Doigt"), "R"},
        {T::Bucket, "photo/bucket", tr("Pot de peinture"), "G"},
        {T::Gradient, "photo/gradient", tr("Dégradé"), "G"},
        {T::Text, "photo/text", tr("Texte"), "T"},
        {T::Shape, "photo/shape", tr("Formes"), "U"},
        {T::Hand, "photo/hand", tr("Main"), "H"},
        {T::Zoom, "photo/zoom", tr("Zoom"), "Z"},
    };
}

ToolInfo toolInfo(ToolKind kind)
{
    for (const ToolInfo &t : toolInfos())
        if (t.kind == kind)
            return t;
    return {};
}

void ToolSettings::load()
{
    QSettings s;
    s.beginGroup(QStringLiteral("photo/tools"));
    auto i = [&](const char *k, int &v) { v = s.value(QLatin1String(k), v).toInt(); };
    auto b = [&](const char *k, bool &v) { v = s.value(QLatin1String(k), v).toBool(); };
    i("size", size);
    i("hardness", hardness);
    i("opacity", opacity);
    i("flow", flow);
    i("spacing", spacing);
    b("squareTip", squareTip);
    i("strength", strength);
    i("tonalRange", tonalRange);
    b("spongeSaturate", spongeSaturate);
    b("aligned", aligned);
    b("sampleMerged", sampleMerged);
    i("feather", feather);
    b("antialias", antialias);
    i("tolerance", tolerance);
    b("contiguous", contiguous);
    i("gradientKind", gradientKind);
    i("gradientPreset", gradientPreset);
    b("gradientReverse", gradientReverse);
    fontFamily = s.value("fontFamily", fontFamily).toString();
    i("fontSize", fontSize);
    b("bold", bold);
    b("italic", italic);
    i("textAlign", textAlign);
    i("shapeKind", shapeKind);
    b("shapeFill", shapeFill);
    b("shapeStroke", shapeStroke);
    i("strokeWidth", strokeWidth);
    i("cornerRadius", cornerRadius);
    i("sides", sides);
    i("cropRatio", cropRatio);
    b("autoSelect", autoSelect);
    i("sampleSize", sampleSize);
}

void ToolSettings::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("photo/tools"));
    s.setValue("size", size);
    s.setValue("hardness", hardness);
    s.setValue("opacity", opacity);
    s.setValue("flow", flow);
    s.setValue("spacing", spacing);
    s.setValue("squareTip", squareTip);
    s.setValue("strength", strength);
    s.setValue("tonalRange", tonalRange);
    s.setValue("spongeSaturate", spongeSaturate);
    s.setValue("aligned", aligned);
    s.setValue("sampleMerged", sampleMerged);
    s.setValue("feather", feather);
    s.setValue("antialias", antialias);
    s.setValue("tolerance", tolerance);
    s.setValue("contiguous", contiguous);
    s.setValue("gradientKind", gradientKind);
    s.setValue("gradientPreset", gradientPreset);
    s.setValue("gradientReverse", gradientReverse);
    s.setValue("fontFamily", fontFamily);
    s.setValue("fontSize", fontSize);
    s.setValue("bold", bold);
    s.setValue("italic", italic);
    s.setValue("textAlign", textAlign);
    s.setValue("shapeKind", shapeKind);
    s.setValue("shapeFill", shapeFill);
    s.setValue("shapeStroke", shapeStroke);
    s.setValue("strokeWidth", strokeWidth);
    s.setValue("cornerRadius", cornerRadius);
    s.setValue("sides", sides);
    s.setValue("cropRatio", cropRatio);
    s.setValue("autoSelect", autoSelect);
    s.setValue("sampleSize", sampleSize);
}

Workspace::Workspace(QObject *parent) : QObject(parent)
{
    m_settings.load();
}

void Workspace::setTool(ToolKind t)
{
    if (t == m_tool)
        return;
    m_tool = t;
    emit toolChanged(t);
}

void Workspace::setForeground(const QColor &c)
{
    m_fg = c;
    addRecent(c);
    emit colorsChanged();
}

void Workspace::setBackground(const QColor &c)
{
    m_bg = c;
    addRecent(c);
    emit colorsChanged();
}

void Workspace::swapColors()
{
    std::swap(m_fg, m_bg);
    emit colorsChanged();
}

void Workspace::resetColors()
{
    m_fg = Qt::black;
    m_bg = Qt::white;
    emit colorsChanged();
}

void Workspace::settingsEdited()
{
    m_settings.save();
    emit settingsChanged();
}

void Workspace::addRecent(const QColor &c)
{
    m_recent.removeAll(c);
    m_recent.prepend(c);
    while (m_recent.size() > 12)
        m_recent.removeLast();
}

// ---------------------------------------------------------------------------
// Éditeur : base
// ---------------------------------------------------------------------------

Editor::Editor(const Document &doc, Workspace *workspace, QObject *parent)
    : QObject(parent), m_doc(doc), m_ws(workspace)
{
    if (!m_doc.find(m_doc.activeId) && !m_doc.layers.isEmpty())
        m_doc.activeId = m_doc.layers.last().id;
    m_history << State{tr("Ouverture"), m_doc};
    m_composite = m_compositor.render(m_doc);
    updateOutline();
}

Editor::~Editor() = default;

void Editor::setFilePath(const QString &path)
{
    m_path = path;
    emit pathChanged();
}

QString Editor::displayName() const
{
    if (!m_path.isEmpty())
        return QFileInfo(m_path).fileName();
    const QString untitled = property("untitledName").toString();
    return untitled.isEmpty() ? tr("Sans titre") : untitled;
}

void Editor::refresh(const QRect &dirty)
{
    if (m_composite.size() != m_doc.size || dirty.isEmpty()) {
        m_composite = m_compositor.render(m_doc);
        emit canvasChanged(m_doc.rect());
        return;
    }
    const QRect r = dirty.intersected(m_doc.rect());
    if (r.isEmpty())
        return;
    const QImage part = m_compositor.render(m_doc, r);
    QPainter p(&m_composite);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(r.topLeft(), part);
    p.end();
    emit canvasChanged(r);
}

QImage Editor::thumbnail(const Layer &layer, int size)
{
    QImage content;
    if (layer.type == LayerType::Group || layer.type == LayerType::Adjustment)
        return {};
    content = m_compositor.content(layer, m_doc.size);
    if (content.isNull())
        return {};
    return content.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

void Editor::updateOutline()
{
    m_outline = m_doc.hasSelection() ? sel::outline(m_doc.selection) : QVector<QLineF>();
}

void Editor::commit(const QString &name, const QString &coalesce)
{
    const bool merge = !coalesce.isEmpty() && coalesce == m_lastCoalesce && m_coalesceTimer.isValid()
                       && m_coalesceTimer.elapsed() < 1500 && m_index == m_history.size() - 1 && m_index > 0;
    if (merge) {
        m_history[m_index] = State{name, m_doc};
    } else {
        m_history.resize(m_index + 1);
        m_history << State{name, m_doc};
        if (m_history.size() > kMaxHistory) {
            m_history.removeFirst();
            m_savedIndex = m_savedIndex - 1;
        }
        m_index = int(m_history.size()) - 1;
    }
    m_lastCoalesce = coalesce;
    m_coalesceTimer.start();
    m_previewing = false;
    emit historyChanged();
}

void Editor::revert()
{
    m_doc = m_history[m_index].doc;
    m_previewing = false;
    refresh();
    updateOutline();
    emit layersChanged();
    emit selectionChanged();
}

void Editor::jumpTo(int index)
{
    if (index < 0 || index >= m_history.size())
        return;
    cancelInteraction();
    const QSize before = m_doc.size;
    m_index = index;
    m_doc = m_history[index].doc;
    m_lastCoalesce.clear();
    updateOutline();
    refresh();
    if (before != m_doc.size)
        emit documentResized();
    emit layersChanged();
    emit selectionChanged();
    emit activeChanged();
    emit historyChanged();
}

void Editor::undo()
{
    if (canUndo())
        jumpTo(m_index - 1);
}

void Editor::redo()
{
    if (canRedo())
        jumpTo(m_index + 1);
}

void Editor::afterStructureChange(const QString &name)
{
    refresh();
    commit(name);
    emit layersChanged();
    emit activeChanged();
}

void Editor::setActive(const QString &id)
{
    if (!m_doc.find(id) || id == m_doc.activeId)
        return;
    m_doc.activeId = id;
    const Layer *l = m_doc.find(id);
    if (m_editMask && (!l || !l->hasMask()))
        m_editMask = false;
    // Le calque actif fait partie de l'état sans créer d'étape d'historique.
    m_history[m_index].doc.activeId = id;
    emit activeChanged();
    emit layersChanged();
}

void Editor::setEditingMask(bool on)
{
    const Layer *l = active();
    on = on && l && l->hasMask();
    if (on == m_editMask)
        return;
    m_editMask = on;
    emit activeChanged();
    emit layersChanged();
}

Layer *Editor::editableLayer(bool allowMask, QString *why)
{
    Layer *l = active();
    if (!l) {
        if (why)
            *why = tr("Aucun calque sélectionné.");
        return nullptr;
    }
    if (l->locked) {
        if (why)
            *why = tr("Le calque « %1 » est verrouillé.").arg(l->name);
        return nullptr;
    }
    if (allowMask && m_editMask && l->hasMask())
        return l;
    if (l->type != LayerType::Pixel) {
        if (why)
            *why = l->type == LayerType::Group ? tr("Sélectionnez un calque de pixels (pas un groupe).")
                                               : tr("Ce calque n'est pas un calque de pixels : pixellisez-le d'abord (Calque › Pixelliser).");
        return nullptr;
    }
    return l;
}

QImage Editor::selectionOrFull() const
{
    return m_doc.hasSelection() ? m_doc.selection : sel::full(m_doc.size);
}

QImage Editor::sampleImage(bool merged) const
{
    if (merged)
        return m_composite;
    const Layer *l = m_doc.active();
    if (!l)
        return m_composite;
    if (l->type == LayerType::Pixel)
        return renderLayerContent(*l, m_doc.size);
    if (l->isVector())
        return renderLayerContent(*l, m_doc.size);
    return m_composite;
}

QColor Editor::sampleColor(const QPointF &pos, bool merged) const
{
    const QImage img = sampleImage(merged);
    const int r = std::max(0, (m_ws->settings().sampleSize - 1) / 2);
    const QPoint c = pos.toPoint();
    qint64 R = 0, G = 0, B = 0, A = 0, n = 0;
    for (int y = c.y() - r; y <= c.y() + r; ++y)
        for (int x = c.x() - r; x <= c.x() + r; ++x) {
            if (!img.rect().contains(x, y))
                continue;
            const QRgb p = img.pixel(x, y);
            R += qRed(p);
            G += qGreen(p);
            B += qBlue(p);
            A += qAlpha(p);
            ++n;
        }
    if (n == 0 || A == 0)
        return {};
    // Moyenne prémultipliée puis dé-prémultipliée.
    return QColor(qUnpremultiply(qRgba(int(R / n), int(G / n), int(B / n), int(A / n))) | 0xFF000000u);
}

// ---------------------------------------------------------------------------
// Calques
// ---------------------------------------------------------------------------

// Insère « layer » juste au-dessus du calque actif (dans le même groupe).
void Editor::insertAboveActive(const Layer &layer)
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list)
        m_doc.layers << layer;
    else
        list->insert(index + 1, layer);
    m_doc.activeId = layer.id;
}

void Editor::newLayer()
{
    Layer l = makePixelLayer(m_doc.uniqueName(tr("Calque")), m_doc.size);
    insertAboveActive(l);
    m_editMask = false;
    afterStructureChange(tr("Nouveau calque"));
}

void Editor::newGroup()
{
    Layer g;
    g.id = newLayerId();
    g.name = m_doc.uniqueName(tr("Groupe"));
    g.type = LayerType::Group;
    g.blend = BlendMode::PassThrough;
    insertAboveActive(g);
    afterStructureChange(tr("Nouveau groupe"));
}

void Editor::groupActive()
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list)
        return;
    Layer g;
    g.id = newLayerId();
    g.name = m_doc.uniqueName(tr("Groupe"));
    g.type = LayerType::Group;
    g.blend = BlendMode::PassThrough;
    g.children << (*list)[index];
    (*list)[index] = g;
    m_doc.activeId = g.id;
    afterStructureChange(tr("Grouper les calques"));
}

void Editor::ungroup()
{
    Layer *l = active();
    if (!l || !l->isGroup())
        return;
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(l->id, &index);
    const QVector<Layer> children = l->children;
    list->removeAt(index);
    for (int i = 0; i < children.size(); ++i)
        list->insert(index + i, children[i]);
    m_doc.activeId = children.isEmpty() ? (list->isEmpty() ? QString() : list->value(std::max(0, index - 1)).id) : children.last().id;
    afterStructureChange(tr("Dissocier les calques"));
}

namespace {
void reassignIds(Layer &l)
{
    l.id = newLayerId();
    for (Layer &c : l.children)
        reassignIds(c);
}
} // namespace

void Editor::duplicateLayer()
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list)
        return;
    Layer copy = (*list)[index];
    reassignIds(copy);
    copy.name = tr("%1 copie").arg(copy.name);
    list->insert(index + 1, copy);
    m_doc.activeId = copy.id;
    afterStructureChange(tr("Dupliquer le calque"));
}

void Editor::deleteLayer()
{
    int index = 0;
    Layer *parent = nullptr;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index, &parent);
    if (!list)
        return;
    if (m_doc.layerCount() <= 1) {
        emit message(tr("Un document doit garder au moins un calque."));
        return;
    }
    list->removeAt(index);
    if (!list->isEmpty())
        m_doc.activeId = (*list)[std::clamp(index - 1, 0, int(list->size()) - 1)].id;
    else if (parent)
        m_doc.activeId = parent->id;
    else if (!m_doc.layers.isEmpty())
        m_doc.activeId = m_doc.layers.last().id;
    m_editMask = false;
    afterStructureChange(tr("Supprimer le calque"));
}

void Editor::layerViaCopy(bool cutPixels)
{
    Layer *l = active();
    if (!l)
        return;
    if (l->type != LayerType::Pixel || !m_doc.hasSelection()) {
        if (!cutPixels)
            duplicateLayer();
        return;
    }
    QImage content = renderLayerContent(*l, m_doc.size).copy();
    ops::multiplyAlpha(content, m_doc.selection);
    Layer n = makePixelLayer(tr("%1 (copie)").arg(l->name), m_doc.size);
    n.image = content;
    if (cutPixels && !l->locked) {
        ensureCovers(*l, m_doc.rect());
        const QImage inv = sel::invert(m_doc.selection);
        QImage img = l->image;
        // Masque inversé exprimé dans le repère de l'image du calque.
        QImage invLayer(img.size(), QImage::Format_Grayscale8);
        invLayer.fill(255);
        QPainter p(&invLayer);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(-l->offset, inv);
        p.end();
        ops::multiplyAlpha(img, invLayer);
        l->image = img;
    }
    insertAboveActive(n);
    afterStructureChange(cutPixels ? tr("Calque par coupé") : tr("Calque par copier"));
}

void Editor::mergeDown()
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list || index == 0) {
        emit message(tr("Aucun calque en dessous à fusionner."));
        return;
    }
    Layer &below = (*list)[index - 1];
    const Layer top = (*list)[index];
    if (below.type == LayerType::Adjustment || below.type == LayerType::Group || below.locked) {
        emit message(tr("Le calque du dessous doit être un calque de pixels non verrouillé."));
        return;
    }
    // Fusion : on rend les deux calques seuls dans un document temporaire.
    Document tmp;
    tmp.size = m_doc.size;
    Layer b = below;
    b.clipped = false;
    tmp.layers << b << top;
    Layer merged = below;
    merged.type = LayerType::Pixel;
    merged.image = flattenDocument(tmp);
    merged.offset = {};
    merged.mask = QImage();
    merged.style = LayerStyle();
    merged.opacity = 1;
    merged.fillOpacity = 1;
    merged.blend = below.blend;
    // Le rendu inclut déjà l'opacité du calque du dessous.
    if (below.blend != BlendMode::Normal)
        merged.blend = below.blend;
    below = merged;
    const QString id = below.id;
    list->removeAt(index);
    m_doc.activeId = id;
    m_editMask = false;
    afterStructureChange(tr("Fusionner avec le calque inférieur"));
}

void Editor::mergeVisible()
{
    Layer merged = makePixelLayer(tr("Fusion"), m_doc.size);
    merged.image = m_compositor.render(m_doc);
    QVector<Layer> keep;
    for (const Layer &l : m_doc.layers)
        if (!l.visible)
            keep << l;
    keep << merged;
    m_doc.layers = keep;
    m_doc.activeId = merged.id;
    m_editMask = false;
    afterStructureChange(tr("Fusionner les calques visibles"));
}

void Editor::flattenImage()
{
    Layer bg = makePixelLayer(tr("Arrière-plan"), m_doc.size, Qt::white);
    QPainter p(&bg.image);
    p.drawImage(0, 0, m_compositor.render(m_doc));
    p.end();
    m_doc.layers = {bg};
    m_doc.activeId = bg.id;
    m_editMask = false;
    afterStructureChange(tr("Aplatir l'image"));
}

void Editor::rasterizeActive()
{
    Layer *l = active();
    if (!l)
        return;
    if (l->isVector()) {
        rasterize(*l, m_doc.size);
    } else if (l->style.any()) {
        // Pixelliser le style : les effets deviennent des pixels.
    } else {
        return;
    }
    if (l->style.any()) {
        l->image = m_compositor.styledContent(*l, m_doc.size);
        l->offset = {};
        l->style = LayerStyle();
        l->fillOpacity = 1;
    }
    afterStructureChange(tr("Pixelliser le calque"));
}

void Editor::arrange(int where)
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list)
        return;
    int target = index;
    switch (where) {
    case 0: target = int(list->size()) - 1; break;
    case 1: target = std::min(int(list->size()) - 1, index + 1); break;
    case 2: target = std::max(0, index - 1); break;
    default: target = 0; break;
    }
    if (target == index)
        return;
    list->move(index, target);
    afterStructureChange(tr("Disposition des calques"));
}

namespace {
bool isDescendant(const Layer &l, const QString &id)
{
    for (const Layer &c : l.children)
        if (c.id == id || isDescendant(c, id))
            return true;
    return false;
}
} // namespace

void Editor::moveLayer(const QString &id, const QString &parentId, int index)
{
    const Layer *src = m_doc.find(id);
    if (!src)
        return;
    if (!parentId.isEmpty()) {
        const Layer *p = m_doc.find(parentId);
        if (!p || !p->isGroup() || p->id == id || isDescendant(*src, parentId))
            return;
    }
    int oldIndex = 0;
    QVector<Layer> *oldList = m_doc.containerOf(id, &oldIndex);
    const Layer moving = (*oldList)[oldIndex];
    oldList->removeAt(oldIndex);
    QVector<Layer> *target = parentId.isEmpty() ? &m_doc.layers : &m_doc.find(parentId)->children;
    index = std::clamp(index, 0, int(target->size()));
    target->insert(index, moving);
    m_doc.activeId = id;
    afterStructureChange(tr("Déplacer le calque"));
}

void Editor::setVisible(const QString &id, bool visible)
{
    Layer *l = m_doc.find(id);
    if (!l || l->visible == visible)
        return;
    l->visible = visible;
    refresh();
    commit(visible ? tr("Afficher le calque") : tr("Masquer le calque"));
    emit layersChanged();
}

void Editor::soloLayer(const QString &id)
{
    // Alt+clic sur l'œil : n'affiche que ce calque (ou réaffiche tout).
    const Layer *target = m_doc.find(id);
    if (!target)
        return;
    const Layer targetCopy = *target;
    auto related = [&](const Layer &l) { return l.id == id || isDescendant(l, id) || isDescendant(targetCopy, l.id); };
    bool othersHidden = true;
    for (const Layer *l : m_doc.flatten())
        if (!related(*l) && l->visible)
            othersHidden = false;
    std::function<void(QVector<Layer> &)> apply = [&](QVector<Layer> &list) {
        for (Layer &l : list) {
            l.visible = othersHidden || related(l);
            apply(l.children);
        }
    };
    apply(m_doc.layers);
    refresh();
    commit(tr("Visibilité des calques"));
    emit layersChanged();
}

void Editor::setLocked(const QString &id, bool locked)
{
    if (Layer *l = m_doc.find(id)) {
        l->locked = locked;
        commit(locked ? tr("Verrouiller le calque") : tr("Déverrouiller le calque"));
        emit layersChanged();
    }
}

void Editor::setLockAlpha(const QString &id, bool locked)
{
    if (Layer *l = m_doc.find(id)) {
        l->lockAlpha = locked;
        commit(tr("Verrouiller la transparence"));
        emit layersChanged();
    }
}

void Editor::setOpacity(double v)
{
    if (Layer *l = active()) {
        l->opacity = std::clamp(v, 0.0, 1.0);
        refresh();
        commit(tr("Opacité du calque"), "opacity:" + l->id);
        emit layersChanged();
    }
}

void Editor::setFillOpacity(double v)
{
    if (Layer *l = active()) {
        l->fillOpacity = std::clamp(v, 0.0, 1.0);
        refresh();
        commit(tr("Opacité du fond"), "fill:" + l->id);
        emit layersChanged();
    }
}

void Editor::setBlend(BlendMode mode)
{
    if (Layer *l = active()) {
        if (mode == BlendMode::PassThrough && !l->isGroup())
            mode = BlendMode::Normal;
        l->blend = mode;
        refresh();
        commit(tr("Mode de fusion : %1").arg(blendModeName(mode)));
        emit layersChanged();
    }
}

void Editor::toggleClipping()
{
    int index = 0;
    QVector<Layer> *list = m_doc.containerOf(m_doc.activeId, &index);
    if (!list)
        return;
    if (index == 0 && !(*list)[index].clipped) {
        emit message(tr("Il faut un calque en dessous pour créer un masque d'écrêtage."));
        return;
    }
    (*list)[index].clipped = !(*list)[index].clipped;
    afterStructureChange((*list)[index].clipped ? tr("Créer un masque d'écrêtage") : tr("Annuler le masque d'écrêtage"));
}

void Editor::rename(const QString &id, const QString &name)
{
    Layer *l = m_doc.find(id);
    if (!l || name.trimmed().isEmpty() || l->name == name)
        return;
    l->name = name.trimmed();
    commit(tr("Renommer le calque"));
    emit layersChanged();
}

void Editor::setTag(const QString &id, const QColor &c)
{
    if (Layer *l = m_doc.find(id)) {
        l->tag = c;
        commit(tr("Couleur du calque"));
        emit layersChanged();
    }
}

void Editor::setStyle(const QString &id, const LayerStyle &style, bool commitNow)
{
    Layer *l = m_doc.find(id);
    if (!l)
        return;
    l->style = style;
    refresh();
    if (commitNow) {
        commit(tr("Style de calque"));
        emit layersChanged();
    } else {
        m_previewing = true;
    }
}

void Editor::copyStyle()
{
    if (const Layer *l = active()) {
        m_styleClipboard = l->style;
        m_styleClipboardValid = true;
    }
}

void Editor::pasteStyle()
{
    if (m_styleClipboardValid && active())
        setStyle(active()->id, m_styleClipboard);
}

void Editor::clearStyle()
{
    if (active())
        setStyle(active()->id, LayerStyle());
}

void Editor::addAdjustmentLayer(const QString &kind)
{
    Layer l;
    l.id = newLayerId();
    l.type = LayerType::Adjustment;
    l.adjustment = makeAdjustment(kind);
    l.name = m_doc.uniqueName(adjustmentName(kind));
    if (m_doc.hasSelection())
        l.mask = m_doc.selection;
    insertAboveActive(l);
    m_editMask = false;
    afterStructureChange(tr("Calque de réglage : %1").arg(adjustmentName(kind)));
}

void Editor::addFillLayer(FillKind kind)
{
    Layer l;
    l.id = newLayerId();
    l.type = LayerType::Fill;
    l.fill.kind = kind;
    l.fill.color = m_ws->foreground();
    l.fill.gradient.stops = {{0.0, m_ws->foreground()}, {1.0, m_ws->background()}};
    l.fill.color2 = m_ws->background();
    const QString name = kind == FillKind::Solid ? tr("Couleur unie") : (kind == FillKind::Gradient ? tr("Dégradé") : tr("Motif"));
    l.name = m_doc.uniqueName(name);
    if (m_doc.hasSelection())
        l.mask = m_doc.selection;
    insertAboveActive(l);
    afterStructureChange(tr("Calque de remplissage"));
}

void Editor::addTextLayer(const QPointF &pos, const QString &text)
{
    const ToolSettings &s = m_ws->settings();
    Layer l;
    l.id = newLayerId();
    l.type = LayerType::Text;
    l.text.text = text.isEmpty() ? tr("Votre texte") : text;
    if (!s.fontFamily.isEmpty())
        l.text.family = s.fontFamily;
    l.text.size = s.fontSize;
    l.text.bold = s.bold;
    l.text.italic = s.italic;
    l.text.align = s.textAlign;
    l.text.color = m_ws->foreground();
    l.text.pos = pos;
    l.name = l.text.text.left(30).simplified();
    insertAboveActive(l);
    m_editMask = false;
    afterStructureChange(tr("Calque de texte"));
    emit textEditRequested();
}

void Editor::addImageLayer(const QImage &image, const QString &name, const QPoint &posIn)
{
    if (image.isNull())
        return;
    Layer l;
    l.id = newLayerId();
    l.name = m_doc.uniqueName(name.isEmpty() ? tr("Image") : name);
    l.image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPoint pos = posIn;
    if (pos == QPoint(-1, -1))
        pos = QPoint((m_doc.size.width() - image.width()) / 2, (m_doc.size.height() - image.height()) / 2);
    l.offset = pos;
    insertAboveActive(l);
    m_editMask = false;
    afterStructureChange(tr("Importer une image"));
}

void Editor::setText(const QString &id, const TextData &t, const QString &coalesce)
{
    Layer *l = m_doc.find(id);
    if (!l || l->type != LayerType::Text)
        return;
    const QRectF before = textBounds(l->text);
    l->text = t;
    const QString autoName = l->text.text.left(30).simplified();
    if (!autoName.isEmpty())
        l->name = autoName;
    refresh(l->style.any() ? QRect() : before.united(textBounds(t)).toAlignedRect().adjusted(-4, -4, 4, 4));
    commit(tr("Modifier le texte"), coalesce.isEmpty() ? QString() : coalesce + id);
    emit layersChanged();
}

void Editor::setShape(const QString &id, const ShapeData &s, const QString &coalesce)
{
    Layer *l = m_doc.find(id);
    if (!l || l->type != LayerType::Shape)
        return;
    l->shape = s;
    refresh();
    commit(tr("Modifier la forme"), coalesce.isEmpty() ? QString() : coalesce + id);
    emit layersChanged();
}

void Editor::setFill(const QString &id, const FillData &f, const QString &coalesce)
{
    Layer *l = m_doc.find(id);
    if (!l || l->type != LayerType::Fill)
        return;
    l->fill = f;
    refresh();
    commit(tr("Modifier le remplissage"), coalesce.isEmpty() ? QString() : coalesce + id);
    emit layersChanged();
}

void Editor::setAdjustment(const QString &id, const Adjustment &a, const QString &coalesce)
{
    Layer *l = m_doc.find(id);
    if (!l || l->type != LayerType::Adjustment)
        return;
    l->adjustment = a;
    refresh();
    commit(tr("Modifier : %1").arg(adjustmentName(a.kind)), coalesce.isEmpty() ? QString() : coalesce + id);
    emit layersChanged();
}

// ---------------------------------------------------------------------------
// Masques
// ---------------------------------------------------------------------------

void Editor::addMask(int mode)
{
    Layer *l = active();
    if (!l)
        return;
    if (l->hasMask()) {
        emit message(tr("Ce calque a déjà un masque."));
        return;
    }
    switch (mode) {
    case 1: l->mask = m_doc.hasSelection() ? sel::invert(m_doc.selection) : sel::empty(m_doc.size); break;
    default: l->mask = m_doc.hasSelection() ? m_doc.selection : sel::full(m_doc.size); break;
    }
    l->maskEnabled = true;
    m_editMask = true;
    afterStructureChange(tr("Ajouter un masque de fusion"));
}

void Editor::deleteMask()
{
    Layer *l = active();
    if (!l || !l->hasMask())
        return;
    l->mask = QImage();
    m_editMask = false;
    afterStructureChange(tr("Supprimer le masque"));
}

void Editor::applyMask()
{
    Layer *l = active();
    if (!l || !l->hasMask())
        return;
    if (l->type != LayerType::Pixel) {
        rasterize(*l, m_doc.size);
    }
    QImage content = renderLayerContent(*l, m_doc.size).copy();
    ops::multiplyAlpha(content, l->mask);
    l->image = content;
    l->offset = {};
    l->mask = QImage();
    m_editMask = false;
    afterStructureChange(tr("Appliquer le masque"));
}

void Editor::toggleMaskEnabled()
{
    Layer *l = active();
    if (!l || !l->hasMask())
        return;
    l->maskEnabled = !l->maskEnabled;
    afterStructureChange(l->maskEnabled ? tr("Activer le masque") : tr("Désactiver le masque"));
}

void Editor::invertMask()
{
    Layer *l = active();
    if (!l || !l->hasMask())
        return;
    l->mask = sel::invert(l->mask);
    afterStructureChange(tr("Inverser le masque"));
}

// ---------------------------------------------------------------------------
// Sélection
// ---------------------------------------------------------------------------

void Editor::setSelection(const QImage &mask, const QString &name)
{
    if (m_doc.hasSelection())
        m_lastSelection = m_doc.selection;
    m_doc.selection = (mask.isNull() || sel::isEmpty(mask)) ? QImage() : mask;
    updateOutline();
    commit(name);
    emit selectionChanged();
}

void Editor::selectAll()
{
    setSelection(sel::full(m_doc.size), tr("Tout sélectionner"));
}

void Editor::deselect()
{
    if (m_doc.hasSelection())
        setSelection({}, tr("Désélectionner"));
}

void Editor::reselect()
{
    if (!m_lastSelection.isNull() && m_lastSelection.size() == m_doc.size)
        setSelection(m_lastSelection, tr("Resélectionner"));
}

void Editor::invertSelection()
{
    setSelection(m_doc.hasSelection() ? sel::invert(m_doc.selection) : sel::empty(m_doc.size), tr("Intervertir la sélection"));
}

void Editor::modifySelection(int op, double amount)
{
    if (!m_doc.hasSelection())
        return;
    QImage s = m_doc.selection;
    QString name;
    switch (op) {
    case 0: s = sel::feather(s, amount); name = tr("Contour progressif"); break;
    case 1: s = sel::expand(s, amount); name = tr("Dilater la sélection"); break;
    case 2: s = sel::contract(s, amount); name = tr("Contracter la sélection"); break;
    case 3: s = sel::border(s, amount); name = tr("Cadre de sélection"); break;
    default: s = sel::smooth(s, amount); name = tr("Lisser la sélection"); break;
    }
    setSelection(s, name);
}

void Editor::selectLayerAlpha(const QString &id, sel::Mode mode)
{
    const Layer *l = m_doc.find(id);
    if (!l)
        return;
    QImage a = sel::fromAlpha(renderLayerContent(*l, m_doc.size));
    if (l->type == LayerType::Group || l->type == LayerType::Adjustment)
        a = sel::full(m_doc.size);
    setSelection(sel::combine(m_doc.selection, a, mode), tr("Sélectionner les pixels du calque"));
}

void Editor::colorRangeSelect(const QColor &color, int tolerance)
{
    QImage mask(m_doc.size, QImage::Format_Grayscale8);
    const QImage &img = m_composite;
    for (int y = 0; y < img.height(); ++y) {
        const auto *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        uchar *m = mask.scanLine(y);
        for (int x = 0; x < img.width(); ++x) {
            const QRgb u = qUnpremultiply(s[x]);
            const int d = std::max({std::abs(qRed(u) - color.red()), std::abs(qGreen(u) - color.green()), std::abs(qBlue(u) - color.blue())});
            const double k = std::clamp(1.0 - (d - tolerance * 0.5) / std::max(1.0, tolerance * 0.5), 0.0, 1.0);
            m[x] = uchar(k * 255);
        }
    }
    setSelection(mask, tr("Plage de couleurs"));
}

// ---------------------------------------------------------------------------
// Presse-papiers et remplissages
// ---------------------------------------------------------------------------

void Editor::copy(bool merged)
{
    QImage content;
    if (merged) {
        content = m_compositor.render(m_doc);
    } else {
        const Layer *l = active();
        if (!l || l->type == LayerType::Group || l->type == LayerType::Adjustment)
            return;
        content = renderLayerContent(*l, m_doc.size).copy();
    }
    QRect area = m_doc.rect();
    if (m_doc.hasSelection()) {
        ops::multiplyAlpha(content, m_doc.selection);
        area = sel::bounds(m_doc.selection);
    } else {
        area = ops::opaqueBounds(content);
    }
    if (area.isEmpty())
        return;
    const QImage part = content.copy(area);
    auto &cb = clipboardData();
    cb.image = part;
    cb.pos = area.topLeft();
    QGuiApplication::clipboard()->setImage(part.convertToFormat(QImage::Format_ARGB32));
    cb.key = QGuiApplication::clipboard()->image().cacheKey();
    emit message(tr("Copié : %1 × %2 px").arg(part.width()).arg(part.height()));
}

void Editor::cut()
{
    copy(false);
    clearSelected();
}

void Editor::paste(bool inPlace)
{
    auto &cb = clipboardData();
    QImage img = QGuiApplication::clipboard()->image();
    QPoint pos(-1, -1);
    if (!cb.image.isNull() && (img.isNull() || img.size() == cb.image.size())) {
        img = cb.image;
        if (inPlace)
            pos = cb.pos;
    }
    if (img.isNull()) {
        emit message(tr("Le presse-papiers ne contient pas d'image."));
        return;
    }
    addImageLayer(img, tr("Collage"), pos);
}

void Editor::clearSelected()
{
    QString why;
    Layer *l = editableLayer(true, &why);
    if (!l) {
        emit message(why);
        return;
    }
    const QImage selMask = selectionOrFull();
    if (m_editMask) {
        QImage m = l->mask.copy();
        for (int y = 0; y < m.height(); ++y) {
            uchar *d = m.scanLine(y);
            const uchar *s = selMask.constScanLine(y);
            for (int x = 0; x < m.width(); ++x)
                d[x] = uchar(d[x] * (255 - s[x]) / 255);
        }
        l->mask = m;
    } else {
        ensureCovers(*l, m_doc.rect());
        QImage inv(l->image.size(), QImage::Format_Grayscale8);
        inv.fill(255);
        QPainter p(&inv);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(-l->offset, sel::invert(selMask));
        p.end();
        QImage img = l->image.copy();
        if (l->lockAlpha) {
            // Transparence verrouillée : on remplit avec la couleur d'arrière-plan.
            fillSelected(m_ws->background());
            return;
        }
        ops::multiplyAlpha(img, inv);
        l->image = img;
    }
    refresh();
    commit(tr("Effacer"));
    emit layersChanged();
}

void Editor::fillSelected(const QColor &color, double opacity, BlendMode mode)
{
    QString why;
    Layer *l = editableLayer(true, &why);
    if (!l) {
        emit message(why);
        return;
    }
    const QImage selMask = selectionOrFull();
    if (m_editMask) {
        const int g = qGray(color.rgb());
        QImage m = l->mask.copy();
        for (int y = 0; y < m.height(); ++y) {
            uchar *d = m.scanLine(y);
            const uchar *s = selMask.constScanLine(y);
            for (int x = 0; x < m.width(); ++x) {
                const double k = s[x] / 255.0 * opacity;
                d[x] = uchar(std::clamp(int(d[x] + (g - d[x]) * k + 0.5), 0, 255));
            }
        }
        l->mask = m;
    } else {
        ensureCovers(*l, m_doc.rect());
        // Remplissage : un calque temporaire de couleur fusionné dans l'image.
        Document tmp;
        tmp.size = l->image.size();
        Layer base;
        base.id = "b";
        base.image = l->image;
        Layer fill = makePixelLayer("f", tmp.size, color);
        QImage m(tmp.size, QImage::Format_Grayscale8);
        m.fill(0);
        QPainter p(&m);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(-l->offset, selMask);
        p.end();
        fill.mask = m;
        fill.opacity = opacity;
        fill.blend = mode;
        fill.clipped = l->lockAlpha;
        tmp.layers << base << fill;
        l->image = flattenDocument(tmp);
    }
    refresh();
    commit(tr("Remplir"));
    emit layersChanged();
}

void Editor::strokeSelected(const QColor &color, double width, int position)
{
    if (!m_doc.hasSelection())
        return;
    QString why;
    Layer *l = editableLayer(false, &why);
    if (!l) {
        emit message(why);
        return;
    }
    const QImage s = m_doc.selection;
    QImage ring;
    if (position == 1)
        ring = sel::combine(s, sel::contract(s, width), sel::Mode::Subtract);
    else if (position == 2)
        ring = sel::combine(sel::expand(s, width / 2), sel::contract(s, width / 2), sel::Mode::Subtract);
    else
        ring = sel::combine(sel::expand(s, width), s, sel::Mode::Subtract);
    const QImage saved = m_doc.selection;
    m_doc.selection = ring;
    fillSelected(color);
    m_doc.selection = saved;
    m_history[m_index].doc.selection = saved;
    m_history[m_index].name = tr("Contour");
    emit historyChanged();
}

// ---------------------------------------------------------------------------
// Image
// ---------------------------------------------------------------------------

namespace {

void transformLayers(QVector<Layer> &list, const std::function<void(Layer &)> &fn)
{
    for (Layer &l : list) {
        fn(l);
        transformLayers(l.children, fn);
    }
}

QImage transformedMask(const QImage &mask, const QSize &size, const QTransform &t, bool smooth)
{
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    QImage src(mask.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < mask.height(); ++y) {
        const uchar *s = mask.constScanLine(y);
        auto *d = reinterpret_cast<QRgb *>(src.scanLine(y));
        for (int x = 0; x < mask.width(); ++x)
            d[x] = qRgba(s[x], s[x], s[x], 255);
    }
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    p.setTransform(t);
    p.drawImage(0, 0, src);
    p.end();
    QImage g(size, QImage::Format_Grayscale8);
    for (int y = 0; y < size.height(); ++y) {
        const auto *s = reinterpret_cast<const QRgb *>(out.constScanLine(y));
        uchar *d = g.scanLine(y);
        for (int x = 0; x < size.width(); ++x)
            d[x] = uchar(qRed(s[x]));
    }
    return g;
}

} // namespace

void Editor::resizeImage(const QSize &size, bool smooth)
{
    if (size.isEmpty() || size == m_doc.size)
        return;
    const double sx = double(size.width()) / m_doc.size.width(), sy = double(size.height()) / m_doc.size.height();
    QTransform t = QTransform::fromScale(sx, sy);
    const QSize old = m_doc.size;
    transformLayers(m_doc.layers, [&](Layer &l) {
        if (l.type == LayerType::Pixel && !l.image.isNull()) {
            const QSize ns(std::max(1, int(std::round(l.image.width() * sx))), std::max(1, int(std::round(l.image.height() * sy))));
            l.image = l.image.scaled(ns, Qt::IgnoreAspectRatio, smooth ? Qt::SmoothTransformation : Qt::FastTransformation);
            l.offset = QPoint(int(std::round(l.offset.x() * sx)), int(std::round(l.offset.y() * sy)));
        } else if (l.type == LayerType::Text) {
            l.text.pos = QPointF(l.text.pos.x() * sx, l.text.pos.y() * sy);
            l.text.size *= std::sqrt(sx * sy);
            l.text.boxWidth *= sx;
            l.text.letterSpacing *= sx;
        } else if (l.type == LayerType::Shape) {
            l.shape.rect = t.mapRect(l.shape.rect);
            l.shape.strokeWidth *= std::sqrt(sx * sy);
            l.shape.radius *= std::sqrt(sx * sy);
        }
        if (l.hasMask())
            l.mask = transformedMask(l.mask, size, t, smooth);
        for (int i = 0; i < int(Effect::Count); ++i)
            for (const char *k : {"size", "distance", "spread"})
                if (l.style.params[i].contains(k))
                    l.style.params[i][k] = l.style.params[i][k].toDouble() * std::sqrt(sx * sy);
    });
    if (m_doc.hasSelection())
        m_doc.selection = transformedMask(m_doc.selection, size, t, smooth);
    m_doc.size = size;
    Q_UNUSED(old)
    updateOutline();
    refresh();
    commit(tr("Taille de l'image"));
    emit documentResized();
    emit layersChanged();
    emit selectionChanged();
}

void Editor::resizeCanvas(const QSize &size, int anchor, const QColor &fill)
{
    if (size.isEmpty() || size == m_doc.size)
        return;
    const int ax = anchor % 3, ay = anchor / 3;
    const QPoint d((size.width() - m_doc.size.width()) * ax / 2, (size.height() - m_doc.size.height()) * ay / 2);
    transformLayers(m_doc.layers, [&](Layer &l) {
        translateLayer(l, d, false);
        if (l.hasMask()) {
            QImage m(size, QImage::Format_Grayscale8);
            m.fill(255);
            QPainter p(&m);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(d, l.mask);
            p.end();
            l.mask = m;
        }
    });
    if (m_doc.hasSelection()) {
        QImage m = sel::empty(size);
        QPainter p(&m);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(d, m_doc.selection);
        p.end();
        m_doc.selection = m;
    }
    // Couleur d'extension : un calque d'arrière-plan sous l'image.
    const QSize old = m_doc.size;
    m_doc.size = size;
    if (fill.isValid() && fill.alpha() > 0) {
        Layer bg = makePixelLayer(tr("Extension du canevas"), size, fill);
        QPainter p(&bg.image);
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.fillRect(QRect(d, old), Qt::transparent);
        p.end();
        m_doc.layers.prepend(bg);
    }
    updateOutline();
    refresh();
    commit(tr("Taille de la zone de travail"));
    emit documentResized();
    emit layersChanged();
    emit selectionChanged();
}

void Editor::rotateCanvas(int degrees)
{
    degrees = ((degrees % 360) + 360) % 360;
    if (degrees == 0)
        return;
    const QSize old = m_doc.size;
    const QSize size = degrees == 180 ? old : old.transposed();
    QTransform t;
    if (degrees == 90)
        t = QTransform(0, 1, -1, 0, old.height(), 0);
    else if (degrees == 270)
        t = QTransform(0, -1, 1, 0, 0, old.width());
    else
        t = QTransform(-1, 0, 0, -1, old.width(), old.height());
    transformLayers(m_doc.layers, [&](Layer &l) {
        if (l.isVector() && l.type != LayerType::Fill)
            rasterize(l, old);
        if (l.type == LayerType::Pixel && !l.image.isNull()) {
            const QRect r = t.mapRect(QRect(l.offset, l.image.size()));
            QTransform rot;
            rot.rotate(degrees);
            l.image = l.image.transformed(rot);
            l.offset = r.topLeft();
        }
        if (l.type == LayerType::Fill)
            l.fill.angle -= degrees;
        if (l.hasMask())
            l.mask = transformedMask(l.mask, size, t, false);
    });
    if (m_doc.hasSelection())
        m_doc.selection = transformedMask(m_doc.selection, size, t, false);
    m_doc.size = size;
    updateOutline();
    refresh();
    commit(tr("Rotation de l'image"));
    emit documentResized();
    emit layersChanged();
    emit selectionChanged();
}

void Editor::flipCanvas(bool horizontal)
{
    const QSize s = m_doc.size;
    const QTransform t = horizontal ? QTransform(-1, 0, 0, 1, s.width(), 0) : QTransform(1, 0, 0, -1, 0, s.height());
    transformLayers(m_doc.layers, [&](Layer &l) {
        if (l.type == LayerType::Text || l.type == LayerType::Shape)
            rasterize(l, s);
        if (l.type == LayerType::Pixel && !l.image.isNull()) {
            const QRect r = t.mapRect(QRect(l.offset, l.image.size()));
            l.image = l.image.mirrored(horizontal, !horizontal);
            l.offset = r.topLeft();
        }
        if (l.type == LayerType::Fill)
            l.fill.angle = horizontal ? 180 - l.fill.angle : -l.fill.angle;
        if (l.hasMask())
            l.mask = l.mask.mirrored(horizontal, !horizontal);
    });
    if (m_doc.hasSelection())
        m_doc.selection = m_doc.selection.mirrored(horizontal, !horizontal);
    updateOutline();
    refresh();
    commit(horizontal ? tr("Symétrie horizontale de l'image") : tr("Symétrie verticale de l'image"));
    emit layersChanged();
    emit selectionChanged();
}

void Editor::crop(const QRect &rectIn)
{
    const QRect rect = rectIn.normalized();
    if (rect.width() < 1 || rect.height() < 1)
        return;
    const QPoint d = -rect.topLeft();
    transformLayers(m_doc.layers, [&](Layer &l) {
        translateLayer(l, d, false);
        if (l.type == LayerType::Pixel && !l.image.isNull()) {
            // Les pixels hors cadre sont supprimés.
            const QRect keep = QRect(l.offset, l.image.size()).intersected(QRect(QPoint(0, 0), rect.size()));
            if (keep.isEmpty()) {
                l.image = blankLayerImage(QSize(1, 1));
                l.offset = {};
            } else {
                l.image = l.image.copy(keep.translated(-l.offset));
                l.offset = keep.topLeft();
            }
        }
        if (l.hasMask())
            l.mask = l.mask.copy(rect);
    });
    if (m_doc.hasSelection())
        m_doc.selection = m_doc.selection.copy(rect);
    m_doc.size = rect.size();
    if (m_doc.hasSelection() && sel::isEmpty(m_doc.selection))
        m_doc.selection = QImage();
    updateOutline();
    refresh();
    commit(tr("Recadrage"));
    emit documentResized();
    emit layersChanged();
    emit selectionChanged();
}

void Editor::cropToSelection()
{
    if (!m_doc.hasSelection()) {
        emit message(tr("Faites d'abord une sélection."));
        return;
    }
    const QRect r = sel::bounds(m_doc.selection);
    m_doc.selection = QImage();
    crop(r);
}

void Editor::trim()
{
    const QRect r = ops::opaqueBounds(m_compositor.render(m_doc));
    if (r.isEmpty() || r == m_doc.rect())
        return;
    crop(r);
}

void Editor::flipLayer(bool horizontal)
{
    Layer *l = active();
    if (!l)
        return;
    const QRectF b = layerBounds(*l, m_doc.size);
    if (l->type == LayerType::Pixel) {
        l->image = l->image.mirrored(horizontal, !horizontal);
    } else if (l->type == LayerType::Shape) {
        l->shape.rotation = -l->shape.rotation;
        if (l->shape.kind == ShapeKind::Line || l->shape.kind == ShapeKind::Arrow) {
            QRectF r = l->shape.rect;
            if (horizontal)
                l->shape.rect = QRectF(QPointF(r.right(), r.top()), QPointF(r.left(), r.bottom()));
            else
                l->shape.rect = QRectF(QPointF(r.left(), r.bottom()), QPointF(r.right(), r.top()));
        }
    } else if (l->type == LayerType::Group) {
        emit message(tr("La symétrie d'un groupe n'est pas prise en charge : appliquez-la à chaque calque."));
        return;
    } else if (l->type == LayerType::Text) {
        rasterize(*l, m_doc.size);
        l->image = l->image.mirrored(horizontal, !horizontal);
    } else {
        return;
    }
    Q_UNUSED(b)
    refresh();
    commit(tr("Symétrie du calque"));
    emit layersChanged();
}

void Editor::alignActive(int how)
{
    Layer *l = active();
    if (!l || l->locked || l->lockPosition || l->type == LayerType::Adjustment || l->type == LayerType::Fill)
        return;
    QRectF b = layerBounds(*l, m_doc.size);
    if (l->type == LayerType::Pixel) {
        const QRect o = ops::opaqueBounds(l->image);
        if (o.isEmpty())
            return;
        b = QRectF(o.translated(l->offset));
    }
    QRectF target(QPointF(0, 0), QSizeF(m_doc.size));
    if (!sel::isEmpty(m_doc.selection))
        target = QRectF(sel::bounds(m_doc.selection));
    QPointF d;
    switch (how) {
    case 0: d.setX(target.left() - b.left()); break;
    case 1: d.setX(target.center().x() - b.center().x()); break;
    case 2: d.setX(target.right() - b.right()); break;
    case 3: d.setY(target.top() - b.top()); break;
    case 4: d.setY(target.center().y() - b.center().y()); break;
    case 5: d.setY(target.bottom() - b.bottom()); break;
    default: return;
    }
    const QPoint delta = d.toPoint();
    if (delta.isNull())
        return;
    translateLayer(*l, delta, true);
    refresh();
    commit(tr("Aligner"));
    emit layersChanged();
}

void Editor::rotateLayer(double degrees)
{
    Layer *l = active();
    if (!l)
        return;
    if (l->type == LayerType::Shape) {
        l->shape.rotation += degrees;
    } else if (l->type == LayerType::Text) {
        l->text.rotation += degrees;
    } else if (l->type == LayerType::Pixel && !l->image.isNull()) {
        const QRectF r(l->offset, l->image.size());
        QTransform t;
        t.rotate(degrees);
        const QImage img = l->image.transformed(t, Qt::SmoothTransformation);
        const QPointF c = r.center();
        l->image = img;
        l->offset = QPoint(int(std::round(c.x() - img.width() / 2.0)), int(std::round(c.y() - img.height() / 2.0)));
    } else {
        return;
    }
    refresh();
    commit(tr("Rotation du calque"));
    emit layersChanged();
}

// ---------------------------------------------------------------------------
// Réglages et filtres destructifs
// ---------------------------------------------------------------------------

bool Editor::canFilterActive(QString *why) const
{
    return const_cast<Editor *>(this)->editableLayer(true, why) != nullptr;
}

namespace {

// Applique « fn » à l'image (ou au masque) du calque, limité à la sélection.
void applyToTarget(Document &doc, Layer &l, bool mask, const std::function<QImage(const QImage &)> &fn)
{
    if (mask) {
        QImage asArgb(l.mask.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < l.mask.height(); ++y) {
            const uchar *s = l.mask.constScanLine(y);
            auto *d = reinterpret_cast<QRgb *>(asArgb.scanLine(y));
            for (int x = 0; x < l.mask.width(); ++x)
                d[x] = qRgba(s[x], s[x], s[x], 255);
        }
        QImage res = fn(asArgb);
        if (doc.hasSelection()) {
            QImage blended;
            ops::blendByMask(blended, asArgb, res, doc.selection, {});
            res = blended;
        }
        QImage g(l.mask.size(), QImage::Format_Grayscale8);
        for (int y = 0; y < g.height(); ++y) {
            const auto *s = reinterpret_cast<const QRgb *>(res.constScanLine(y));
            uchar *d = g.scanLine(y);
            for (int x = 0; x < g.width(); ++x)
                d[x] = uchar(qGray(qUnpremultiply(s[x])));
        }
        l.mask = g;
        return;
    }
    ensureCovers(l, doc.rect());
    QImage res = fn(l.image);
    if (doc.hasSelection()) {
        QImage blended;
        ops::blendByMask(blended, l.image, res, doc.selection, l.offset);
        res = blended;
    }
    if (l.lockAlpha) {
        // Transparence verrouillée : on garde l'alpha d'origine.
        for (int y = 0; y < res.height(); ++y) {
            auto *d = reinterpret_cast<QRgb *>(res.scanLine(y));
            const auto *s = reinterpret_cast<const QRgb *>(l.image.constScanLine(y));
            for (int x = 0; x < res.width(); ++x) {
                const QRgb u = qUnpremultiply(d[x]);
                d[x] = qPremultiply(qRgba(qRed(u), qGreen(u), qBlue(u), qAlpha(s[x])));
            }
        }
    }
    l.image = res;
}

} // namespace

void Editor::previewAdjustment(const Adjustment &adj)
{
    if (m_previewing)
        m_doc = m_history[m_index].doc;
    Layer *l = editableLayer(true);
    if (!l)
        return;
    applyToTarget(m_doc, *l, m_editMask, [&](const QImage &img) {
        QImage out = img.copy();
        applyAdjustment(out, adj);
        return out;
    });
    m_previewing = true;
    refresh();
}

void Editor::applyAdjustmentNow(const Adjustment &adj)
{
    previewAdjustment(adj);
    if (!m_previewing)
        return;
    commit(adjustmentName(adj.kind));
    emit layersChanged();
}

void Editor::previewFilter(const QString &key, const QVariantMap &params)
{
    if (m_previewing)
        m_doc = m_history[m_index].doc;
    Layer *l = editableLayer(true);
    if (!l)
        return;
    FilterContext ctx;
    ctx.foreground = m_ws->foreground();
    ctx.background = m_ws->background();
    applyToTarget(m_doc, *l, m_editMask, [&](const QImage &img) { return applyFilter(key, img, params, ctx); });
    m_previewing = true;
    refresh();
}

void Editor::applyFilterNow(const QString &key, const QVariantMap &params)
{
    QString why;
    if (!editableLayer(true, &why)) {
        emit message(why);
        return;
    }
    previewFilter(key, params);
    commit(filterName(key));
    emit layersChanged();
}

void Editor::cancelPreview()
{
    if (!m_previewing)
        return;
    revert();
}

} // namespace mt::photo
