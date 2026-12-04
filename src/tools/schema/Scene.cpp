#include "tools/schema/Scene.h"

#include "tools/schema/Illustrations.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QGraphicsPathItem>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPathStroker>
#include <QRegularExpression>
#include <QStyleOptionGraphicsItem>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::schema {

namespace {

constexpr double kZZone = -10;
constexpr double kZStructure = -5;
constexpr double kZCable = 1;
constexpr double kZDevice = 2;
constexpr double kZFixture = 3;
constexpr double kZNote = 5;
constexpr double kZGhost = 20;

bool snapEnabled()
{
    return !(QGuiApplication::keyboardModifiers() & Qt::AltModifier);
}

QPainterPath rotatedRect(const QSizeF &sz, double rotation, double inflate)
{
    QPainterPath p;
    p.addRect(QRectF(-sz.width() / 2 - inflate, -sz.height() / 2 - inflate, sz.width() + 2 * inflate,
                     sz.height() + 2 * inflate));
    QTransform t;
    t.rotate(rotation);
    return t.map(p);
}

// Rectangle « utile » d'un élément en coordonnées de scène (sans les étiquettes).
QRectF elementRect(const Element &e)
{
    const Template *t = e.tmpl();
    if (t && t->kind == Kind::Device)
        return QRectF(e.pos, geom::deviceSize(e));
    return rotatedRect(geom::symbolSize(e), e.rotation, 0).boundingRect().translated(e.pos);
}

} // namespace

// ===========================================================================
// Éléments
// ===========================================================================

class ElementItem : public QGraphicsItem
{
public:
    ElementItem(Scene *scene, const QString &uid) : m_scene(scene), m_uid(uid)
    {
        setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
        setAcceptHoverEvents(true);
        sync();
    }

    QString uid() const { return m_uid; }
    const Element *el() const { return m_scene->doc().element(m_uid); }
    bool isDevice() const
    {
        const Element *e = el();
        return e && e->tmpl() && e->tmpl()->kind == Kind::Device;
    }
    Kind kind() const
    {
        const Element *e = el();
        return e && e->tmpl() ? e->tmpl()->kind : Kind::Device;
    }

    void sync()
    {
        prepareGeometryChange();
        if (const Element *e = el()) {
            m_syncing = true;
            setPos(e->pos);
            m_syncing = false;
            const Kind k = kind();
            setZValue(k == Kind::Device ? kZDevice : k == Kind::Fixture ? kZFixture : kZStructure);
        }
        update();
    }

    QRectF boundingRect() const override
    {
        const Element *e = el();
        if (!e)
            return {};
        switch (kind()) {
        case Kind::Device: {
            const QSizeF s = geom::deviceSize(*e);
            return QRectF(-16, -8, s.width() + 32, s.height() + 18);
        }
        case Kind::Fixture: {
            const QSizeF s = geom::symbolSize(*e);
            const double r = std::hypot(s.width(), s.height()) / 2 + 60;
            return QRectF(-r, -r, 2 * r, 2 * r);
        }
        default: {
            const QSizeF s = geom::symbolSize(*e);
            return rotatedRect(s, e->rotation, 0).boundingRect().adjusted(-200, -30, 90, 30);
        }
        }
    }

    QPainterPath shape() const override
    {
        QPainterPath p;
        const Element *e = el();
        if (!e)
            return p;
        switch (kind()) {
        case Kind::Device:
            p.addRoundedRect(QRectF(QPointF(-8, 0), geom::deviceSize(*e) + QSizeF(16, 0)), 9, 9);
            return p;
        case Kind::Fixture:
            return rotatedRect(geom::symbolSize(*e), e->rotation, 6);
        default: {
            const Symbol sym = e->tmpl()->symbol;
            const QSizeF s = geom::symbolSize(*e);
            if (sym == Symbol::Stage || sym == Symbol::Audience) {
                // Seul le bord est cliquable : on peut sélectionner au lasso à l'intérieur.
                QPainterPathStroker st;
                st.setWidth(14);
                return st.createStroke(rotatedRect(s, e->rotation, 0));
            }
            return rotatedRect(s, e->rotation, 7);
        }
        }
    }

    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Element *e = el();
        if (!e)
            return;
        const bool sel = isSelected();
        switch (kind()) {
        case Kind::Device: {
            DeviceState st;
            st.selected = sel;
            st.hoverPort = m_hoverPort;
            st.connecting = m_scene->connecting() || (m_scene->drawingLine() && m_scene->lineTarget() == m_uid);
            for (const auto &c : m_scene->doc().cables) {
                if (c.fromEl == m_uid)
                    st.usedPorts.insert(c.fromPort);
                if (c.toEl == m_uid)
                    st.usedPorts.insert(c.toPort);
            }
            if (st.connecting)
                for (const auto &port : e->ports())
                    if (m_scene->isCandidate(m_uid, port.id))
                        st.candidatePorts.insert(port.id);
            drawDevice(*p, *e, m_scene->style(), st);
            // Poignées de tracé sur les bords d'un appareil en photo.
            if (!e->detailed && (m_hovered || m_scene->lineTool()) && !m_scene->drawingLine()) {
                p->save();
                p->setRenderHint(QPainter::Antialiasing);
                const QColor c = m_scene->lineColor();
                for (const QPointF &h : edgeHandles()) {
                    const bool hot = QLineF(h, m_hoverLocal).length() <= kHandleRadius + 3;
                    p->setPen(QPen(m_scene->style().canvas, 2));
                    p->setBrush(c);
                    p->drawEllipse(h, hot ? 7.0 : 5.5, hot ? 7.0 : 5.5);
                }
                p->restore();
            }
            break;
        }
        case Kind::Fixture:
            drawFixture(*p, *e, m_scene->style(), sel);
            break;
        default:
            drawStructure(*p, *e, m_scene->style(), sel);
            break;
        }
    }

    static constexpr double kHandleRadius = 7;

    // Poignées gauche / droite d'où l'on tire un trait (repère de l'appareil).
    QVector<QPointF> edgeHandles() const
    {
        const Element *e = el();
        if (!e || !isDevice() || e->detailed)
            return {};
        const QSizeF s = geom::deviceSize(*e);
        const double y = geom::kPictureImageH / 2 + 8;
        return {QPointF(0, y), QPointF(s.width(), y)};
    }

    bool onEdgeHandle(const QPointF &local) const
    {
        for (const QPointF &h : edgeHandles())
            if (QLineF(h, local).length() <= kHandleRadius + 3)
                return true;
        return false;
    }

    QString portAtLocal(const QPointF &local) const
    {
        const Element *e = el();
        if (!e || !isDevice() || !e->detailed)
            return {};
        for (const auto &port : e->ports())
            if (QLineF(geom::portLocalPos(*e, port), local).length() <= 9)
                return port.id;
        return {};
    }

    void setHoverPort(const QString &port)
    {
        if (port == m_hoverPort)
            return;
        m_hoverPort = port;
        update();
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemPositionChange && !m_syncing && snapEnabled()) {
            QPointF p = value.toPointF();
            return QPointF(geom::snap(p.x()), geom::snap(p.y()));
        }
        if (change == ItemPositionHasChanged && !m_syncing) {
            if (Element *e = m_scene->doc().element(m_uid)) {
                e->pos = pos();
                m_scene->elementMoved(m_uid);
            }
        }
        if (change == ItemSelectedHasChanged)
            update();
        return QGraphicsItem::itemChange(change, value);
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *ev) override
    {
        m_pressPos = pos();
        if (ev->button() == Qt::LeftButton && onEdgeHandle(ev->pos())) {
            m_lining = true;
            m_scene->beginLine(m_uid, ev->scenePos());
            ev->accept();
            return;
        }
        if (ev->button() == Qt::LeftButton) {
            const QString port = portAtLocal(ev->pos());
            if (!port.isEmpty()) {
                m_wiring = true;
                m_scene->beginConnect(m_uid, port, ev->scenePos());
                ev->accept();
                return;
            }
        }
        QGraphicsItem::mousePressEvent(ev);
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *ev) override
    {
        if (m_wiring) {
            m_scene->updateConnect(ev->scenePos());
            return;
        }
        if (m_lining) {
            m_scene->updateLine(ev->scenePos());
            return;
        }
        QGraphicsItem::mouseMoveEvent(ev);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *ev) override
    {
        if (m_wiring) {
            m_wiring = false;
            m_scene->endConnect(ev->scenePos());
            return;
        }
        if (m_lining) {
            m_lining = false;
            m_scene->endLine(ev->scenePos());
            return;
        }
        QGraphicsItem::mouseReleaseEvent(ev);
        m_scene->itemReleased(pos() != m_pressPos);
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *) override { emit m_scene->editRequested(m_uid); }

    void hoverEnterEvent(QGraphicsSceneHoverEvent *ev) override
    {
        m_hovered = true;
        hoverMoveEvent(ev);
    }

    void hoverMoveEvent(QGraphicsSceneHoverEvent *ev) override
    {
        const bool wasOnHandle = onEdgeHandle(m_hoverLocal);
        m_hoverLocal = ev->pos();
        if (onEdgeHandle(m_hoverLocal) != wasOnHandle)
            update();
        if (onEdgeHandle(m_hoverLocal)) {
            setCursor(Qt::CrossCursor);
            setToolTip(QObject::tr("Glissez pour tracer un câble vers un autre appareil"));
            return;
        }
        const QString port = portAtLocal(ev->pos());
        setHoverPort(port);
        if (!port.isEmpty()) {
            setCursor(Qt::CrossCursor);
            if (const auto pt = el()->port(port))
                setToolTip(QStringLiteral("<b>%1</b><br>%2 · %3")
                               .arg(pt->label.toHtmlEscaped(), signalInfo(pt->signal).name,
                                    pt->dir == Dir::In    ? QObject::tr("entrée")
                                    : pt->dir == Dir::Out ? QObject::tr("sortie")
                                                          : QObject::tr("bidirectionnel")));
        } else {
            unsetCursor();
            const Element *e = el();
            const Template *t = e ? e->tmpl() : nullptr;
            if (t)
                setToolTip(QStringLiteral("<b>%1</b><br>%2 %3<br><i>%4</i>")
                               .arg(e->label.toHtmlEscaped(), t->maker.toHtmlEscaped(), t->name.toHtmlEscaped(),
                                    t->description.toHtmlEscaped()));
        }
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hovered = false;
        m_hoverLocal = QPointF(-1000, -1000);
        setHoverPort({});
        unsetCursor();
        update();
    }

private:
    Scene *m_scene;
    QString m_uid;
    QString m_hoverPort;
    QPointF m_pressPos;
    QPointF m_hoverLocal{-1000, -1000};
    bool m_hovered = false;
    bool m_wiring = false;
    bool m_lining = false;
    bool m_syncing = false;
};

// ===========================================================================
// Câbles
// ===========================================================================

class CableItem : public QGraphicsItem
{
public:
    CableItem(Scene *scene, const QString &uid) : m_scene(scene), m_uid(uid)
    {
        setFlags(ItemIsSelectable);
        setAcceptHoverEvents(true);
        setZValue(kZCable);
        recompute();
    }

    QString uid() const { return m_uid; }

    void recompute()
    {
        prepareGeometryChange();
        m_path = QPainterPath();
        const Document &d = m_scene->doc();
        const int i = d.indexOfCable(m_uid);
        if (i < 0)
            return;
        const Cable &c = d.cables[i];
        if (!geom::cableEnds(d, c, &m_a, &m_da, &m_b, &m_db))
            return;
        m_path = geom::cablePath(m_a, m_da, m_b, m_db, c.bend, c.style);
        m_arrow = false;
        if (!c.isSimple())
            if (const Element *b = d.element(c.toEl))
                if (const auto pb = b->port(c.toPort))
                    m_arrow = pb->dir == Dir::In;
        update();
    }

    QRectF boundingRect() const override { return m_path.boundingRect().adjusted(-80, -16, 80, 16); }

    QPainterPath shape() const override
    {
        QPainterPathStroker st;
        const Cable *c = m_scene->doc().cable(m_uid);
        st.setWidth(c && c->isSimple() ? std::max(10.0, c->width + 6) : 10.0);
        QPainterPath shape = st.createStroke(m_path);
        if (c && c->fromEl.isEmpty())
            shape.addEllipse(m_a, 8, 8);
        if (c && c->toEl.isEmpty())
            shape.addEllipse(m_b, 8, 8);
        return shape;
    }

    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Document &d = m_scene->doc();
        const int i = d.indexOfCable(m_uid);
        if (i < 0)
            return;
        const Cable &c = d.cables[i];
        if (c.isSimple()) {
            const Qt::PenStyle st = c.dash == 1 ? Qt::DashLine : c.dash == 2 ? Qt::DotLine : Qt::SolidLine;
            drawCable(*p, m_path, c.color.isValid() ? c.color : QColor(0x3B, 0x82, 0xF6), st, isSelected(), m_hover,
                      c.label, m_scene->style(), false, c.width);
            // Extrémités libres : petites pastilles (déplaçables quand le trait est sélectionné).
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(m_scene->style().canvas, 1.5));
            p->setBrush(c.color.isValid() ? c.color : QColor(0x3B, 0x82, 0xF6));
            const double r = isSelected() ? 6 : std::max(3.0, c.width * 0.9);
            if (c.fromEl.isEmpty())
                p->drawEllipse(m_a, r, r);
            if (c.toEl.isEmpty())
                p->drawEllipse(m_b, r, r);
            p->restore();
            return;
        }
        const auto &info = signalInfo(d.cableSignal(c));
        drawCable(*p, m_path, c.color.isValid() ? c.color : info.color, info.style, isSelected(), m_hover, c.label,
                  m_scene->style(), m_arrow);
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemSelectedHasChanged)
            update();
        return QGraphicsItem::itemChange(change, value);
    }

    void hoverEnterEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hover = true;
        const Document &d = m_scene->doc();
        const int i = d.indexOfCable(m_uid);
        if (i >= 0) {
            const Cable &c = d.cables[i];
            const Element *a = d.element(c.fromEl);
            const Element *b = d.element(c.toEl);
            const auto pa = a ? a->port(c.fromPort) : std::nullopt;
            const auto pb = b ? b->port(c.toPort) : std::nullopt;
            if (pa && pb)
                setToolTip(QStringLiteral("%1 · %2  →  %3 · %4<br><i>%5</i>")
                               .arg(a->label.toHtmlEscaped(), pa->label.toHtmlEscaped(), b->label.toHtmlEscaped(),
                                    pb->label.toHtmlEscaped(), signalInfo(pa->signal).name));
            else if (c.isSimple())
                setToolTip(QStringLiteral("<b>%1</b><br>%2  —  %3")
                               .arg((c.label.isEmpty() ? QObject::tr("Liaison") : c.label).toHtmlEscaped(),
                                    a ? a->label.toHtmlEscaped() : QObject::tr("point libre"),
                                    b ? b->label.toHtmlEscaped() : QObject::tr("point libre")));
        }
        update();
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hover = false;
        update();
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *ev) override
    {
        const bool wasSelected = isSelected();
        QGraphicsItem::mousePressEvent(ev);
        Cable *c = m_scene->doc().cable(m_uid);
        // Extrémité libre d'un trait : on la déplace.
        if (ev->button() == Qt::LeftButton && c && c->isSimple()) {
            m_endDrag = 0;
            if (c->fromEl.isEmpty() && QLineF(ev->scenePos(), m_a).length() <= 9)
                m_endDrag = 1;
            else if (c->toEl.isEmpty() && QLineF(ev->scenePos(), m_b).length() <= 9)
                m_endDrag = 2;
            if (m_endDrag) {
                m_startEnd = m_endDrag == 1 ? c->freeA : c->freeB;
                setCursor(Qt::SizeAllCursor);
                return;
            }
        }
        if (ev->button() == Qt::LeftButton && wasSelected && c && c->style != CableStyle::Straight) {
            m_dragging = true;
            m_startBend = c->bend;
            m_pressScene = ev->scenePos();
            m_horizontal = geom::bendIsHorizontalDrag(m_a, m_da, m_b, m_db) || c->style == CableStyle::Curved;
            setCursor(m_horizontal ? Qt::SizeHorCursor : Qt::SizeVerCursor);
        }
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *ev) override
    {
        if (m_endDrag) {
            if (Cable *c = m_scene->doc().cable(m_uid)) {
                QPointF p = ev->scenePos();
                if (snapEnabled())
                    p = QPointF(geom::snap(p.x()), geom::snap(p.y()));
                (m_endDrag == 1 ? c->freeA : c->freeB) = p;
                recompute();
            }
            return;
        }
        if (!m_dragging)
            return;
        Cable *c = m_scene->doc().cable(m_uid);
        if (!c)
            return;
        const QPointF d = ev->scenePos() - m_pressScene;
        const double delta = m_horizontal ? d.x() : d.y();
        c->bend = geom::snap(m_startBend + (c->style == CableStyle::Curved ? delta * 2 : delta), 5);
        recompute();
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *ev) override
    {
        QGraphicsItem::mouseReleaseEvent(ev);
        if (m_endDrag) {
            Cable *c = m_scene->doc().cable(m_uid);
            const QPointF now = c ? (m_endDrag == 1 ? c->freeA : c->freeB) : m_startEnd;
            m_endDrag = 0;
            unsetCursor();
            if (now != m_startEnd)
                m_scene->commit();
            return;
        }
        if (m_dragging) {
            m_dragging = false;
            unsetCursor();
            Cable *c = m_scene->doc().cable(m_uid);
            if (c && c->bend != m_startBend)
                m_scene->commit();
        }
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *) override { emit m_scene->editRequested(m_uid); }

private:
    Scene *m_scene;
    QString m_uid;
    QPainterPath m_path;
    QPointF m_a, m_b;
    int m_da = 1, m_db = -1;
    bool m_arrow = true;
    bool m_hover = false;
    bool m_dragging = false;
    bool m_horizontal = true;
    double m_startBend = 0;
    QPointF m_pressScene;
    int m_endDrag = 0;          // 1 = extrémité A, 2 = extrémité B
    QPointF m_startEnd;
};

// ===========================================================================
// Annotations
// ===========================================================================

class NoteItem : public QGraphicsItem
{
public:
    NoteItem(Scene *scene, const QString &uid) : m_scene(scene), m_uid(uid)
    {
        setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
        setAcceptHoverEvents(true);
        sync();
    }

    QString uid() const { return m_uid; }
    const Note *note() const
    {
        const int i = m_scene->doc().indexOfNote(m_uid);
        return i < 0 ? nullptr : &m_scene->doc().notes[i];
    }

    void sync()
    {
        prepareGeometryChange();
        if (const Note *n = note()) {
            m_syncing = true;
            setPos(n->rect.topLeft());
            m_syncing = false;
            setZValue(n->kind == NoteKind::Zone ? kZZone : kZNote);
        }
        update();
    }

    QSizeF size() const
    {
        const Note *n = note();
        return n ? noteSize(*n, m_scene->doc()) : QSizeF();
    }

    QRectF boundingRect() const override { return QRectF(QPointF(-4, -16), size() + QSizeF(12, 24)); }

    QPainterPath shape() const override
    {
        QPainterPath p;
        const Note *n = note();
        if (!n)
            return p;
        const QRectF r(QPointF(0, 0), size());
        if (n->kind == NoteKind::Zone) {
            QPainterPath border;
            border.addRoundedRect(r, 16, 16);
            QPainterPathStroker st;
            st.setWidth(12);
            p = st.createStroke(border);
            p.addRect(QRectF(14, -14, 40 + n->text.size() * 9, 28));
            p.addRect(handleRect());
            return p;
        }
        p.addRect(r.adjusted(-2, -2, 2, 2));
        return p;
    }

    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const Note *n = note();
        if (!n)
            return;
        drawNote(*p, *n, m_scene->doc(), m_scene->style(), isSelected());
        if (isSelected() && resizable()) {
            p->setPen(Qt::NoPen);
            p->setBrush(m_scene->style().selection);
            p->drawRoundedRect(handleRect().adjusted(2, 2, -2, -2), 2, 2);
        }
    }

protected:
    bool resizable() const
    {
        const Note *n = note();
        return n && n->kind != NoteKind::Text;
    }
    QRectF handleRect() const
    {
        const QSizeF s = size();
        return QRectF(s.width() - 8, s.height() - 8, 16, 16);
    }

    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemPositionChange && !m_syncing && snapEnabled()) {
            const QPointF p = value.toPointF();
            return QPointF(geom::snap(p.x()), geom::snap(p.y()));
        }
        if (change == ItemPositionHasChanged && !m_syncing) {
            if (Note *n = m_scene->doc().note(m_uid))
                n->rect.moveTopLeft(pos());
        }
        if (change == ItemSelectedHasChanged)
            update();
        return QGraphicsItem::itemChange(change, value);
    }

    void hoverMoveEvent(QGraphicsSceneHoverEvent *ev) override
    {
        if (isSelected() && resizable() && handleRect().contains(ev->pos()))
            setCursor(Qt::SizeFDiagCursor);
        else
            unsetCursor();
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *ev) override
    {
        m_pressPos = pos();
        if (ev->button() == Qt::LeftButton && isSelected() && resizable() && handleRect().contains(ev->pos())) {
            m_resizing = true;
            m_startSize = note()->rect.size();
            m_pressScene = ev->scenePos();
            ev->accept();
            return;
        }
        QGraphicsItem::mousePressEvent(ev);
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *ev) override
    {
        if (m_resizing) {
            Note *n = m_scene->doc().note(m_uid);
            const QPointF d = ev->scenePos() - m_pressScene;
            prepareGeometryChange();
            n->rect.setSize(QSizeF(qMax(80.0, geom::snap(m_startSize.width() + d.x())),
                                   qMax(40.0, geom::snap(m_startSize.height() + d.y()))));
            update();
            return;
        }
        QGraphicsItem::mouseMoveEvent(ev);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *ev) override
    {
        if (m_resizing) {
            m_resizing = false;
            m_scene->commit();
            return;
        }
        QGraphicsItem::mouseReleaseEvent(ev);
        m_scene->itemReleased(pos() != m_pressPos);
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *) override { emit m_scene->editRequested(m_uid); }

private:
    Scene *m_scene;
    QString m_uid;
    QPointF m_pressPos, m_pressScene;
    QSizeF m_startSize;
    bool m_resizing = false;
    bool m_syncing = false;
};

// ===========================================================================
// Scène
// ===========================================================================

Scene::Scene(QObject *parent) : QGraphicsScene(parent), m_style(Style::darkStyle())
{
    setItemIndexMethod(QGraphicsScene::NoIndex);
    setDocument(Document::blank(Mode::Video));
}

void Scene::setDocument(const Document &doc)
{
    m_doc = doc;
    rebuild();
    m_history = {m_doc.toJson()};
    m_index = 0;
    m_modified = false;
    emit historyChanged();
    emit documentChanged();
}

void Scene::setStyle(const Style &s)
{
    m_style = s;
    update();
}

void Scene::setShowGrid(bool on)
{
    m_showGrid = on;
    update();
}

void Scene::setExporting(bool on)
{
    m_exporting = on;
    update();
}

void Scene::rebuild()
{
    const QStringList selected = selectedElements() + selectedCables() + selectedNotes();
    m_ghost = nullptr;
    clear();
    m_elements.clear();
    m_cables.clear();
    m_notes.clear();
    for (const auto &n : m_doc.notes) {
        auto *it = new NoteItem(this, n.uid);
        addItem(it);
        m_notes.insert(n.uid, it);
    }
    for (const auto &e : m_doc.elements) {
        auto *it = new ElementItem(this, e.uid);
        addItem(it);
        m_elements.insert(e.uid, it);
    }
    for (const auto &c : m_doc.cables) {
        auto *it = new CableItem(this, c.uid);
        addItem(it);
        m_cables.insert(c.uid, it);
    }
    selectUids(selected);
}

void Scene::refreshElement(const QString &uid)
{
    if (auto *it = m_elements.value(uid))
        it->sync();
    updateCablesOf(uid);
}

void Scene::refreshCable(const QString &uid)
{
    if (auto *it = m_cables.value(uid))
        it->recompute();
}

void Scene::refreshNote(const QString &uid)
{
    if (auto *it = m_notes.value(uid))
        it->sync();
}

void Scene::refreshAll()
{
    // Réconcilie les items avec le document : retire les disparus, crée les nouveaux.
    auto prune = [this](auto &map, auto exists) {
        for (auto it = map.begin(); it != map.end();) {
            if (!exists(it.key())) {
                removeItem(it.value());
                delete it.value();
                it = map.erase(it);
            } else {
                ++it;
            }
        }
    };
    prune(m_elements, [this](const QString &u) { return m_doc.indexOfElement(u) >= 0; });
    prune(m_cables, [this](const QString &u) { return m_doc.indexOfCable(u) >= 0; });
    prune(m_notes, [this](const QString &u) { return m_doc.indexOfNote(u) >= 0; });
    for (const auto &n : m_doc.notes)
        if (!m_notes.contains(n.uid)) {
            auto *it = new NoteItem(this, n.uid);
            addItem(it);
            m_notes.insert(n.uid, it);
        }
    for (const auto &e : m_doc.elements)
        if (!m_elements.contains(e.uid)) {
            auto *it = new ElementItem(this, e.uid);
            addItem(it);
            m_elements.insert(e.uid, it);
        }
    for (const auto &c : m_doc.cables)
        if (!m_cables.contains(c.uid)) {
            auto *it = new CableItem(this, c.uid);
            addItem(it);
            m_cables.insert(c.uid, it);
        }
    for (auto *it : std::as_const(m_elements))
        it->sync();
    for (auto *it : std::as_const(m_cables))
        it->recompute();
    for (auto *it : std::as_const(m_notes))
        it->sync();
    update();
}

void Scene::updateCablesOf(const QString &elementUid)
{
    for (const auto &c : m_doc.cables)
        if (c.fromEl == elementUid || c.toEl == elementUid)
            if (auto *it = m_cables.value(c.uid))
                it->recompute();
}

void Scene::elementMoved(const QString &uid)
{
    updateCablesOf(uid);
}

void Scene::noteMoved(const QString &) {}

void Scene::itemReleased(bool moved)
{
    if (moved)
        commit();
}

QStringList Scene::selectedElements() const
{
    QStringList out;
    for (auto it = m_elements.cbegin(); it != m_elements.cend(); ++it)
        if (it.value()->isSelected())
            out << it.key();
    return out;
}

QStringList Scene::selectedCables() const
{
    QStringList out;
    for (auto it = m_cables.cbegin(); it != m_cables.cend(); ++it)
        if (it.value()->isSelected())
            out << it.key();
    return out;
}

QStringList Scene::selectedNotes() const
{
    QStringList out;
    for (auto it = m_notes.cbegin(); it != m_notes.cend(); ++it)
        if (it.value()->isSelected())
            out << it.key();
    return out;
}

void Scene::selectUids(const QStringList &uids)
{
    clearSelection();
    for (const auto &u : uids) {
        if (auto *e = m_elements.value(u))
            e->setSelected(true);
        else if (auto *c = m_cables.value(u))
            c->setSelected(true);
        else if (auto *n = m_notes.value(u))
            n->setSelected(true);
    }
}

// ---------------------------------------------------------------------------
// Historique
// ---------------------------------------------------------------------------

void Scene::commit()
{
    while (m_history.size() > m_index + 1)
        m_history.removeLast();
    m_history << m_doc.toJson();
    if (m_history.size() > 200)
        m_history.removeFirst();
    m_index = m_history.size() - 1;
    m_modified = true;
    update();
    emit historyChanged();
    emit documentChanged();
}

void Scene::restore(const QJsonObject &o)
{
    m_doc = Document::fromJson(o);
    rebuild();
    m_modified = true;
    emit historyChanged();
    emit documentChanged();
}

void Scene::undo()
{
    if (!canUndo())
        return;
    restore(m_history[--m_index]);
}

void Scene::redo()
{
    if (!canRedo())
        return;
    restore(m_history[++m_index]);
}

void Scene::setModified(bool m)
{
    m_modified = m;
    emit historyChanged();
}

// ---------------------------------------------------------------------------
// Édition
// ---------------------------------------------------------------------------

QString Scene::addFromTemplate(const QString &templateId, const QPointF &scenePos)
{
    const Template *t = Library::find(templateId);
    if (!t)
        return {};
    QPointF pos = scenePos;
    if (t->kind == Kind::Device) {
        Element probe;
        probe.templateId = templateId;
        probe.detailed = m_doc.detailedView;
        const QSizeF s = geom::deviceSize(probe);
        pos -= QPointF(s.width() / 2, probe.detailed ? geom::kHeader / 2 : s.height() / 2);
    }
    pos = QPointF(geom::snap(pos.x()), geom::snap(pos.y()));
    Element &e = m_doc.addElement(templateId, pos);
    if (t->kind == Kind::Device)
        e.photo = libraryPhoto(templateId);   // photo déjà choisie pour ce modèle
    const QString uid = e.uid;
    auto *it = new ElementItem(this, uid);
    addItem(it);
    m_elements.insert(uid, it);
    selectUids({uid});
    commit();
    return uid;
}

QString Scene::addNote(NoteKind kind, const QPointF &scenePos, const QString &text)
{
    Note n;
    n.uid = newUid();
    n.kind = kind;
    n.text = text;
    const QPointF p(geom::snap(scenePos.x()), geom::snap(scenePos.y()));
    switch (kind) {
    case NoteKind::Zone:
        n.rect = QRectF(p, QSizeF(400, 260));
        n.color = QColor(0x8B, 0x5C, 0xF6);
        if (n.text.isEmpty())
            n.text = tr("ZONE");
        break;
    case NoteKind::Legend: n.rect = QRectF(p, QSizeF(280, 60)); break;
    case NoteKind::TitleBlock: n.rect = QRectF(p, QSizeF(340, 130)); break;
    default:
        n.rect = QRectF(p, QSizeF(160, 24));
        n.fontSize = 16;
        if (n.text.isEmpty())
            n.text = tr("Texte");
        break;
    }
    m_doc.notes << n;
    auto *it = new NoteItem(this, n.uid);
    addItem(it);
    m_notes.insert(n.uid, it);
    selectUids({n.uid});
    commit();
    return n.uid;
}

void Scene::deleteSelection()
{
    const QStringList els = selectedElements();
    const QStringList cabs = selectedCables();
    const QStringList nts = selectedNotes();
    if (els.isEmpty() && cabs.isEmpty() && nts.isEmpty())
        return;
    for (const auto &u : els)
        m_doc.removeElement(u);
    for (const auto &u : cabs) {
        const int i = m_doc.indexOfCable(u);
        if (i >= 0)
            m_doc.cables.removeAt(i);
    }
    for (const auto &u : nts) {
        const int i = m_doc.indexOfNote(u);
        if (i >= 0)
            m_doc.notes.removeAt(i);
    }
    clearSelection();
    rebuild();
    commit();
}

QJsonObject Scene::selectionJson() const
{
    Document part;
    part.mode = m_doc.mode;
    const QStringList els = selectedElements();
    for (const auto &u : els)
        part.elements << *m_doc.element(u);
    for (const auto &c : m_doc.cables)
        if (els.contains(c.fromEl) && els.contains(c.toEl))
            part.cables << c;
        else if (c.isSimple() && (c.fromEl.isEmpty() || els.contains(c.fromEl))
                 && (c.toEl.isEmpty() || els.contains(c.toEl)) && (!c.fromEl.isEmpty() || !c.toEl.isEmpty()))
            part.cables << c;   // trait vers un point libre, suivi par sa sélection
    for (const auto &u : selectedNotes())
        part.notes << m_doc.notes[m_doc.indexOfNote(u)];
    return part.toJson();
}

void Scene::insertJson(const QJsonObject &o, const QPointF &offset)
{
    Document part = Document::fromJson(o);
    QHash<QString, QString> remap;
    QStringList fresh;
    for (auto &e : part.elements) {
        const QString nu = newUid();
        remap.insert(e.uid, nu);
        e.uid = nu;
        e.pos += offset;
        // Nouveau numéro pour les appareils (« CAM 1 » → « CAM 4 »).
        static const QRegularExpression re(QStringLiteral("^(.*) (\\d+)$"));
        const auto m = re.match(e.label);
        if (m.hasMatch()) {
            e.label = m_doc.nextLabel(m.captured(1));
        }
        if (e.channel > 0)
            e.channel = 0;
        e.address = 0;
        m_doc.elements << e;
        fresh << nu;
    }
    for (auto &c : part.cables) {
        c.uid = newUid();
        c.fromEl = remap.value(c.fromEl);
        c.toEl = remap.value(c.toEl);
        c.freeA += offset;
        c.freeB += offset;
        m_doc.cables << c;
        fresh << c.uid;
    }
    for (auto &n : part.notes) {
        n.uid = newUid();
        n.rect.translate(offset);
        m_doc.notes << n;
        fresh << n.uid;
    }
    rebuild();
    selectUids(fresh);
    commit();
}

void Scene::duplicateSelection()
{
    if (selectedElements().isEmpty() && selectedNotes().isEmpty())
        return;
    insertJson(selectionJson(), QPointF(40, 40));
}

void Scene::copySelection() const
{
    if (selectedElements().isEmpty() && selectedNotes().isEmpty())
        return;
    auto *mime = new QMimeData;
    const QByteArray data = QJsonDocument(selectionJson()).toJson(QJsonDocument::Compact);
    mime->setData(QString::fromLatin1(kMime), data);
    QGuiApplication::clipboard()->setMimeData(mime);
}

void Scene::paste(const QPointF *at)
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(QString::fromLatin1(kMime)))
        return;
    const QJsonObject o = QJsonDocument::fromJson(mime->data(QString::fromLatin1(kMime))).object();
    QPointF offset(40, 40);
    if (at) {
        // Colle le groupe centré sur le point demandé.
        const Document part = Document::fromJson(o);
        QRectF r;
        for (const auto &e : part.elements)
            r = r.united(elementRect(e));
        for (const auto &n : part.notes)
            r = r.united(n.rect);
        if (r.isValid())
            offset = *at - r.center();
        offset = QPointF(geom::snap(offset.x()), geom::snap(offset.y()));
    }
    insertJson(o, offset);
}

void Scene::align(Align a)
{
    struct Target { QString uid; bool note; QRectF r; };
    QVector<Target> targets;
    for (const auto &u : selectedElements())
        targets.push_back({u, false, elementRect(*m_doc.element(u))});
    for (const auto &u : selectedNotes()) {
        const Note &n = m_doc.notes[m_doc.indexOfNote(u)];
        targets.push_back({u, true, QRectF(n.rect.topLeft(), noteSize(n, m_doc))});
    }
    if (targets.size() < 2)
        return;
    QRectF all;
    for (const auto &t : targets)
        all = all.united(t.r);
    // Référence : le premier élément pour les centres, l'ensemble pour les bords.
    for (const auto &t : targets) {
        QPointF d;
        switch (a) {
        case Align::Left: d.setX(all.left() - t.r.left()); break;
        case Align::Right: d.setX(all.right() - t.r.right()); break;
        case Align::HCenter: d.setX(targets.first().r.center().x() - t.r.center().x()); break;
        case Align::Top: d.setY(all.top() - t.r.top()); break;
        case Align::Bottom: d.setY(all.bottom() - t.r.bottom()); break;
        case Align::VCenter: d.setY(targets.first().r.center().y() - t.r.center().y()); break;
        }
        if (t.note)
            m_doc.note(t.uid)->rect.translate(d);
        else
            m_doc.element(t.uid)->pos += d;
    }
    refreshAll();
    commit();
}

void Scene::distribute(Qt::Orientation o)
{
    QVector<QPair<QString, QRectF>> items;
    for (const auto &u : selectedElements())
        items.push_back({u, elementRect(*m_doc.element(u))});
    if (items.size() < 3) {
        emit message(tr("Sélectionnez au moins trois éléments à répartir."));
        return;
    }
    const bool h = o == Qt::Horizontal;
    std::sort(items.begin(), items.end(), [h](const auto &a, const auto &b) {
        return h ? a.second.center().x() < b.second.center().x() : a.second.center().y() < b.second.center().y();
    });
    // Espaces égaux entre les éléments.
    double total = 0;
    for (const auto &it : items)
        total += h ? it.second.width() : it.second.height();
    const double start = h ? items.first().second.left() : items.first().second.top();
    const double end = h ? items.last().second.right() : items.last().second.bottom();
    const double gap = (end - start - total) / (items.size() - 1);
    double cursor = start;
    for (const auto &it : items) {
        Element *e = m_doc.element(it.first);
        const double cur = h ? it.second.left() : it.second.top();
        const double delta = cursor - cur;
        e->pos += h ? QPointF(delta, 0) : QPointF(0, delta);
        cursor += (h ? it.second.width() : it.second.height()) + gap;
    }
    refreshAll();
    commit();
}

void Scene::rotateSelection(double degrees)
{
    bool any = false;
    for (const auto &u : selectedElements()) {
        Element *e = m_doc.element(u);
        if (e->tmpl()->kind == Kind::Device)
            continue;
        double r = std::fmod(e->rotation + degrees, 360.0);
        if (r > 180)
            r -= 360;
        if (r <= -180)
            r += 360;
        e->rotation = r;
        refreshElement(u);
        any = true;
    }
    if (any)
        commit();
}

void Scene::nudgeSelection(const QPointF &delta)
{
    const QStringList els = selectedElements();
    const QStringList nts = selectedNotes();
    if (els.isEmpty() && nts.isEmpty())
        return;
    for (const auto &u : els) {
        m_doc.element(u)->pos += delta;
        refreshElement(u);
    }
    for (const auto &u : nts) {
        m_doc.note(u)->rect.translate(delta);
        refreshNote(u);
    }
    commit();
}

void Scene::autoNumber()
{
    m_doc.autoNumberChannels();
    refreshAll();
    commit();
    emit message(tr("Circuits numérotés de la face au lointain, de jardin à cour."));
}

void Scene::autoAddress()
{
    m_doc.autoAddress();
    refreshAll();
    commit();
    emit message(tr("Adresses DMX attribuées dans l'ordre des circuits."));
}

QRectF Scene::contentRect() const
{
    QRectF r;
    for (auto *it : items())
        if (it != m_ghost)
            r = r.united(it->sceneBoundingRect());
    return r;
}

// ---------------------------------------------------------------------------
// Câblage
// ---------------------------------------------------------------------------

bool Scene::portAt(const QPointF &scenePos, QString *el, QString *port) const
{
    for (auto *it : items(QRectF(scenePos - QPointF(10, 10), QSizeF(20, 20)))) {
        if (auto *ei = dynamic_cast<ElementItem *>(it)) {
            const QString p = ei->portAtLocal(ei->mapFromScene(scenePos));
            if (!p.isEmpty()) {
                if (el)
                    *el = ei->uid();
                if (port)
                    *port = p;
                return true;
            }
        }
    }
    return false;
}

bool Scene::isCandidate(const QString &el, const QString &port) const
{
    return m_candidates.contains(el + QLatin1Char(':') + port);
}

void Scene::beginConnect(const QString &el, const QString &port, const QPointF &scenePos)
{
    m_connectEl = el;
    m_connectPort = port;
    m_candidates.clear();
    for (const auto &e : m_doc.elements) {
        if (e.uid == el)
            continue;
        for (const auto &p : e.ports())
            if (m_doc.canConnect(el, port, e.uid, p.id))
                m_candidates.insert(e.uid + QLatin1Char(':') + p.id);
    }
    m_ghost = new QGraphicsPathItem;
    m_ghost->setZValue(kZGhost);
    const auto p = m_doc.element(el)->port(port);
    QPen pen(signalInfo(p->signal).color, 2.4, Qt::DashLine, Qt::RoundCap);
    m_ghost->setPen(pen);
    addItem(m_ghost);
    for (auto *it : std::as_const(m_elements))
        if (it->isDevice())
            it->update();
    updateConnect(scenePos);
    emit message(m_candidates.isEmpty() ? tr("Aucun port libre compatible sur le schéma.")
                                        : tr("Relâchez sur un port en surbrillance pour poser le câble."));
}

void Scene::updateConnect(const QPointF &scenePos)
{
    if (!m_ghost)
        return;
    const Element *a = m_doc.element(m_connectEl);
    const auto pa = a ? a->port(m_connectPort) : std::nullopt;
    if (!pa)
        return;
    const QPointF start = geom::portScenePos(*a, *pa);
    const int da = geom::portDirection(*pa);
    QString el, port;
    QPointF end = scenePos;
    int db = -da;
    if (portAt(scenePos, &el, &port) && isCandidate(el, port)) {
        const Element *b = m_doc.element(el);
        const auto pb = b->port(port);
        end = geom::portScenePos(*b, *pb);
        db = geom::portDirection(*pb);
    }
    // Survol du port d'arrivée.
    for (auto *it : std::as_const(m_elements))
        it->setHoverPort(it->uid() == el ? port : (it->uid() == m_connectEl ? m_connectPort : QString()));
    m_ghost->setPath(geom::cablePath(start, da, end, db, 0, CableStyle::Orthogonal));
}

void Scene::endConnect(const QPointF &scenePos)
{
    QString el, port;
    const bool onPort = portAt(scenePos, &el, &port);
    if (m_ghost) {
        removeItem(m_ghost);
        delete m_ghost;
        m_ghost = nullptr;
    }
    const QString fromEl = m_connectEl, fromPort = m_connectPort;
    m_connectEl.clear();
    m_connectPort.clear();
    m_candidates.clear();
    for (auto *it : std::as_const(m_elements)) {
        it->setHoverPort({});
        it->update();
    }
    if (!onPort || (el == fromEl && port == fromPort))
        return;
    QString why;
    const QString uid = m_doc.connect(fromEl, fromPort, el, port, &why);
    if (uid.isEmpty()) {
        emit message(why);
        return;
    }
    auto *it = new CableItem(this, uid);
    addItem(it);
    m_cables.insert(uid, it);
    for (auto *ei : {m_elements.value(fromEl), m_elements.value(el)})
        if (ei)
            ei->update();
    commit();
    const Cable *c = m_doc.cable(uid);
    emit message(tr("Câble %1 posé : %2 → %3.")
                     .arg(signalInfo(m_doc.cableSignal(*c)).name, m_doc.element(c->fromEl)->label,
                          m_doc.element(c->toEl)->label));
}

// ---------------------------------------------------------------------------
// Traits de couleur
// ---------------------------------------------------------------------------

QVector<QColor> Scene::linePalette()
{
    return {QColor(0x3B, 0x82, 0xF6), QColor(0xEF, 0x44, 0x44), QColor(0x22, 0xC5, 0x5E), QColor(0xF5, 0x9E, 0x0B),
            QColor(0xA8, 0x55, 0xF7), QColor(0xEC, 0x48, 0x99), QColor(0x06, 0xB6, 0xD4), QColor(0xFA, 0xCC, 0x15),
            QColor(0xF9, 0x73, 0x16), QColor(0x94, 0xA3, 0xB8), QColor(0xFF, 0xFF, 0xFF), QColor(0x11, 0x18, 0x27)};
}

void Scene::setLineTool(bool on)
{
    if (m_lineTool == on)
        return;
    m_lineTool = on;
    for (auto *it : std::as_const(m_elements))
        it->setFlag(QGraphicsItem::ItemIsMovable, !on);
    for (auto *it : std::as_const(m_notes))
        it->setFlag(QGraphicsItem::ItemIsMovable, !on);
    if (on)
        emit message(tr("Glissez d'un appareil à un autre (ou vers un point libre) pour tracer un câble. Échap pour "
                        "terminer."));
    update();
    emit lineToolChanged(on);
}

QString Scene::elementAt(const QPointF &scenePos) const
{
    for (auto *it : items(scenePos)) {
        if (auto *ei = dynamic_cast<ElementItem *>(it))
            if (ei->shape().contains(ei->mapFromScene(scenePos)))
                return ei->uid();
    }
    return {};
}

void Scene::setDetailedView(bool on)
{
    m_doc.setDetailedView(on);
    m_doc.pruneCables();
    refreshAll();
    commit();
}

void Scene::beginLine(const QString &el, const QPointF &scenePos)
{
    m_lining = true;
    m_lineFrom = el;
    QPointF p = scenePos;
    if (el.isEmpty() && snapEnabled())
        p = QPointF(geom::snap(p.x()), geom::snap(p.y()));
    m_lineStart = p;
    m_lineTarget.clear();
    if (!m_ghost) {
        m_ghost = new QGraphicsPathItem;
        m_ghost->setZValue(kZGhost);
        addItem(m_ghost);
    }
    m_ghost->setPen(QPen(m_lineColor, m_lineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (auto *it : std::as_const(m_elements))
        it->update();
    updateLine(scenePos);
}

void Scene::updateLine(const QPointF &scenePos)
{
    if (!m_lining || !m_ghost)
        return;
    QString target = elementAt(scenePos);
    if (target == m_lineFrom)
        target.clear();
    if (target != m_lineTarget) {
        const QString old = m_lineTarget;
        m_lineTarget = target;
        for (const QString &u : {old, target})
            if (auto *it = m_elements.value(u))
                it->update();
    }
    Cable probe;
    probe.fromEl = m_lineFrom;
    probe.toEl = target;
    probe.freeA = m_lineStart;
    probe.freeB = target.isEmpty() && snapEnabled() ? QPointF(geom::snap(scenePos.x()), geom::snap(scenePos.y()))
                                                    : scenePos;
    QPointF a, b;
    int da = 1, db = -1;
    if (!geom::cableEnds(m_doc, probe, &a, &da, &b, &db))
        return;
    const CableStyle style = (!m_lineFrom.isEmpty() && !target.isEmpty()) ? CableStyle::Orthogonal : CableStyle::Straight;
    m_ghost->setPath(geom::cablePath(a, da, b, db, 0, style));
}

void Scene::endLine(const QPointF &scenePos)
{
    if (!m_lining)
        return;
    m_lining = false;
    if (m_ghost) {
        removeItem(m_ghost);
        delete m_ghost;
        m_ghost = nullptr;
    }
    QString target = elementAt(scenePos);
    if (target == m_lineFrom)
        target.clear();
    const QString from = m_lineFrom;
    m_lineFrom.clear();
    m_lineTarget.clear();
    for (auto *it : std::as_const(m_elements))
        it->update();
    QPointF end = scenePos;
    if (target.isEmpty() && snapEnabled())
        end = QPointF(geom::snap(end.x()), geom::snap(end.y()));
    // Simple clic sur un appareil sans glisser : pas de trait.
    if (target.isEmpty() && QLineF(m_lineStart, end).length() < 12)
        return;
    const QString uid = m_doc.addLine(from, m_lineStart, target, end, m_lineColor, m_lineWidth);
    if (uid.isEmpty())
        return;
    auto *it = new CableItem(this, uid);
    addItem(it);
    m_cables.insert(uid, it);
    commit();
    selectUids({uid});
}

void Scene::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    if (m_lineTool && event->button() == Qt::LeftButton) {
        // Sur l'extrémité libre d'un trait sélectionné : laisse le trait la déplacer.
        for (auto *it : items(event->scenePos()))
            if (auto *ci = dynamic_cast<CableItem *>(it))
                if (ci->isSelected() && ci->shape().contains(event->scenePos())) {
                    const Cable *c = m_doc.cable(ci->uid());
                    if (c && c->isSimple() && (c->fromEl.isEmpty() || c->toEl.isEmpty()))
                        return QGraphicsScene::mousePressEvent(event);
                }
        clearSelection();
        beginLine(elementAt(event->scenePos()), event->scenePos());
        event->accept();
        return;
    }
    QGraphicsScene::mousePressEvent(event);
}

void Scene::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if (m_lineTool && m_lining && !mouseGrabberItem()) {
        updateLine(event->scenePos());
        event->accept();
        return;
    }
    QGraphicsScene::mouseMoveEvent(event);
}

void Scene::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (m_lineTool && m_lining && !mouseGrabberItem()) {
        endLine(event->scenePos());
        event->accept();
        return;
    }
    QGraphicsScene::mouseReleaseEvent(event);
}

// ---------------------------------------------------------------------------
// Fond et clavier
// ---------------------------------------------------------------------------

void Scene::drawBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, m_style.canvas);
    if (!m_showGrid || m_exporting)
        return;
    const double scale = painter->worldTransform().m11();
    const double minor = 50, major = 250;
    painter->save();
    if (scale > 0.35) {
        painter->setPen(QPen(m_style.gridMinor, 0));
        for (double x = std::floor(rect.left() / minor) * minor; x < rect.right(); x += minor)
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        for (double y = std::floor(rect.top() / minor) * minor; y < rect.bottom(); y += minor)
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
    painter->setPen(QPen(m_style.gridMajor, 0));
    for (double x = std::floor(rect.left() / major) * major; x < rect.right(); x += major)
        painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    for (double y = std::floor(rect.top() / major) * major; y < rect.bottom(); y += major)
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    painter->restore();
}

void Scene::keyPressEvent(QKeyEvent *event)
{
    const double step = (event->modifiers() & Qt::ShiftModifier) ? 50 : 10;
    switch (event->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        deleteSelection();
        return;
    case Qt::Key_Escape:
        if (m_lineTool) {
            setLineTool(false);
            return;
        }
        break;
    case Qt::Key_Left: nudgeSelection({-step, 0}); return;
    case Qt::Key_Right: nudgeSelection({step, 0}); return;
    case Qt::Key_Up: nudgeSelection({0, -step}); return;
    case Qt::Key_Down: nudgeSelection({0, step}); return;
    case Qt::Key_R:
        if (!(event->modifiers() & Qt::ControlModifier)) {
            rotateSelection((event->modifiers() & Qt::ShiftModifier) ? -15 : 15);
            return;
        }
        break;
    default:
        break;
    }
    QGraphicsScene::keyPressEvent(event);
}

} // namespace mt::schema
