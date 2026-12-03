#include "tools/studio/StudioDialogs.h"

#include "core/Ui.h"
#include "tools/studio/Properties.h"
#include "tools/studio/StudioModel.h"
#include "tools/studio/VideoFilters.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QUuid>

#include <cmath>

namespace mt::studio {

namespace {

QPixmap previewPixmap(const QImage &img, const QSize &box)
{
    QImage canvas(box, QImage::Format_ARGB32_Premultiplied);
    // Damier : montre la transparence (incrustation, masques…).
    QPainter p(&canvas);
    const int c = 10;
    for (int y = 0; y < box.height(); y += c)
        for (int x = 0; x < box.width(); x += c)
            p.fillRect(x, y, c, c, ((x / c + y / c) % 2) ? QColor(0x2a, 0x2d, 0x38) : QColor(0x1e, 0x21, 0x2b));
    if (!img.isNull()) {
        const QSize s = img.size().scaled(box, Qt::KeepAspectRatio);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRect(QPoint((box.width() - s.width()) / 2, (box.height() - s.height()) / 2), s), img);
    }
    p.end();
    return QPixmap::fromImage(canvas);
}

} // namespace

// ===========================================================================
// SourcePropertiesDialog
// ===========================================================================
SourcePropertiesDialog::SourcePropertiesDialog(StudioModel *model, const QString &sourceId, QWidget *parent)
    : QDialog(parent), m_model(model), m_id(sourceId)
{
    auto src = model->source(sourceId);
    setWindowTitle(tr("Propriétés de « %1 »").arg(src ? src->name() : QString()));
    resize(720, 640);
    auto *v = new QVBoxLayout(this);
    m_preview = new QLabel;
    m_preview->setMinimumHeight(220);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setVisible(src && src->hasVideo() && src->type() != QLatin1String("scene"));
    v->addWidget(m_preview);
    m_status = ui::label(QString(), "Muted");
    m_status->setWordWrap(true);
    v->addWidget(m_status);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    m_view = new PropertiesView;
    auto *holder = new QWidget;
    auto *hv = new QVBoxLayout(holder);
    hv->addWidget(m_view);
    hv->addStretch();
    scroll->setWidget(holder);
    v->addWidget(scroll, 1);

    if (src) {
        m_original = src->settings();
        const PropertyList props = sourceProperties(src->type(), model->sceneOptions(model->editingScene()));
        m_view->setProperties(props, src->settings());
        // Applique les valeurs par défaut tout de suite (ex. premier périphérique de la liste).
        if (m_view->values() != src->settings())
            model->setSourceSettings(sourceId, m_view->values());
    }
    connect(m_view, &PropertiesView::changed, this, [this](const QVariantMap &values) {
        if (m_model)
            m_model->setSourceSettings(m_id, values);
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);

    localizeButtons(buttons);
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText(tr("Valeurs par défaut"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, [this] {
        if (m_model && m_model->source(m_id) && m_model->source(m_id)->settings() != m_original)
            m_model->setSourceSettings(m_id, m_original);
        reject();
    });
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        auto s = m_model ? m_model->source(m_id) : nullptr;
        if (!s)
            return;
        const PropertyList props = sourceProperties(s->type(), m_model->sceneOptions(m_model->editingScene()));
        m_view->setProperties(props, {});
        m_model->setSourceSettings(m_id, m_view->values());
    });
    v->addWidget(buttons);

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, [this] {
        auto s = m_model ? m_model->source(m_id) : nullptr;
        if (!s)
            return;
        if (m_preview->isVisible())
            m_preview->setPixmap(previewPixmap(s->frame(), QSize(qMax(200, m_preview->width() - 4), 216)));
        m_status->setText(s->status());
        m_status->setVisible(!s->status().isEmpty());
    });
    m_timer->start(100);
}

// ===========================================================================
// FiltersDialog
// ===========================================================================
FiltersDialog::FiltersDialog(StudioModel *model, const QString &sourceId, QWidget *parent)
    : QDialog(parent), m_model(model), m_id(sourceId)
{
    auto src = model->source(sourceId);
    setWindowTitle(tr("Filtres de « %1 »").arg(src ? src->name() : QString()));
    resize(900, 620);
    if (src) {
        m_video = src->videoFilters();
        m_audio = src->audio().filters;
    }
    auto *v = new QVBoxLayout(this);
    if (src && src->hasVideo()) {
        m_preview = new QLabel;
        m_preview->setMinimumHeight(240);
        m_preview->setAlignment(Qt::AlignCenter);
        v->addWidget(m_preview);
    }
    auto *split = new QSplitter;
    auto *left = new QWidget;
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);

    auto makeList = [&](bool audio) {
        auto *box = new QGroupBox(audio ? tr("FILTRES AUDIO") : tr("FILTRES VIDÉO"));
        auto *bv = new QVBoxLayout(box);
        auto *list = new QListWidget;
        list->setMinimumHeight(110);
        bv->addWidget(list);
        auto *row = new QHBoxLayout;
        auto *add = ui::iconButton(QStringLiteral("plus"), tr("Ajouter un filtre"));
        auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer"));
        auto *up = ui::iconButton(QStringLiteral("studio-chevron-up"), tr("Monter"));
        auto *down = ui::iconButton(QStringLiteral("studio-chevron-down"), tr("Descendre"));
        row->addWidget(add);
        row->addWidget(del);
        row->addStretch();
        row->addWidget(up);
        row->addWidget(down);
        bv->addLayout(row);
        connect(add, &QPushButton::clicked, this, [this, add, audio] {
            QMenu menu;
            for (const FilterTypeInfo &t : audio ? audioFilterTypes() : videoFilterTypes())
                menu.addAction(t.label, this, [this, audio, t] { addFilter(audio, t.id, t.label); });
            menu.exec(add->mapToGlobal(QPoint(0, add->height())));
        });
        connect(del, &QPushButton::clicked, this, [this, audio, list] {
            auto &l = audio ? m_audio : m_video;
            const int r = list->currentRow();
            if (r < 0 || r >= l.size())
                return;
            l.removeAt(r);
            commit();
            reloadLists();
            select(audio, qMin(r, l.size() - 1));
        });
        auto move = [this, audio, list](int d) {
            auto &l = audio ? m_audio : m_video;
            const int r = list->currentRow();
            const int to = r + d;
            if (r < 0 || to < 0 || to >= l.size())
                return;
            l.move(r, to);
            commit();
            reloadLists();
            select(audio, to);
        };
        connect(up, &QPushButton::clicked, this, [move] { move(-1); });
        connect(down, &QPushButton::clicked, this, [move] { move(1); });
        connect(list, &QListWidget::currentRowChanged, this, [this, audio](int r) {
            if (r >= 0)
                select(audio, r);
        });
        connect(list, &QListWidget::itemChanged, this, [this, audio, list](QListWidgetItem *it) {
            auto &l = audio ? m_audio : m_video;
            const int r = list->row(it);
            if (r < 0 || r >= l.size())
                return;
            l[r].enabled = it->checkState() == Qt::Checked;
            l[r].name = it->text();
            commit();
        });
        lv->addWidget(box);
        return list;
    };
    if (src && src->hasAudio())
        m_audioList = makeList(true);
    if (src && src->hasVideo())
        m_videoList = makeList(false);
    lv->addStretch();
    split->addWidget(left);

    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    m_title = ui::label(tr("Ajoutez un filtre avec « + »."), "SectionTitle");
    rv->addWidget(m_title);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *holder = new QWidget;
    auto *hv = new QVBoxLayout(holder);
    m_view = new PropertiesView;
    hv->addWidget(m_view);
    hv->addStretch();
    scroll->setWidget(holder);
    rv->addWidget(scroll, 1);
    split->addWidget(right);
    split->setStretchFactor(1, 2);
    v->addWidget(split, 1);

    connect(m_view, &PropertiesView::changed, this, [this](const QVariantMap &values) {
        auto &l = m_selAudio ? m_audio : m_video;
        if (m_selRow < 0 || m_selRow >= l.size())
            return;
        l[m_selRow].settings = values;
        commit();
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);

    localizeButtons(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    v->addWidget(buttons);
    reloadLists();
    if (!m_audio.isEmpty())
        select(true, 0);
    else if (!m_video.isEmpty())
        select(false, 0);

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, [this] {
        auto s = m_model ? m_model->source(m_id) : nullptr;
        if (!s || !m_preview)
            return;
        const QImage f = s->frame();
        const QImage small = f.isNull() ? f : f.scaled(f.size().boundedTo(QSize(960, 540)), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        m_preview->setPixmap(previewPixmap(applyVideoFilters(small, m_video, 0), QSize(qMax(200, m_preview->width() - 4), 236)));
    });
    m_timer->start(150);
}

void FiltersDialog::addFilter(bool audio, const QString &type, const QString &label)
{
    FilterInstance f;
    f.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    f.type = type;
    f.name = label;
    f.settings = withDefaults(audio ? audioFilterProperties(type) : videoFilterProperties(type), {});
    auto &l = audio ? m_audio : m_video;
    l.append(f);
    commit();
    reloadLists();
    select(audio, l.size() - 1);
}

void FiltersDialog::reloadLists()
{
    auto fill = [](QListWidget *list, const QList<FilterInstance> &filters) {
        if (!list)
            return;
        const QSignalBlocker b(list);
        list->clear();
        for (const FilterInstance &f : filters) {
            auto *it = new QListWidgetItem(f.name.isEmpty() ? f.type : f.name);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
            it->setCheckState(f.enabled ? Qt::Checked : Qt::Unchecked);
            list->addItem(it);
        }
    };
    fill(m_audioList, m_audio);
    fill(m_videoList, m_video);
}

void FiltersDialog::select(bool audio, int row)
{
    m_selAudio = audio;
    m_selRow = row;
    QListWidget *list = audio ? m_audioList : m_videoList;
    QListWidget *other = audio ? m_videoList : m_audioList;
    if (other) {
        const QSignalBlocker b(other);
        other->clearSelection();
        other->setCurrentRow(-1);
    }
    const auto &l = audio ? m_audio : m_video;
    if (!list || row < 0 || row >= l.size()) {
        m_title->setText(tr("Ajoutez un filtre avec « + »."));
        m_view->setProperties({}, {});
        return;
    }
    {
        const QSignalBlocker b(list);
        list->setCurrentRow(row);
    }
    const FilterInstance &f = l.at(row);
    m_title->setText(f.name);
    m_view->setProperties(audio ? audioFilterProperties(f.type) : videoFilterProperties(f.type), f.settings);
}

void FiltersDialog::commit()
{
    if (!m_model)
        return;
    m_model->setSourceVideoFilters(m_id, m_video);
    if (auto s = m_model->source(m_id)) {
        AudioParams p = s->audio();
        p.filters = m_audio;
        m_model->setSourceAudio(m_id, p);
    }
}

// ===========================================================================
// TransformDialog
// ===========================================================================
TransformDialog::TransformDialog(StudioModel *model, const QString &sceneId, const QString &itemId, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Modifier la transformation"));
    const SceneItem *item = model->item(sceneId, itemId);
    if (!item)
        return;
    const ItemTransform original = item->transform;
    const QSize srcSize = model->itemSourceSize(*item);
    auto *form = new QFormLayout;
    auto spin = [](double min, double max, double val, int dec = 1, const QString &suffix = {}) {
        auto *s = new QDoubleSpinBox;
        s->setRange(min, max);
        s->setDecimals(dec);
        s->setValue(val);
        if (!suffix.isEmpty())
            s->setSuffix(QLatin1Char(' ') + suffix);
        return s;
    };
    const ItemGeometry g0 = computeGeometry(original, srcSize);
    auto *x = spin(-100000, 100000, original.pos.x(), 1, "px");
    auto *y = spin(-100000, 100000, original.pos.y(), 1, "px");
    auto *rot = spin(-360, 360, original.rotation, 2, "°");
    auto *w = spin(1, 100000, g0.box.width(), 1, "px");
    auto *h = spin(1, 100000, g0.box.height(), 1, "px");
    auto *bounds = new QComboBox;
    const QStringList boundsLabels{tr("Aucun cadre"), tr("Étirer au cadre"), tr("Ajuster dans le cadre"),
                                   tr("Remplir le cadre (rogné)"), tr("Ajuster à la largeur"),
                                   tr("Ajuster à la hauteur"), tr("Taille maximale seulement")};
    bounds->addItems(boundsLabels);
    bounds->setCurrentIndex(int(original.boundsType));
    auto *cl = new QSpinBox, *ct = new QSpinBox, *cr = new QSpinBox, *cb = new QSpinBox;
    for (QSpinBox *c : {cl, ct, cr, cb}) {
        c->setRange(0, 16384);
        c->setSuffix(QStringLiteral(" px"));
    }
    cl->setValue(original.cropLeft);
    ct->setValue(original.cropTop);
    cr->setValue(original.cropRight);
    cb->setValue(original.cropBottom);
    auto *fh = new QCheckBox(tr("Retourner horizontalement"));
    auto *fv = new QCheckBox(tr("Retourner verticalement"));
    fh->setChecked(original.flipH);
    fv->setChecked(original.flipV);
    auto *blend = new QComboBox;
    const QList<QPair<QString, QString>> blends{{tr("Normal"), "normal"},      {tr("Addition"), "additive"},
                                                {tr("Produit"), "multiply"},   {tr("Superposition"), "screen"},
                                                {tr("Incrustation"), "overlay"}, {tr("Assombrir"), "darken"},
                                                {tr("Éclaircir"), "lighten"}};
    for (const auto &b : blends)
        blend->addItem(b.first, b.second);
    blend->setCurrentIndex(qMax(0, blend->findData(item->blend)));
    auto *smooth = new QCheckBox(tr("Mise à l'échelle lissée"));
    smooth->setChecked(item->smooth);

    form->addRow(tr("Position X"), x);
    form->addRow(tr("Position Y"), y);
    form->addRow(tr("Rotation"), rot);
    form->addRow(tr("Largeur"), w);
    form->addRow(tr("Hauteur"), h);
    form->addRow(tr("Type de cadre"), bounds);
    form->addRow(tr("Rognage gauche"), cl);
    form->addRow(tr("Rognage haut"), ct);
    form->addRow(tr("Rognage droite"), cr);
    form->addRow(tr("Rognage bas"), cb);
    form->addRow(fh);
    form->addRow(fv);
    form->addRow(tr("Mode de fusion"), blend);
    form->addRow(smooth);

    auto apply = [=] {
        ItemTransform t;
        t.pos = QPointF(x->value(), y->value());
        t.rotation = rot->value();
        t.cropLeft = cl->value();
        t.cropTop = ct->value();
        t.cropRight = cr->value();
        t.cropBottom = cb->value();
        t.flipH = fh->isChecked();
        t.flipV = fv->isChecked();
        t.boundsType = BoundsType(bounds->currentIndex());
        if (t.boundsType == BoundsType::None) {
            const double cw = qMax(1, srcSize.width() - t.cropLeft - t.cropRight);
            const double ch = qMax(1, srcSize.height() - t.cropTop - t.cropBottom);
            t.scale = QSizeF(w->value() / cw, h->value() / ch);
        } else {
            t.bounds = QSizeF(w->value(), h->value());
        }
        model->setItemTransform(sceneId, itemId, t);
        model->setItemBlend(sceneId, itemId, blend->currentData().toString(), smooth->isChecked());
    };
    for (QDoubleSpinBox *s : {x, y, rot, w, h})
        connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, apply);
    for (QSpinBox *s : {cl, ct, cr, cb})
        connect(s, qOverload<int>(&QSpinBox::valueChanged), this, apply);
    connect(bounds, qOverload<int>(&QComboBox::currentIndexChanged), this, apply);
    connect(blend, qOverload<int>(&QComboBox::currentIndexChanged), this, apply);
    connect(fh, &QCheckBox::toggled, this, apply);
    connect(fv, &QCheckBox::toggled, this, apply);
    connect(smooth, &QCheckBox::toggled, this, apply);

    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    localizeButtons(buttons);
    const QString origBlend = item->blend;
    const bool origSmooth = item->smooth;
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, [=] {
        model->setItemTransform(sceneId, itemId, original);
        model->setItemBlend(sceneId, itemId, origBlend, origSmooth);
        reject();
    });
    v->addWidget(buttons);
}

// ===========================================================================
// AdvancedAudioDialog
// ===========================================================================
AdvancedAudioDialog::AdvancedAudioDialog(StudioModel *model, QWidget *parent) : QDialog(parent), m_model(model)
{
    setWindowTitle(tr("Propriétés audio avancées"));
    resize(1100, 420);
    auto *v = new QVBoxLayout(this);
    m_table = new QTableWidget;
    QStringList headers{tr("Source"), tr("Volume"), tr("Mono"), tr("Balance"), tr("Décalage"), tr("Écoute")};
    for (int t = 1; t <= kAudioTracks; ++t)
        headers << tr("P%1").arg(t);
    m_table->setColumnCount(headers.size());
    m_table->setHorizontalHeaderLabels(headers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    v->addWidget(m_table, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    localizeButtons(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    v->addWidget(buttons);
    rebuild();
}

void AdvancedAudioDialog::rebuild()
{
    m_table->setRowCount(0);
    if (!m_model)
        return;
    for (const auto &src : m_model->allSources()) {
        if (!src->hasAudio())
            continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        const QString id = src->id();
        auto *name = new QTableWidgetItem(src->name());
        name->setFlags(Qt::ItemIsEnabled);
        m_table->setItem(r, 0, name);
        auto update = [this, id](const std::function<void(AudioParams &)> &fn) {
            if (auto s = m_model->source(id)) {
                AudioParams p = s->audio();
                fn(p);
                m_model->setSourceAudio(id, p);
                emit m_model->sourceChanged(id);
            }
        };
        const AudioParams &p = src->audio();
        auto *vol = new QDoubleSpinBox;
        vol->setRange(-96, 26);
        vol->setDecimals(1);
        vol->setSuffix(QStringLiteral(" dB"));
        vol->setSpecialValueText(QStringLiteral("-∞ dB"));
        vol->setValue(p.volume <= 1e-6f ? -96 : linearToDb(p.volume));
        connect(vol, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
                [update](double db) { update([db](AudioParams &a) { a.volume = db <= -96 ? 0.f : dbToLinear(float(db)); }); });
        m_table->setCellWidget(r, 1, vol);
        auto *mono = new QCheckBox;
        mono->setChecked(p.mono);
        connect(mono, &QCheckBox::toggled, this, [update](bool on) { update([on](AudioParams &a) { a.mono = on; }); });
        m_table->setCellWidget(r, 2, mono);
        auto *bal = new QSlider(Qt::Horizontal);
        bal->setRange(0, 100);
        bal->setValue(int(std::lround(p.balance * 100)));
        bal->setMinimumWidth(110);
        connect(bal, &QSlider::valueChanged, this, [update](int b) { update([b](AudioParams &a) { a.balance = b / 100.f; }); });
        m_table->setCellWidget(r, 3, bal);
        auto *sync = new QSpinBox;
        sync->setRange(0, 20000);
        sync->setSuffix(QStringLiteral(" ms"));
        sync->setValue(qMax(0, p.syncOffsetMs));
        connect(sync, qOverload<int>(&QSpinBox::valueChanged), this,
                [update](int ms) { update([ms](AudioParams &a) { a.syncOffsetMs = ms; }); });
        m_table->setCellWidget(r, 4, sync);
        auto *mon = new QComboBox;
        mon->addItems({tr("Désactivée"), tr("Écoute seulement"), tr("Écoute et sortie")});
        mon->setCurrentIndex(p.monitoring);
        connect(mon, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [update](int i) { update([i](AudioParams &a) { a.monitoring = i; }); });
        m_table->setCellWidget(r, 5, mon);
        for (int t = 0; t < kAudioTracks; ++t) {
            auto *c = new QCheckBox;
            c->setChecked(p.tracks & (1 << t));
            connect(c, &QCheckBox::toggled, this, [update, t](bool on) {
                update([t, on](AudioParams &a) { a.tracks = on ? (a.tracks | (1 << t)) : (a.tracks & ~(1 << t)); });
            });
            m_table->setCellWidget(r, 6 + t, c);
        }
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
}

// ===========================================================================
// Projector
// ===========================================================================
Projector::Projector(const QString &title, QWidget *parent) : QWidget(parent, Qt::Window)
{
    setWindowTitle(title);
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_OpaquePaintEvent);
    resize(960, 540);
}

void Projector::setImage(const QImage &img)
{
    m_image = img;
    update();
}

void Projector::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (m_image.isNull())
        return;
    const QSize s = m_image.size().scaled(size(), Qt::KeepAspectRatio);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRect(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s), m_image);
}

void Projector::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        close();
    else
        QWidget::keyPressEvent(e);
}

void Projector::mouseDoubleClickEvent(QMouseEvent *)
{
    if (isFullScreen())
        showNormal();
    else
        showFullScreen();
}

} // namespace mt::studio
