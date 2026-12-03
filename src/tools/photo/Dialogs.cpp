#include "tools/photo/Dialogs.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/photo/Adjustments.h"
#include "tools/photo/Editor.h"
#include "tools/photo/Filters.h"
#include "tools/photo/LayerStyles.h"
#include "tools/photo/Widgets.h"

#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QImageWriter>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace mt::photo {

namespace {

QDialogButtonBox *okCancel(QDialog *d, const QString &okText = {})
{
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(okText.isEmpty() ? QObject::tr("OK") : okText);
    box->button(QDialogButtonBox::Ok)->setProperty("primary", true);
    box->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Annuler"));
    QObject::connect(box, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return box;
}

QSpinBox *spin(int min, int max, int value, const QString &suffix = {})
{
    auto *s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(suffix);
    s->setMinimumWidth(110);
    return s;
}

struct Preset
{
    const char *name;
    int w, h, dpi;
};

const Preset kPresets[] = {
    {QT_TRANSLATE_NOOP("Photo", "Full HD 1920 × 1080"), 1920, 1080, 72},
    {QT_TRANSLATE_NOOP("Photo", "4K UHD 3840 × 2160"), 3840, 2160, 72},
    {QT_TRANSLATE_NOOP("Photo", "HD 1280 × 720"), 1280, 720, 72},
    {QT_TRANSLATE_NOOP("Photo", "Publication carrée 1080 × 1080"), 1080, 1080, 72},
    {QT_TRANSLATE_NOOP("Photo", "Publication portrait 1080 × 1350"), 1080, 1350, 72},
    {QT_TRANSLATE_NOOP("Photo", "Story / Reel 1080 × 1920"), 1080, 1920, 72},
    {QT_TRANSLATE_NOOP("Photo", "Miniature YouTube 1280 × 720"), 1280, 720, 72},
    {QT_TRANSLATE_NOOP("Photo", "Bannière 1500 × 500"), 1500, 500, 72},
    {QT_TRANSLATE_NOOP("Photo", "A4 portrait 300 ppp"), 2480, 3508, 300},
    {QT_TRANSLATE_NOOP("Photo", "A5 portrait 300 ppp"), 1748, 2480, 300},
    {QT_TRANSLATE_NOOP("Photo", "Carte postale 10 × 15 cm"), 1181, 1772, 300},
    {QT_TRANSLATE_NOOP("Photo", "Icône 512 × 512"), 512, 512, 72},
    {QT_TRANSLATE_NOOP("Photo", "Web 800 × 600"), 800, 600, 72},
};

} // namespace

// ---------------------------------------------------------------------------
// Nouveau document
// ---------------------------------------------------------------------------

NewDocumentDialog::NewDocumentDialog(const QColor &fg, const QColor &bg, QWidget *parent)
    : QDialog(parent), m_fg(fg), m_bg(bg)
{
    setWindowTitle(tr("Nouveau document"));
    auto *form = new QFormLayout;
    m_preset = new QComboBox;
    for (const Preset &p : kPresets)
        m_preset->addItem(QCoreApplication::translate("Photo", p.name));
    m_preset->addItem(tr("Personnalisé"));
    m_w = spin(1, 30000, 1920, tr(" px"));
    m_h = spin(1, 30000, 1080, tr(" px"));
    m_dpi = spin(1, 2400, 72, tr(" ppp"));
    m_background = new QComboBox;
    m_background->addItems({tr("Blanc"), tr("Noir"), tr("Transparent"), tr("Couleur de premier plan"), tr("Couleur d'arrière-plan")});
    form->addRow(tr("Préréglage"), m_preset);
    form->addRow(tr("Largeur"), m_w);
    form->addRow(tr("Hauteur"), m_h);
    form->addRow(tr("Résolution"), m_dpi);
    form->addRow(tr("Fond"), m_background);
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    v->addWidget(okCancel(this, tr("Créer")));
    connect(m_preset, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i < 0 || i >= int(std::size(kPresets)))
            return;
        m_w->setValue(kPresets[i].w);
        m_h->setValue(kPresets[i].h);
        m_dpi->setValue(kPresets[i].dpi);
    });
    auto custom = [this] {
        const int i = m_preset->currentIndex();
        if (i >= 0 && i < int(std::size(kPresets)) && (m_w->value() != kPresets[i].w || m_h->value() != kPresets[i].h)) {
            const QSignalBlocker b(m_preset);
            m_preset->setCurrentIndex(m_preset->count() - 1);
        }
    };
    connect(m_w, &QSpinBox::valueChanged, this, custom);
    connect(m_h, &QSpinBox::valueChanged, this, custom);
}

QSize NewDocumentDialog::documentSize() const
{
    return {m_w->value(), m_h->value()};
}

double NewDocumentDialog::dpi() const
{
    return m_dpi->value();
}

QColor NewDocumentDialog::background() const
{
    switch (m_background->currentIndex()) {
    case 1: return Qt::black;
    case 2: return Qt::transparent;
    case 3: return m_fg;
    case 4: return m_bg;
    default: return Qt::white;
    }
}

// ---------------------------------------------------------------------------
// Taille de l'image / de la zone de travail
// ---------------------------------------------------------------------------

ResizeDialog::ResizeDialog(const QSize &current, bool canvasMode, QWidget *parent)
    : QDialog(parent), m_current(current), m_canvas(canvasMode)
{
    setWindowTitle(canvasMode ? tr("Taille de la zone de travail") : tr("Taille de l'image"));
    auto *form = new QFormLayout;
    form->addRow(new QLabel(tr("Taille actuelle : %1 × %2 px").arg(current.width()).arg(current.height())));
    m_unit = new QComboBox;
    m_unit->addItems({tr("Pixels"), tr("Pourcentage")});
    m_w = spin(1, 30000, current.width());
    m_h = spin(1, 30000, current.height());
    m_ratio = new QCheckBox(tr("Conserver les proportions"));
    m_ratio->setChecked(!canvasMode);
    form->addRow(tr("Unité"), m_unit);
    form->addRow(tr("Largeur"), m_w);
    form->addRow(tr("Hauteur"), m_h);
    form->addRow(QString(), m_ratio);
    m_method = new QComboBox;
    m_method->addItems({tr("Bicubique (lisse)"), tr("Au plus proche (pixel art)")});
    if (!canvasMode)
        form->addRow(tr("Rééchantillonnage"), m_method);
    else
        m_method->hide();
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    if (canvasMode) {
        auto *grid = new QGridLayout;
        grid->setSpacing(4);
        auto *group = new QButtonGroup(this);
        for (int i = 0; i < 9; ++i) {
            auto *b = new QToolButton;
            b->setCheckable(true);
            b->setFixedSize(30, 30);
            b->setChecked(i == 4);
            b->setIcon(icons::icon(i == 4 ? "photo/move" : "arrow-right", theme::text));
            group->addButton(b, i);
            grid->addWidget(b, i / 3, i % 3);
        }
        connect(group, &QButtonGroup::idClicked, this, [this](int id) { m_anchor = id; });
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(tr("Ancrage")));
        row->addLayout(grid);
        row->addStretch(1);
        v->addLayout(row);
        m_extension = new QComboBox;
        m_extension->addItems({tr("Transparent"), tr("Blanc"), tr("Noir")});
        auto *ext = new QFormLayout;
        ext->addRow(tr("Couleur d'extension"), m_extension);
        v->addLayout(ext);
    }
    v->addWidget(okCancel(this));
    connect(m_unit, &QComboBox::currentIndexChanged, this, [this](int u) {
        m_block = true;
        if (u == 1) {
            m_w->setRange(1, 1000);
            m_h->setRange(1, 1000);
            m_w->setSuffix(QStringLiteral(" %"));
            m_h->setSuffix(QStringLiteral(" %"));
            m_w->setValue(100);
            m_h->setValue(100);
        } else {
            m_w->setRange(1, 30000);
            m_h->setRange(1, 30000);
            m_w->setSuffix(tr(" px"));
            m_h->setSuffix(tr(" px"));
            m_w->setValue(m_current.width());
            m_h->setValue(m_current.height());
        }
        m_block = false;
    });
    m_w->setSuffix(tr(" px"));
    m_h->setSuffix(tr(" px"));
    connect(m_w, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_block || !m_ratio->isChecked())
            return;
        m_block = true;
        m_h->setValue(m_unit->currentIndex() == 1 ? v : std::max(1, int(std::round(v * double(m_current.height()) / m_current.width()))));
        m_block = false;
    });
    connect(m_h, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_block || !m_ratio->isChecked())
            return;
        m_block = true;
        m_w->setValue(m_unit->currentIndex() == 1 ? v : std::max(1, int(std::round(v * double(m_current.width()) / m_current.height()))));
        m_block = false;
    });
}

QSize ResizeDialog::newSize() const
{
    if (m_unit->currentIndex() == 1)
        return {std::max(1, int(std::round(m_current.width() * m_w->value() / 100.0))),
                std::max(1, int(std::round(m_current.height() * m_h->value() / 100.0)))};
    return {m_w->value(), m_h->value()};
}

bool ResizeDialog::smooth() const
{
    return m_method->currentIndex() == 0;
}

QColor ResizeDialog::extension() const
{
    if (!m_extension)
        return Qt::transparent;
    switch (m_extension->currentIndex()) {
    case 1: return Qt::white;
    case 2: return Qt::black;
    default: return Qt::transparent;
    }
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

ExportDialog::ExportDialog(const QImage &image, const QString &suggested, QWidget *parent) : QDialog(parent), m_image(image)
{
    setWindowTitle(tr("Exporter l'image"));
    auto *form = new QFormLayout;
    m_format = new QComboBox;
    m_format->addItem(QStringLiteral("PNG"), "png");
    m_format->addItem(QStringLiteral("JPEG"), "jpg");
    m_format->addItem(QStringLiteral("WebP"), "webp");
    m_format->addItem(QStringLiteral("BMP"), "bmp");
    m_format->addItem(QStringLiteral("TIFF"), "tiff");
    m_format->setCurrentIndex(std::max(0, m_format->findData(suggested)));
    m_quality = spin(1, 100, 90, QStringLiteral(" %"));
    m_scale = spin(1, 400, 100, QStringLiteral(" %"));
    m_lossless = new QCheckBox(tr("Sans perte"));
    m_matte = new ColorButton(Qt::white);
    m_matte->setAlphaEnabled(false);
    m_estimate = ui::label(QString(), "PageSubtitle");
    form->addRow(tr("Format"), m_format);
    form->addRow(tr("Qualité"), m_quality);
    form->addRow(QString(), m_lossless);
    form->addRow(tr("Échelle"), m_scale);
    form->addRow(tr("Fond (formats opaques)"), m_matte);
    form->addRow(tr("Taille finale"), m_estimate);
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    v->addWidget(okCancel(this, tr("Exporter…")));
    m_estimateTimer.setSingleShot(true);
    m_estimateTimer.setInterval(250);
    connect(&m_estimateTimer, &QTimer::timeout, this, &ExportDialog::estimate);
    for (QSpinBox *s : {m_quality, m_scale})
        connect(s, &QSpinBox::valueChanged, this, &ExportDialog::updateUi);
    connect(m_format, &QComboBox::currentIndexChanged, this, &ExportDialog::updateUi);
    connect(m_lossless, &QCheckBox::toggled, this, &ExportDialog::updateUi);
    connect(m_matte, &ColorButton::colorChanged, this, &ExportDialog::updateUi);
    updateUi();
}

void ExportDialog::updateUi()
{
    const QString f = m_format->currentData().toString();
    m_quality->setEnabled(f == "jpg" || (f == "webp" && !m_lossless->isChecked()));
    m_lossless->setEnabled(f == "webp");
    m_matte->setEnabled(f == "jpg" || f == "bmp");
    m_estimate->setText(tr("calcul…"));
    m_estimateTimer.start();
}

void ExportDialog::estimate()
{
    const io::ExportOptions o = options();
    const QSize s(std::max(1, int(m_image.width() * o.scale)), std::max(1, int(m_image.height() * o.scale)));
    QString text = tr("%1 × %2 px").arg(s.width()).arg(s.height());
    // Estimation du poids en encodant en mémoire (petites images seulement).
    if (double(s.width()) * s.height() <= 12e6) {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        const QByteArray fmt = o.format == "jpg" ? QByteArray("jpeg") : o.format.toLatin1();
        if (QImageWriter::supportedImageFormats().contains(fmt)) {
            QImageWriter w(&buf, fmt);
            if (o.format == "jpg" || o.format == "webp")
                w.setQuality(o.format == "webp" && o.lossless ? 100 : o.quality);
            QImage img = o.scale != 1.0 ? m_image.scaled(s, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : m_image;
            if (o.format == "jpg" || o.format == "bmp")
                img = img.convertToFormat(QImage::Format_RGB32);
            if (w.write(img))
                text += QStringLiteral(" · ≈ ") + QLocale().formattedDataSize(bytes.size());
        }
    }
    m_estimate->setText(text);
}

io::ExportOptions ExportDialog::options() const
{
    io::ExportOptions o;
    o.format = m_format->currentData().toString();
    o.quality = m_quality->value();
    o.scale = m_scale->value() / 100.0;
    o.lossless = m_lossless->isChecked();
    o.matte = m_matte->color();
    return o;
}

// ---------------------------------------------------------------------------
// Réglages et filtres destructifs
// ---------------------------------------------------------------------------

OperationDialog::OperationDialog(Editor *editor, const QString &kind, const QString &key, QWidget *parent)
    : QDialog(parent), m_editor(editor), m_kind(kind), m_key(key)
{
    const bool adj = kind == QLatin1String("adjustment");
    setWindowTitle(adj ? adjustmentName(key) : filterName(key));
    setMinimumWidth(420);
    const ParamList defs = adj ? adjustmentParams(key) : filterParams(key);
    QVariantMap values = adj ? makeAdjustment(key).params : defaultsOf(defs);
    if (!adj) {
        const QVariantMap saved = QSettings().value(QStringLiteral("photo/filter/") + key).toMap();
        for (auto it = saved.begin(); it != saved.end(); ++it)
            if (values.contains(it.key()))
                values[it.key()] = it.value();
    }
    bool special = false;
    for (const ParamDef &d : defs)
        special = special || d.type == ParamType::Levels || d.type == ParamType::Curves;
    m_form = new ParamForm(defs, values);
    if (const Layer *l = editor->active())
        m_form->setHistogramSource(l->type == LayerType::Pixel ? renderLayerContent(*l, editor->doc().size) : editor->composite());
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(m_form);
    scroll->setMinimumHeight(special ? 560 : std::min(560, m_form->sizeHint().height() + 10));
    if (special)
        setMinimumWidth(480);
    m_preview = new QCheckBox(tr("Aperçu"));
    m_preview->setChecked(true);
    auto *reset = ui::button(tr("Réinitialiser"), "refresh");
    auto *row = new QHBoxLayout;
    row->addWidget(m_preview);
    row->addStretch(1);
    row->addWidget(reset);
    auto *v = new QVBoxLayout(this);
    v->addWidget(scroll, 1);
    v->addLayout(row);
    v->addWidget(okCancel(this, tr("Appliquer")));
    m_timer.setSingleShot(true);
    m_timer.setInterval(120);
    connect(&m_timer, &QTimer::timeout, this, &OperationDialog::runPreview);
    connect(m_form, &ParamForm::changed, this, &OperationDialog::schedulePreview);
    connect(m_preview, &QCheckBox::toggled, this, &OperationDialog::schedulePreview);
    connect(reset, &QPushButton::clicked, this, [this, adj, defs] {
        m_form->setValues(adj ? makeAdjustment(m_key).params : defaultsOf(defs));
        schedulePreview();
    });
    schedulePreview();
}

void OperationDialog::schedulePreview()
{
    m_timer.start();
}

void OperationDialog::runPreview()
{
    if (!m_editor)
        return;
    if (!m_preview->isChecked()) {
        m_editor->cancelPreview();
        return;
    }
    if (m_kind == QLatin1String("adjustment")) {
        Adjustment a;
        a.kind = m_key;
        a.params = m_form->values();
        m_editor->previewAdjustment(a);
    } else {
        m_editor->previewFilter(m_key, m_form->values());
    }
}

void OperationDialog::accept()
{
    m_timer.stop();
    if (m_editor) {
        if (m_kind == QLatin1String("adjustment")) {
            Adjustment a;
            a.kind = m_key;
            a.params = m_form->values();
            m_editor->applyAdjustmentNow(a);
        } else {
            m_editor->applyFilterNow(m_key, m_form->values());
            // Réglages mémorisés pour « Dernier filtre » et la prochaine ouverture.
            QSettings().setValue(QStringLiteral("photo/filter/") + m_key, m_form->values());
        }
    }
    QDialog::accept();
}

void OperationDialog::reject()
{
    m_timer.stop();
    if (m_editor)
        m_editor->cancelPreview();
    QDialog::reject();
}

// ---------------------------------------------------------------------------
// Styles de calque
// ---------------------------------------------------------------------------

LayerStyleDialog::LayerStyleDialog(Editor *editor, const QString &layerId, int initialEffect, QWidget *parent)
    : QDialog(parent), m_editor(editor), m_id(layerId)
{
    setWindowTitle(tr("Style de calque"));
    resize(720, 560);
    const Layer *l = editor->doc().find(layerId);
    if (l) {
        m_style = l->style;
        m_original = l->style;
        m_fill = l->fillOpacity;
        m_opacity = l->opacity;
        m_blend = l->blend;
    }
    m_list = new QListWidget;
    m_list->setFixedWidth(230);
    m_pages = new QStackedWidget;

    // Page 0 : options de fusion.
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        auto *blend = new QComboBox;
        for (BlendMode m : blendModeMenu(l && l->isGroup())) {
            if (m == BlendMode::Count)
                blend->insertSeparator(blend->count());
            else
                blend->addItem(blendModeName(m), int(m));
        }
        blend->setCurrentIndex(std::max(0, blend->findData(int(m_blend))));
        auto *op = new SliderField(0, 100, std::round(m_opacity * 100), 0, QStringLiteral(" %"));
        auto *fill = new SliderField(0, 100, std::round(m_fill * 100), 0, QStringLiteral(" %"));
        form->addRow(tr("Mode de fusion"), blend);
        form->addRow(tr("Opacité"), op);
        form->addRow(tr("Opacité du fond"), fill);
        auto *hint = ui::label(tr("L'opacité du fond n'agit que sur le contenu : à 0 %, seuls les effets (ombre, contour…) restent visibles."),
                               "PageSubtitle");
        hint->setWordWrap(true);
        form->addRow(hint);
        auto *presets = new QComboBox;
        presets->addItem(tr("Appliquer un style prédéfini…"));
        for (const StylePreset &p : stylePresets())
            presets->addItem(p.name);
        form->addRow(tr("Préréglages"), presets);
        connect(blend, &QComboBox::activated, this, [this, blend](int i) {
            m_blend = BlendMode(blend->itemData(i).toInt());
            apply();
        });
        connect(op, &SliderField::valueChanged, this, [this](double v) {
            m_opacity = v / 100.0;
            apply();
        });
        connect(fill, &SliderField::valueChanged, this, [this](double v) {
            m_fill = v / 100.0;
            apply();
        });
        connect(presets, &QComboBox::activated, this, [this, presets](int i) {
            if (i <= 0)
                return;
            m_style = stylePresets()[i - 1].style;
            presets->setCurrentIndex(0);
            // Recrée les pages pour refléter les nouveaux réglages.
            m_block = true;
            for (int e = 0; e < int(Effect::Count); ++e) {
                m_list->item(e + 1)->setCheckState(m_style.on[e] ? Qt::Checked : Qt::Unchecked);
                if (auto *form = m_pages->widget(e + 1)->findChild<ParamForm *>())
                    form->setValues(m_style.params[e].isEmpty() ? effectDefaults(Effect(e)) : m_style.params[e]);
            }
            m_block = false;
            apply();
        });
        m_pages->addWidget(page);
        m_list->addItem(new QListWidgetItem(tr("Options de fusion")));
    }
    for (int e = 0; e < int(Effect::Count); ++e) {
        auto *item = new QListWidgetItem(effectName(Effect(e)));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(m_style.on[e] ? Qt::Checked : Qt::Unchecked);
        m_list->addItem(item);
        if (m_style.params[e].isEmpty())
            m_style.params[e] = effectDefaults(Effect(e));
        auto *page = new QWidget;
        auto *pv = new QVBoxLayout(page);
        auto *title = ui::label(effectName(Effect(e)), "SectionTitle");
        title->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 11pt;"));
        pv->addWidget(title);
        auto *form = new ParamForm(effectParams(Effect(e)), m_style.params[e]);
        pv->addWidget(form);
        pv->addStretch(1);
        connect(form, &ParamForm::changed, this, [this, e](const QVariantMap &values) {
            m_style.params[e] = values;
            if (!m_style.on[e]) {
                m_style.on[e] = true;
                m_block = true;
                m_list->item(e + 1)->setCheckState(Qt::Checked);
                m_block = false;
            }
            apply();
        });
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);
        m_pages->addWidget(scroll);
    }
    connect(m_list, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_block)
            return;
        const int e = m_list->row(item) - 1;
        if (e < 0)
            return;
        m_style.on[e] = item->checkState() == Qt::Checked;
        apply();
    });
    auto *h = new QHBoxLayout;
    h->addWidget(m_list);
    h->addWidget(m_pages, 1);
    auto *v = new QVBoxLayout(this);
    v->addLayout(h, 1);
    v->addWidget(okCancel(this));
    m_list->setCurrentRow(initialEffect >= 0 ? initialEffect + 1 : 0);
    m_timer.setSingleShot(true);
    m_timer.setInterval(80);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (!m_editor)
            return;
        Layer *ll = m_editor->doc().find(m_id);
        if (!ll)
            return;
        ll->opacity = m_opacity;
        ll->fillOpacity = m_fill;
        ll->blend = m_blend;
        m_editor->setStyle(m_id, m_style, false);
    });
}

void LayerStyleDialog::apply()
{
    m_timer.start();
}

void LayerStyleDialog::accept()
{
    m_timer.stop();
    if (m_editor) {
        if (Layer *l = m_editor->doc().find(m_id)) {
            l->opacity = m_opacity;
            l->fillOpacity = m_fill;
            l->blend = m_blend;
        }
        m_editor->setStyle(m_id, m_style, true);
    }
    QDialog::accept();
}

void LayerStyleDialog::reject()
{
    m_timer.stop();
    if (m_editor)
        m_editor->revert();
    QDialog::reject();
}

// ---------------------------------------------------------------------------
// Remplir / Contour
// ---------------------------------------------------------------------------

FillDialog::FillDialog(const QColor &fg, const QColor &bg, QWidget *parent) : QDialog(parent), m_fg(fg), m_bg(bg)
{
    setWindowTitle(tr("Remplir"));
    auto *form = new QFormLayout;
    m_content = new QComboBox;
    m_content->addItems({tr("Couleur de premier plan"), tr("Couleur d'arrière-plan"), tr("Couleur…"), tr("Noir"), tr("Gris 50 %"), tr("Blanc")});
    m_custom = new ColorButton(fg);
    m_mode = new QComboBox;
    for (BlendMode m : blendModeMenu(false)) {
        if (m == BlendMode::Count)
            m_mode->insertSeparator(m_mode->count());
        else
            m_mode->addItem(blendModeName(m), int(m));
    }
    m_opacity = spin(1, 100, 100, QStringLiteral(" %"));
    form->addRow(tr("Contenu"), m_content);
    form->addRow(tr("Couleur"), m_custom);
    form->addRow(tr("Mode"), m_mode);
    form->addRow(tr("Opacité"), m_opacity);
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    v->addWidget(okCancel(this));
    m_custom->setEnabled(false);
    connect(m_content, &QComboBox::currentIndexChanged, this, [this](int i) { m_custom->setEnabled(i == 2); });
}

QColor FillDialog::color() const
{
    switch (m_content->currentIndex()) {
    case 1: return m_bg;
    case 2: return m_custom->color();
    case 3: return Qt::black;
    case 4: return QColor(128, 128, 128);
    case 5: return Qt::white;
    default: return m_fg;
    }
}

double FillDialog::opacity() const
{
    return m_opacity->value() / 100.0;
}

BlendMode FillDialog::mode() const
{
    return BlendMode(m_mode->currentData().toInt());
}

StrokeDialog::StrokeDialog(const QColor &fg, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Contour"));
    auto *form = new QFormLayout;
    m_width = spin(1, 250, 4, tr(" px"));
    m_color = new ColorButton(fg);
    m_position = new QComboBox;
    m_position->addItems({tr("Extérieur"), tr("Intérieur"), tr("Centre")});
    m_position->setCurrentIndex(2);
    form->addRow(tr("Épaisseur"), m_width);
    form->addRow(tr("Couleur"), m_color);
    form->addRow(tr("Position"), m_position);
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    v->addWidget(okCancel(this));
}

double StrokeDialog::width() const
{
    return m_width->value();
}

QColor StrokeDialog::color() const
{
    return m_color->color();
}

int StrokeDialog::position() const
{
    return m_position->currentIndex();
}

} // namespace mt::photo
