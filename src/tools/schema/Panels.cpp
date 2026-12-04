#include "tools/schema/Panels.h"

#include "core/Theme.h"
#include "tools/schema/Painter.h"
#include "tools/schema/Scene.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace mt::schema {

namespace {

constexpr int kIdRole = Qt::UserRole + 1;
constexpr int kMakerRole = Qt::UserRole + 2;

// Deux lignes par modèle : nom en gras, fabricant en gris.
class TemplateDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
    {
        if (!idx.parent().isValid())
            return QSize(opt.rect.width(), 30);
        return QSize(opt.rect.width(), 44);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = opt.rect;
        const bool selected = opt.state & QStyle::State_Selected;
        const bool hover = opt.state & QStyle::State_MouseOver;
        if (selected || hover) {
            p->setPen(Qt::NoPen);
            QColor c = theme::accent;
            c.setAlpha(selected ? 60 : 26);
            p->setBrush(c);
            p->drawRoundedRect(r.adjusted(2, 1, -4, -1), 7, 7);
        }
        if (!idx.parent().isValid()) {
            // Rubrique : pastille de couleur, titre, nombre de modèles.
            const QColor col = idx.data(Qt::DecorationRole).value<QColor>();
            p->setPen(Qt::NoPen);
            p->setBrush(col);
            p->drawEllipse(QPointF(r.left() + 10, r.center().y() + 1), 4, 4);
            QFont f = opt.font;
            f.setBold(true);
            p->setFont(f);
            p->setPen(theme::text);
            p->drawText(r.adjusted(22, 0, -36, 0), Qt::AlignVCenter | Qt::AlignLeft, idx.data().toString());
            f.setBold(false);
            p->setFont(f);
            p->setPen(theme::textMuted);
            p->drawText(r.adjusted(0, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight,
                        QString::number(idx.model()->rowCount(idx)));
        } else {
            const QIcon icon = idx.data(Qt::DecorationRole).value<QIcon>();
            icon.paint(p, QRect(r.left() + 4, r.top() + 4, 36, 36));
            QFont f = opt.font;
            f.setBold(true);
            p->setFont(f);
            p->setPen(theme::text);
            const QRect tr = r.adjusted(48, 5, -6, -r.height() / 2);
            p->drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
                        QFontMetrics(f).elidedText(idx.data().toString(), Qt::ElideRight, tr.width()));
            f.setBold(false);
            f.setPointSizeF(f.pointSizeF() * 0.88);
            p->setFont(f);
            p->setPen(theme::textMuted);
            const QRect mr = r.adjusted(48, r.height() / 2, -6, -5);
            p->drawText(mr, Qt::AlignLeft | Qt::AlignVCenter,
                        QFontMetrics(f).elidedText(idx.data(kMakerRole).toString(), Qt::ElideRight, mr.width()));
        }
        p->restore();
    }
};

QLabel *section(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("SectionTitle"));
    return l;
}

QLabel *muted(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("Muted"));
    l->setWordWrap(true);
    return l;
}

QFormLayout *form()
{
    auto *f = new QFormLayout;
    f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setHorizontalSpacing(10);
    f->setVerticalSpacing(8);
    return f;
}

void setSwatch(QPushButton *b, const QColor &c)
{
    if (c.isValid())
        b->setStyleSheet(QStringLiteral("QPushButton { background: %1; min-height: 18px; }").arg(c.name()));
    else
        b->setStyleSheet({});
    b->setText(c.isValid() ? QString() : QObject::tr("Par défaut"));
}

struct Gel
{
    QString code;
    QString name;
    QColor color;
};

const QVector<Gel> &gels()
{
    static const QVector<Gel> list = {
        {QStringLiteral("L201"), QObject::tr("Full CT Blue"), QColor(0xC4, 0xD8, 0xFF)},
        {QStringLiteral("L202"), QObject::tr("Half CT Blue"), QColor(0xDC, 0xE8, 0xFF)},
        {QStringLiteral("L203"), QObject::tr("Quarter CT Blue"), QColor(0xEC, 0xF2, 0xFF)},
        {QStringLiteral("L204"), QObject::tr("Full CT Orange"), QColor(0xFF, 0xC8, 0x8A)},
        {QStringLiteral("L205"), QObject::tr("Half CT Orange"), QColor(0xFF, 0xDD, 0xB0)},
        {QStringLiteral("L162"), QObject::tr("Bastard Amber"), QColor(0xFF, 0xD8, 0xB8)},
        {QStringLiteral("L147"), QObject::tr("Apricot"), QColor(0xFF, 0xB2, 0x7A)},
        {QStringLiteral("L101"), QObject::tr("Yellow"), QColor(0xFF, 0xE4, 0x5C)},
        {QStringLiteral("L106"), QObject::tr("Primary Red"), QColor(0xE8, 0x10, 0x1F)},
        {QStringLiteral("L128"), QObject::tr("Bright Pink"), QColor(0xFF, 0x4F, 0xA8)},
        {QStringLiteral("L180"), QObject::tr("Dark Lavender"), QColor(0x8A, 0x62, 0xD6)},
        {QStringLiteral("L136"), QObject::tr("Pale Lavender"), QColor(0xE2, 0xC8, 0xF0)},
        {QStringLiteral("L117"), QObject::tr("Steel Blue"), QColor(0xA8, 0xE0, 0xF0)},
        {QStringLiteral("L132"), QObject::tr("Medium Blue"), QColor(0x2E, 0x6F, 0xE0)},
        {QStringLiteral("L119"), QObject::tr("Dark Blue"), QColor(0x1D, 0x3F, 0xBF)},
        {QStringLiteral("L139"), QObject::tr("Primary Green"), QColor(0x1E, 0x9B, 0x3A)},
    };
    return list;
}

QSpinBox *spin(int min, int max, int value)
{
    auto *s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setKeyboardTracking(false);
    return s;
}

QDoubleSpinBox *dspin(double min, double max, double step, double value, const QString &suffix)
{
    auto *s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setSingleStep(step);
    s->setDecimals(1);
    s->setValue(value);
    s->setSuffix(suffix);
    s->setKeyboardTracking(false);
    return s;
}

} // namespace

// ===========================================================================
// Bibliothèque
// ===========================================================================

QStringList LibraryTree::mimeTypes() const
{
    return {QString::fromLatin1(Scene::kTemplateMime)};
}

QMimeData *LibraryTree::mimeData(const QList<QTreeWidgetItem *> &items) const
{
    if (items.isEmpty() || items.first()->data(0, kIdRole).toString().isEmpty())
        return nullptr;
    auto *m = new QMimeData;
    m->setData(QString::fromLatin1(Scene::kTemplateMime), items.first()->data(0, kIdRole).toString().toUtf8());
    return m;
}

LibraryPanel::LibraryPanel(QWidget *parent) : QWidget(parent)
{
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(10, 10, 6, 10);
    l->setSpacing(8);
    auto *title = section(tr("Bibliothèque"));
    l->addWidget(title);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Rechercher (EVS, HyperDeck, lyre…)"));
    m_search->setClearButtonEnabled(true);
    l->addWidget(m_search);
    m_scope = new QComboBox;
    m_scope->addItem(tr("Matériel du schéma"), 0);
    m_scope->addItem(tr("Régie vidéo"), 1);
    m_scope->addItem(tr("Plan de feu"), 2);
    m_scope->addItem(tr("Toute la bibliothèque"), 3);
    l->addWidget(m_scope);
    m_tree = new LibraryTree;
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(false);
    m_tree->setIndentation(0);
    m_tree->setDragEnabled(true);
    m_tree->setDragDropMode(QAbstractItemView::DragOnly);
    m_tree->setItemDelegate(new TemplateDelegate(m_tree));
    m_tree->setMouseTracking(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setExpandsOnDoubleClick(false);
    m_tree->setStyleSheet(QStringLiteral("QTreeWidget { background: transparent; } QTreeWidget::item { padding: 0; }"));
    l->addWidget(m_tree, 1);
    auto *hint = muted(tr("Glissez un élément sur le schéma, ou double-cliquez pour l'ajouter au centre."));
    l->addWidget(hint);

    connect(m_search, &QLineEdit::textChanged, this, &LibraryPanel::rebuild);
    connect(m_scope, &QComboBox::currentIndexChanged, this, &LibraryPanel::rebuild);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const QString id = it->data(0, kIdRole).toString();
        if (!id.isEmpty())
            emit templateActivated(id);
    });
    connect(m_tree, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem *it) {
        if (it->childCount())
            it->setExpanded(!it->isExpanded());
    });
    rebuild();
}

void LibraryPanel::setMode(Mode mode)
{
    m_mode = mode;
    rebuild();
}

void LibraryPanel::setFilterText(const QString &text)
{
    m_search->setText(text);
}

int LibraryPanel::visibleCount() const
{
    int n = 0;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        n += m_tree->topLevelItem(i)->childCount();
    return n;
}

void LibraryPanel::rebuild()
{
    m_tree->clear();
    const QString q = m_search->text().trimmed();
    const int scope = m_scope->currentData().toInt();
    QVector<Mode> modes;
    if (scope == 0)
        modes = {m_mode};
    else if (scope == 1)
        modes = {Mode::Video};
    else if (scope == 2)
        modes = {Mode::Lighting};
    else
        modes = {Mode::Video, Mode::Lighting};
    // En plan de feu, la régie vidéo reste utile pour une recherche précise.
    if (!q.isEmpty() && scope == 0)
        modes = {Mode::Video, Mode::Lighting};

    const Style st = theme::isDark() ? Style::darkStyle() : Style::lightStyle();
    for (Mode mode : modes) {
        for (const auto &cat : Library::categories(mode)) {
            QTreeWidgetItem *top = nullptr;
            for (const Template *t : Library::inCategory(cat)) {
                const QString hay = t->name + QLatin1Char(' ') + t->maker + QLatin1Char(' ') + t->category
                                    + QLatin1Char(' ') + t->description + QLatin1Char(' ') + t->shortName;
                if (!q.isEmpty() && !hay.contains(q, Qt::CaseInsensitive))
                    continue;
                if (!top) {
                    top = new QTreeWidgetItem(m_tree, {cat});
                    top->setData(0, Qt::DecorationRole, t->color);
                    top->setFlags(Qt::ItemIsEnabled);
                }
                auto *it = new QTreeWidgetItem(top, {t->name});
                it->setData(0, kIdRole, t->id);
                it->setData(0, kMakerRole, t->maker);
                it->setIcon(0, QIcon(templatePreview(*t, 36, st)));
                it->setToolTip(0, QStringLiteral("<b>%1</b> — %2<br>%3")
                                      .arg(t->name.toHtmlEscaped(), t->maker.toHtmlEscaped(),
                                           t->description.toHtmlEscaped()));
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            }
            if (top)
                top->setExpanded(!q.isEmpty() || m_tree->topLevelItemCount() <= 3);
        }
    }
}

// ===========================================================================
// Inspecteur
// ===========================================================================

Inspector::Inspector(Scene *scene, QWidget *parent) : QWidget(parent), m_scene(scene)
{
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
    l->addWidget(m_scroll);
    refresh();
}

void Inspector::focusText()
{
    if (m_firstText) {
        m_firstText->setFocus();
        if (auto *le = qobject_cast<QLineEdit *>(m_firstText.data()))
            le->selectAll();
    }
}

void Inspector::scheduleRefresh()
{
    if (m_pending)
        return;
    m_pending = true;
    // Différé : la sélection peut changer pendant un signal émis par un champ de l'inspecteur.
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        refresh();
    });
}

void Inspector::refresh()
{
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("SchemaInspector"));
    content->setStyleSheet(QStringLiteral("#SchemaInspector { background: transparent; }"));
    auto *l = new QVBoxLayout(content);
    l->setContentsMargins(12, 12, 12, 12);
    l->setSpacing(10);
    m_firstText = nullptr;

    const QStringList els = m_scene->selectedElements();
    const QStringList cabs = m_scene->selectedCables();
    const QStringList nts = m_scene->selectedNotes();
    const int total = els.size() + cabs.size() + nts.size();
    if (total == 0)
        buildDocument(l);
    else if (total > 1)
        buildMulti(l, total);
    else if (!els.isEmpty())
        buildElement(l, els.first());
    else if (!cabs.isEmpty())
        buildCable(l, cabs.first());
    else
        buildNote(l, nts.first());
    l->addStretch(1);

    m_scroll->setWidget(content); // supprime l'ancien contenu
    m_content = content;
}

void Inspector::buildDocument(QVBoxLayout *l)
{
    Document &d = m_scene->doc();
    l->addWidget(section(d.mode == Mode::Lighting ? tr("Plan de feu") : tr("Synoptique de régie")));
    auto *f = form();
    struct Field { QString label; QString *value; };
    const QVector<Field> fields = {{tr("Titre"), &d.title},
                                   {tr("Lieu"), &d.venue},
                                   {tr("Auteur"), &d.author},
                                   {tr("Date"), &d.date},
                                   {tr("Révision"), &d.revision}};
    for (const auto &fd : fields) {
        auto *le = new QLineEdit(*fd.value);
        QString *target = fd.value;
        connect(le, &QLineEdit::textEdited, this, [this, target](const QString &t) {
            *target = t;
            m_scene->update();
        });
        connect(le, &QLineEdit::editingFinished, m_scene, &Scene::commit);
        f->addRow(fd.label, le);
        if (!m_firstText)
            m_firstText = le;
    }
    l->addLayout(f);

    l->addWidget(section(tr("Affichage")));
    auto addCheck = [&](const QString &text, bool Style::*member) {
        auto *cb = new QCheckBox(text);
        cb->setChecked(m_scene->style().*member);
        connect(cb, &QCheckBox::toggled, this, [this, member](bool on) {
            Style s = m_scene->style();
            s.*member = on;
            m_scene->setStyle(s);
        });
        l->addWidget(cb);
    };
    if (d.mode == Mode::Lighting) {
        addCheck(tr("Adresses DMX"), &Style::showAddresses);
        addCheck(tr("Gélatines"), &Style::showGels);
    }
    addCheck(tr("Noms des câbles"), &Style::showCableLabels);

    l->addWidget(section(tr("Bilan")));
    int devices = 0;
    for (const auto &e : d.elements)
        if (e.tmpl() && e.tmpl()->kind == Kind::Device)
            ++devices;
    QString stats = tr("%n appareil(s)", nullptr, devices) + QStringLiteral(" · ")
                    + tr("%n câble(s)", nullptr, int(d.cables.size()));
    if (d.mode == Mode::Lighting || d.fixtureCount() > 0)
        stats += QStringLiteral("<br>") + tr("%n projecteur(s)", nullptr, d.fixtureCount())
                 + QStringLiteral(" · %1 kW").arg(d.totalPower() / 1000.0, 0, 'f', 1);
    auto *st = muted(stats);
    st->setTextFormat(Qt::RichText);
    l->addWidget(st);

    l->addWidget(section(tr("Vérifications")));
    const QStringList checks = d.checks();
    if (checks.isEmpty()) {
        auto *ok = new QLabel(tr("Aucun problème détecté"));
        ok->setObjectName(QStringLiteral("Pill"));
        ok->setProperty("state", QStringLiteral("ok"));
        l->addWidget(ok, 0, Qt::AlignLeft);
    } else {
        auto *box = new QLabel(QStringLiteral("• ") + checks.mid(0, 12).join(QStringLiteral("\n• "))
                               + (checks.size() > 12 ? tr("\n… et %1 autre(s)").arg(checks.size() - 12) : QString()));
        box->setObjectName(QStringLiteral("WarningBox"));
        box->setWordWrap(true);
        l->addWidget(box);
    }
    l->addWidget(muted(tr("Astuce : tirez un câble depuis un port vers un autre port. Les ports compatibles "
                          "s'allument. Sélectionnez un câble puis glissez-le pour déplacer son coude.")));
}

void Inspector::buildElement(QVBoxLayout *l, const QString &uid)
{
    Element *e = m_scene->doc().element(uid);
    if (!e || !e->tmpl())
        return;
    const Template *t = e->tmpl();

    // En-tête : vignette, modèle, fabricant.
    auto *head = new QHBoxLayout;
    auto *icon = new QLabel;
    icon->setPixmap(templatePreview(*t, 44, theme::isDark() ? Style::darkStyle() : Style::lightStyle()));
    head->addWidget(icon);
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    names->addWidget(section(t->name));
    names->addWidget(muted(t->maker + QStringLiteral(" · ") + t->category));
    head->addLayout(names, 1);
    l->addLayout(head);
    if (!t->description.isEmpty())
        l->addWidget(muted(t->description));

    auto *f = form();
    auto *label = new QLineEdit(e->label);
    m_firstText = label;
    connect(label, &QLineEdit::textEdited, this, [this, uid](const QString &s) {
        if (Element *el = m_scene->doc().element(uid)) {
            el->label = s;
            m_scene->refreshElement(uid);
        }
    });
    connect(label, &QLineEdit::editingFinished, m_scene, &Scene::commit);
    f->addRow(tr("Nom"), label);

    auto colorButton = [this, uid](const QColor &current, const QString &title) {
        auto *b = new QPushButton;
        setSwatch(b, current);
        connect(b, &QPushButton::clicked, this, [this, uid, b, title] {
            Element *el = m_scene->doc().element(uid);
            if (!el)
                return;
            const QColor c = QColorDialog::getColor(el->color.isValid() ? el->color : el->tmpl()->color, this, title);
            if (!c.isValid())
                return;
            el->color = c;
            setSwatch(b, c);
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        return b;
    };

    if (t->kind == Kind::Device) {
        auto *colorRow = new QHBoxLayout;
        auto *cb = colorButton(e->color, tr("Couleur de l'en-tête"));
        colorRow->addWidget(cb, 1);
        auto *reset = new QPushButton(tr("Réinitialiser"));
        connect(reset, &QPushButton::clicked, this, [this, uid, cb] {
            if (Element *el = m_scene->doc().element(uid)) {
                el->color = QColor();
                setSwatch(cb, QColor());
                m_scene->refreshElement(uid);
                m_scene->commit();
            }
        });
        colorRow->addWidget(reset);
        f->addRow(tr("Couleur"), colorRow);
        l->addLayout(f);

        // Nombre de ports réglable.
        bool any = false;
        auto *pf = form();
        for (const auto &g : t->ports) {
            if (g.maxCount <= 1 && g.count == 1)
                continue;
            any = true;
            QString name = g.label;
            name.replace(QStringLiteral("%1"), QString()).replace(QStringLiteral("  "), QStringLiteral(" "));
            auto *s = spin(0, g.maxCount, e->portCounts.value(g.key, g.count));
            const QString key = g.key;
            connect(s, &QSpinBox::valueChanged, this, [this, uid, key](int v) {
                Element *el = m_scene->doc().element(uid);
                if (!el)
                    return;
                el->portCounts.insert(key, v);
                const int removed = m_scene->doc().pruneCables();
                m_scene->refreshAll();
                if (removed)
                    emit m_scene->message(tr("%n câble(s) retiré(s) avec les ports supprimés.", nullptr, removed));
                m_scene->commit();
            });
            pf->addRow(name.trimmed() + QStringLiteral(" (%1)").arg(signalInfo(g.signal).name.section(' ', 0, 0)), s);
        }
        if (any) {
            l->addWidget(section(tr("Ports")));
            l->addLayout(pf);
        }

        // Liaisons de l'appareil.
        QStringList links;
        const Document &d = m_scene->doc();
        for (const auto &c : d.cables) {
            const bool from = c.fromEl == uid;
            if (!from && c.toEl != uid)
                continue;
            const Element *other = d.element(from ? c.toEl : c.fromEl);
            const auto mine = e->port(from ? c.fromPort : c.toPort);
            const auto theirs = other ? other->port(from ? c.toPort : c.fromPort) : std::nullopt;
            if (!other || !mine || !theirs)
                continue;
            links << QStringLiteral("<span style='color:%1'>●</span> %2 %3 %4 · %5")
                         .arg(signalInfo(mine->signal).color.name(), mine->label.toHtmlEscaped(),
                              from ? QStringLiteral("→") : QStringLiteral("←"), other->label.toHtmlEscaped(),
                              theirs->label.toHtmlEscaped());
        }
        l->addWidget(section(tr("Liaisons (%1)").arg(links.size())));
        auto *ll = muted(links.isEmpty() ? tr("Aucun câble. Tirez depuis un port pour relier cet appareil.")
                                         : links.join(QStringLiteral("<br>")));
        ll->setTextFormat(Qt::RichText);
        l->addWidget(ll);
    } else if (t->kind == Kind::Fixture) {
        auto *ch = spin(0, 9999, e->channel);
        ch->setSpecialValueText(tr("—"));
        connect(ch, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().element(uid)->channel = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(tr("Circuit"), ch);
        auto *dmx = new QHBoxLayout;
        auto *uni = spin(1, 256, e->universe);
        uni->setPrefix(tr("U "));
        auto *addr = spin(0, 512, e->address);
        addr->setSpecialValueText(tr("non adressé"));
        dmx->addWidget(uni);
        dmx->addWidget(addr, 1);
        connect(uni, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().element(uid)->universe = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        connect(addr, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().element(uid)->address = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(tr("DMX"), dmx);

        auto *gel = new QComboBox;
        gel->setEditable(true);
        gel->addItem(tr("Aucune"), QString());
        for (const auto &g : gels()) {
            QPixmap sw(14, 14);
            sw.fill(g.color);
            gel->addItem(QIcon(sw), g.code + QStringLiteral(" — ") + g.name, g.code);
        }
        const int gi = gel->findData(e->gel);
        if (gi >= 0)
            gel->setCurrentIndex(gi);
        else
            gel->setEditText(e->gel);
        auto *cbtn = colorButton(e->color, tr("Couleur du faisceau"));
        connect(gel, &QComboBox::activated, this, [this, uid, gel, cbtn](int i) {
            Element *el = m_scene->doc().element(uid);
            const QString code = gel->itemData(i).toString();
            el->gel = code;
            for (const auto &g : gels())
                if (g.code == code)
                    el->color = g.color;
            if (code.isEmpty())
                el->color = QColor();
            setSwatch(cbtn, el->color);
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        connect(gel->lineEdit(), &QLineEdit::editingFinished, this, [this, uid, gel] {
            Element *el = m_scene->doc().element(uid);
            const QString text = gel->currentText().section(QStringLiteral(" — "), 0, 0).trimmed();
            if (!el || el->gel == text || text == tr("Aucune"))
                return;
            el->gel = text;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(tr("Gélatine"), gel);
        f->addRow(tr("Couleur"), cbtn);
        auto *rot = spin(-180, 180, int(e->rotation));
        rot->setSingleStep(15);
        rot->setSuffix(QStringLiteral(" °"));
        rot->setWrapping(true);
        connect(rot, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().element(uid)->rotation = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(tr("Orientation"), rot);
        l->addLayout(f);
        l->addWidget(muted(tr("%1 W · %2 canal(aux) DMX").arg(t->power).arg(t->dmxChannels)));
    } else {
        auto *len = dspin(0.5, 100, 0.5, e->lengthM, QStringLiteral(" m"));
        connect(len, &QDoubleSpinBox::valueChanged, this, [this, uid](double v) {
            m_scene->doc().element(uid)->lengthM = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(t->symbol == Symbol::Stage || t->symbol == Symbol::Audience ? tr("Largeur") : tr("Longueur"), len);
        if (t->depthM > 0) {
            auto *dep = dspin(0.5, 100, 0.5, e->depthM, QStringLiteral(" m"));
            connect(dep, &QDoubleSpinBox::valueChanged, this, [this, uid](double v) {
                m_scene->doc().element(uid)->depthM = v;
                m_scene->refreshElement(uid);
                m_scene->commit();
            });
            f->addRow(tr("Profondeur"), dep);
        }
        auto *rot = spin(-180, 180, int(e->rotation));
        rot->setSingleStep(15);
        rot->setSuffix(QStringLiteral(" °"));
        rot->setWrapping(true);
        connect(rot, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().element(uid)->rotation = v;
            m_scene->refreshElement(uid);
            m_scene->commit();
        });
        f->addRow(tr("Orientation"), rot);
        l->addLayout(f);
    }

    l->addWidget(section(tr("Notes")));
    auto *notes = new QPlainTextEdit(e->notes);
    notes->setPlaceholderText(tr("Réglages, numéro de série, focus…"));
    notes->setFixedHeight(80);
    connect(notes, &QPlainTextEdit::textChanged, this, [this, uid, notes] {
        if (Element *el = m_scene->doc().element(uid))
            el->notes = notes->toPlainText();
        m_scene->setModified(true);
    });
    l->addWidget(notes);
}

void Inspector::buildCable(QVBoxLayout *l, const QString &uid)
{
    Document &d = m_scene->doc();
    Cable *c = d.cable(uid);
    if (!c)
        return;
    const Element *a = d.element(c->fromEl);
    const Element *b = d.element(c->toEl);
    const auto pa = a ? a->port(c->fromPort) : std::nullopt;
    const auto pb = b ? b->port(c->toPort) : std::nullopt;
    if (!pa || !pb)
        return;
    const auto &info = signalInfo(pa->signal);
    l->addWidget(section(tr("Câble %1").arg(info.name)));
    auto *route = muted(QStringLiteral("<b>%1</b> · %2<br>→ <b>%3</b> · %4")
                            .arg(a->label.toHtmlEscaped(), pa->label.toHtmlEscaped(), b->label.toHtmlEscaped(),
                                 pb->label.toHtmlEscaped()));
    route->setTextFormat(Qt::RichText);
    l->addWidget(route);

    auto *f = form();
    auto *label = new QLineEdit(c->label);
    label->setPlaceholderText(tr("PGM, CAM 1, retour…"));
    m_firstText = label;
    connect(label, &QLineEdit::textEdited, this, [this, uid](const QString &s) {
        if (Cable *cc = m_scene->doc().cable(uid)) {
            cc->label = s;
            m_scene->refreshCable(uid);
        }
    });
    connect(label, &QLineEdit::editingFinished, m_scene, &Scene::commit);
    f->addRow(tr("Nom"), label);

    auto *style = new QComboBox;
    style->addItem(tr("Angles droits"), int(CableStyle::Orthogonal));
    style->addItem(tr("Courbe"), int(CableStyle::Curved));
    style->addItem(tr("Ligne droite"), int(CableStyle::Straight));
    style->setCurrentIndex(style->findData(int(c->style)));
    connect(style, &QComboBox::activated, this, [this, uid, style](int i) {
        if (Cable *cc = m_scene->doc().cable(uid)) {
            cc->style = CableStyle(style->itemData(i).toInt());
            m_scene->refreshCable(uid);
            m_scene->commit();
        }
    });
    f->addRow(tr("Tracé"), style);

    auto *colorRow = new QHBoxLayout;
    auto *cb = new QPushButton;
    setSwatch(cb, c->color.isValid() ? c->color : info.color);
    connect(cb, &QPushButton::clicked, this, [this, uid, cb] {
        Cable *cc = m_scene->doc().cable(uid);
        if (!cc)
            return;
        const QColor col = QColorDialog::getColor(cc->color.isValid() ? cc->color
                                                                       : signalInfo(m_scene->doc().cableSignal(*cc)).color,
                                                  this, tr("Couleur du câble"));
        if (!col.isValid())
            return;
        cc->color = col;
        setSwatch(cb, col);
        m_scene->refreshCable(uid);
        m_scene->commit();
    });
    colorRow->addWidget(cb, 1);
    auto *reset = new QPushButton(tr("Signal"));
    reset->setToolTip(tr("Revenir à la couleur du signal"));
    connect(reset, &QPushButton::clicked, this, [this, uid, cb] {
        if (Cable *cc = m_scene->doc().cable(uid)) {
            cc->color = QColor();
            setSwatch(cb, signalInfo(m_scene->doc().cableSignal(*cc)).color);
            m_scene->refreshCable(uid);
            m_scene->commit();
        }
    });
    colorRow->addWidget(reset);
    f->addRow(tr("Couleur"), colorRow);
    l->addLayout(f);

    auto *straighten = new QPushButton(tr("Recentrer le coude"));
    connect(straighten, &QPushButton::clicked, this, [this, uid] {
        if (Cable *cc = m_scene->doc().cable(uid)) {
            cc->bend = 0;
            m_scene->refreshCable(uid);
            m_scene->commit();
        }
    });
    l->addWidget(straighten);
    l->addWidget(muted(tr("Glissez le câble sélectionné pour déplacer son coude.")));
}

void Inspector::buildNote(QVBoxLayout *l, const QString &uid)
{
    Note *n = m_scene->doc().note(uid);
    if (!n)
        return;
    if (n->kind == NoteKind::TitleBlock) {
        buildDocument(l);
        return;
    }
    const QString titles[] = {tr("Texte"), tr("Zone"), tr("Légende"), tr("Cartouche")};
    l->addWidget(section(titles[int(n->kind)]));
    auto *f = form();
    if (n->kind == NoteKind::Text) {
        auto *text = new QPlainTextEdit(n->text);
        text->setFixedHeight(90);
        m_firstText = text;
        connect(text, &QPlainTextEdit::textChanged, this, [this, uid, text] {
            if (Note *nn = m_scene->doc().note(uid)) {
                nn->text = text->toPlainText();
                m_scene->refreshNote(uid);
                m_scene->setModified(true);
            }
        });
        f->addRow(tr("Texte"), text);
        auto *size = spin(8, 96, int(n->fontSize));
        size->setSuffix(QStringLiteral(" px"));
        connect(size, &QSpinBox::valueChanged, this, [this, uid](int v) {
            m_scene->doc().note(uid)->fontSize = v;
            m_scene->refreshNote(uid);
            m_scene->commit();
        });
        f->addRow(tr("Taille"), size);
    } else {
        auto *text = new QLineEdit(n->text);
        m_firstText = text;
        connect(text, &QLineEdit::textEdited, this, [this, uid](const QString &s) {
            if (Note *nn = m_scene->doc().note(uid)) {
                nn->text = s;
                m_scene->refreshNote(uid);
            }
        });
        connect(text, &QLineEdit::editingFinished, m_scene, &Scene::commit);
        f->addRow(tr("Titre"), text);
    }
    if (n->kind != NoteKind::Legend) {
        auto *cb = new QPushButton;
        setSwatch(cb, n->color);
        connect(cb, &QPushButton::clicked, this, [this, uid, cb] {
            Note *nn = m_scene->doc().note(uid);
            const QColor col = QColorDialog::getColor(nn->color.isValid() ? nn->color : theme::accent, this);
            if (!col.isValid())
                return;
            nn->color = col;
            setSwatch(cb, col);
            m_scene->refreshNote(uid);
            m_scene->commit();
        });
        f->addRow(tr("Couleur"), cb);
    }
    l->addLayout(f);
    if (n->kind == NoteKind::Legend)
        l->addWidget(muted(tr("La légende se met à jour toute seule avec les câbles ou les projecteurs du schéma.")));
    if (n->kind == NoteKind::Zone)
        l->addWidget(muted(tr("Tirez le coin bas-droit pour redimensionner la zone.")));
}

void Inspector::buildMulti(QVBoxLayout *l, int count)
{
    l->addWidget(section(tr("%n élément(s) sélectionné(s)", nullptr, count)));
    l->addWidget(muted(tr("Aligner")));
    auto *grid = new QGridLayout;
    grid->setSpacing(6);
    const QVector<QPair<QString, Align>> aligns = {{tr("Gauches"), Align::Left},  {tr("Centres H"), Align::HCenter},
                                                   {tr("Droites"), Align::Right}, {tr("Hauts"), Align::Top},
                                                   {tr("Centres V"), Align::VCenter}, {tr("Bas"), Align::Bottom}};
    for (int i = 0; i < aligns.size(); ++i) {
        auto *b = new QPushButton(aligns[i].first);
        const Align a = aligns[i].second;
        connect(b, &QPushButton::clicked, m_scene, [this, a] { m_scene->align(a); });
        grid->addWidget(b, i / 3, i % 3);
    }
    l->addLayout(grid);
    l->addWidget(muted(tr("Répartir")));
    auto *dist = new QHBoxLayout;
    auto *dh = new QPushButton(tr("Horizontalement"));
    auto *dv = new QPushButton(tr("Verticalement"));
    connect(dh, &QPushButton::clicked, m_scene, [this] { m_scene->distribute(Qt::Horizontal); });
    connect(dv, &QPushButton::clicked, m_scene, [this] { m_scene->distribute(Qt::Vertical); });
    dist->addWidget(dh);
    dist->addWidget(dv);
    l->addLayout(dist);
    l->addWidget(muted(tr("Pivoter (projecteurs et structures)")));
    auto *rot = new QHBoxLayout;
    for (int deg : {-90, -15, 15, 90}) {
        auto *b = new QPushButton(QStringLiteral("%1%2°").arg(deg > 0 ? QStringLiteral("+") : QString()).arg(deg));
        connect(b, &QPushButton::clicked, m_scene, [this, deg] { m_scene->rotateSelection(deg); });
        rot->addWidget(b);
    }
    l->addLayout(rot);
}

} // namespace mt::schema
