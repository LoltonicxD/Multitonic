#include "tools/photo/ToolOptions.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/photo/CanvasView.h"
#include "tools/photo/Editor.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>

namespace mt::photo {

namespace {

QLabel *caption(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("PageSubtitle"));
    return l;
}

} // namespace

ToolOptionsBar::ToolOptionsBar(Workspace *ws, QWidget *parent) : QWidget(parent), m_ws(ws)
{
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(10, 4, 10, 4);
    setMinimumHeight(40);
    connect(ws, &Workspace::toolChanged, this, &ToolOptionsBar::rebuild);
    rebuild();
}

void ToolOptionsBar::rebuild()
{
    if (m_content) {
        m_row->removeWidget(m_content);
        m_content->hide();
        m_content->deleteLater();
    }
    m_content = new QWidget;
    auto *row = new QHBoxLayout(m_content);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    m_row->addWidget(m_content);

    ToolSettings &s = m_ws->settings();
    const ToolKind tool = m_ws->tool();
    const ToolInfo info = toolInfo(tool);
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(info.icon, theme::accent, 20));
    row->addWidget(icon);
    auto *name = new QLabel(info.name);
    name->setStyleSheet(QStringLiteral("font-weight: 700;"));
    row->addWidget(name);
    row->addSpacing(8);

    auto changed = [this] { m_ws->settingsEdited(); };
    auto addSpin = [&](const QString &label, int min, int max, int &ref, const QString &suffix = {}, const QString &tip = {}) {
        row->addWidget(caption(label));
        auto *sp = new QSpinBox;
        sp->setRange(min, max);
        sp->setValue(ref);
        sp->setSuffix(suffix);
        sp->setToolTip(tip);
        sp->setKeyboardTracking(false);
        row->addWidget(sp);
        connect(sp, &QSpinBox::valueChanged, this, [&ref, changed](int v) {
            ref = v;
            changed();
        });
        // Les raccourcis [ et ] changent la taille : on garde le champ à jour.
        if (&ref == &m_ws->settings().size)
            connect(m_ws, &Workspace::settingsChanged, sp, [sp, &ref] {
                if (sp->value() != ref) {
                    const QSignalBlocker b(sp);
                    sp->setValue(ref);
                }
            });
        return sp;
    };
    auto addCheck = [&](const QString &label, bool &ref, const QString &tip = {}) {
        auto *c = new QCheckBox(label);
        c->setChecked(ref);
        c->setToolTip(tip);
        row->addWidget(c);
        connect(c, &QCheckBox::toggled, this, [&ref, changed](bool on) {
            ref = on;
            changed();
        });
        return c;
    };
    auto addCombo = [&](const QString &label, const QStringList &items, int &ref) {
        if (!label.isEmpty())
            row->addWidget(caption(label));
        auto *c = new QComboBox;
        c->addItems(items);
        c->setCurrentIndex(std::clamp(ref, 0, int(items.size()) - 1));
        row->addWidget(c);
        connect(c, &QComboBox::currentIndexChanged, this, [&ref, changed](int i) {
            ref = i;
            changed();
        });
        return c;
    };
    auto addSelectionModes = [&] {
        auto *group = new QButtonGroup(m_content);
        const QStringList tips{tr("Nouvelle sélection"), tr("Ajouter à la sélection (Maj)"), tr("Soustraire de la sélection (Alt)"),
                               tr("Intersection (Maj+Alt)")};
        const QStringList labels{QStringLiteral("▢"), QStringLiteral("+"), QStringLiteral("−"), QStringLiteral("∩")};
        for (int i = 0; i < 4; ++i) {
            auto *b = new QToolButton;
            b->setText(labels[i]);
            b->setToolTip(tips[i]);
            b->setCheckable(true);
            b->setChecked(s.selectionMode == i);
            b->setFixedSize(28, 26);
            group->addButton(b, i);
            row->addWidget(b);
        }
        connect(group, &QButtonGroup::idClicked, this, [this, changed](int id) {
            m_ws->settings().selectionMode = id;
            changed();
        });
        row->addSpacing(6);
    };
    auto addBrushBasics = [&](bool hardness = true) {
        addSpin(tr("Taille"), 1, 2000, s.size, QStringLiteral(" px"), tr("Taille de la forme ([ et ])"));
        if (hardness)
            addSpin(tr("Dureté"), 0, 100, s.hardness, QStringLiteral(" %"));
    };

    switch (tool) {
    case ToolKind::Move: {
        addCheck(tr("Sélection automatique"), s.autoSelect, tr("Sélectionne le calque cliqué (ou Ctrl+clic)"));
        auto *tf = ui::button(tr("Transformer (Ctrl+T)"), "photo/transform");
        connect(tf, &QPushButton::clicked, this, &ToolOptionsBar::transformRequested);
        row->addWidget(tf);
        row->addSpacing(8);
        row->addWidget(caption(tr("Aligner sur l'image :")));
        const QStringList al{tr("Gauche"), tr("Centre H"), tr("Droite"), tr("Haut"), tr("Centre V"), tr("Bas")};
        for (int i = 0; i < al.size(); ++i) {
            auto *b = new QToolButton;
            b->setText(al[i]);
            connect(b, &QToolButton::clicked, this, [this, i] {
                if (m_editor)
                    m_editor->alignActive(i);
            });
            row->addWidget(b);
        }
        break;
    }
    case ToolKind::MarqueeRect:
    case ToolKind::MarqueeEllipse:
        addSelectionModes();
        addSpin(tr("Contour progressif"), 0, 250, s.feather, QStringLiteral(" px"));
        addCheck(tr("Lissage"), s.antialias);
        addCombo(tr("Style"), {tr("Normal"), tr("Proportions fixes"), tr("Taille fixe")}, s.marqueeStyle);
        addSpin(tr("L"), 1, 30000, s.fixedW);
        addSpin(tr("H"), 1, 30000, s.fixedH);
        break;
    case ToolKind::Lasso:
    case ToolKind::PolyLasso:
        addSelectionModes();
        addSpin(tr("Contour progressif"), 0, 250, s.feather, QStringLiteral(" px"));
        addCheck(tr("Lissage"), s.antialias);
        if (tool == ToolKind::PolyLasso)
            row->addWidget(caption(tr("Clic : point · Double-clic ou Entrée : fermer · Retour arrière : annuler un point")));
        break;
    case ToolKind::MagicWand:
        addSelectionModes();
        addSpin(tr("Tolérance"), 0, 255, s.tolerance);
        addCheck(tr("Lissage"), s.antialias);
        addCheck(tr("Pixels contigus"), s.contiguous);
        addCheck(tr("Échantillonner tous les calques"), s.sampleMerged);
        break;
    case ToolKind::Crop: {
        addCombo(tr("Proportions"), {tr("Libre"), tr("Originales"), QStringLiteral("1:1"), QStringLiteral("4:3"), QStringLiteral("3:2"),
                                     QStringLiteral("16:9"), QStringLiteral("9:16"), QStringLiteral("4:5")},
                 s.cropRatio);
        auto *apply = ui::button(tr("Recadrer (Entrée)"), "check", true);
        auto *cancel = ui::button(tr("Annuler (Échap)"), "x");
        connect(apply, &QPushButton::clicked, this, [this] {
            if (m_editor)
                m_editor->commitCrop();
        });
        connect(cancel, &QPushButton::clicked, this, [this] {
            if (m_editor)
                m_editor->cancelCrop();
        });
        row->addWidget(apply);
        row->addWidget(cancel);
        break;
    }
    case ToolKind::Eyedropper:
        row->addWidget(caption(tr("Échantillon")));
        {
            auto *c = new QComboBox;
            const QVector<int> sizes{1, 3, 5, 11};
            for (int v : sizes)
                c->addItem(v == 1 ? tr("Pixel") : tr("Moyenne %1 × %1").arg(v), v);
            c->setCurrentIndex(std::max(0, c->findData(s.sampleSize)));
            row->addWidget(c);
            connect(c, &QComboBox::currentIndexChanged, this, [this, c, changed](int) {
                m_ws->settings().sampleSize = c->currentData().toInt();
                changed();
            });
        }
        row->addWidget(caption(tr("Clic : premier plan · Alt+clic : arrière-plan")));
        break;
    case ToolKind::Brush:
    case ToolKind::Pencil:
    case ToolKind::Eraser:
        addBrushBasics(tool != ToolKind::Pencil);
        addSpin(tr("Opacité"), 1, 100, s.opacity, QStringLiteral(" %"));
        if (tool != ToolKind::Pencil)
            addSpin(tr("Flux"), 1, 100, s.flow, QStringLiteral(" %"));
        addSpin(tr("Espacement"), 1, 200, s.spacing, QStringLiteral(" %"));
        addCheck(tr("Forme carrée"), s.squareTip);
        break;
    case ToolKind::CloneStamp:
    case ToolKind::Healing:
        addBrushBasics();
        if (tool == ToolKind::CloneStamp)
            addSpin(tr("Opacité"), 1, 100, s.opacity, QStringLiteral(" %"));
        addCheck(tr("Aligné"), s.aligned);
        addCheck(tr("Tous les calques"), s.sampleMerged);
        row->addWidget(caption(tr("Alt+clic : choisir la source")));
        break;
    case ToolKind::Dodge:
    case ToolKind::Burn:
        addBrushBasics();
        addCombo(tr("Plage"), {tr("Tons foncés"), tr("Tons moyens"), tr("Tons clairs")}, s.tonalRange);
        addSpin(tr("Exposition"), 1, 100, s.strength, QStringLiteral(" %"));
        break;
    case ToolKind::Sponge: {
        addBrushBasics();
        int mode = s.spongeSaturate ? 1 : 0;
        row->addWidget(caption(tr("Mode")));
        auto *c = new QComboBox;
        c->addItems({tr("Désaturer"), tr("Saturer")});
        c->setCurrentIndex(mode);
        row->addWidget(c);
        connect(c, &QComboBox::currentIndexChanged, this, [this, changed](int i) {
            m_ws->settings().spongeSaturate = i == 1;
            changed();
        });
        addSpin(tr("Flux"), 1, 100, s.strength, QStringLiteral(" %"));
        break;
    }
    case ToolKind::Blur:
    case ToolKind::Sharpen:
    case ToolKind::Smudge:
        addBrushBasics();
        addSpin(tr("Intensité"), 1, 100, s.strength, QStringLiteral(" %"));
        break;
    case ToolKind::Bucket:
        addSpin(tr("Opacité"), 1, 100, s.opacity, QStringLiteral(" %"));
        addSpin(tr("Tolérance"), 0, 255, s.tolerance);
        addCheck(tr("Lissage"), s.antialias);
        addCheck(tr("Pixels contigus"), s.contiguous);
        addCheck(tr("Tous les calques"), s.sampleMerged);
        break;
    case ToolKind::Gradient:
        addCombo(tr("Dégradé"), {tr("Premier plan → arrière-plan"), tr("Premier plan → transparent"), tr("Noir → blanc"), tr("Spectre"),
                                 tr("Coucher de soleil")},
                 s.gradientPreset);
        addCombo(QString(), {tr("Linéaire"), tr("Radial"), tr("Angulaire"), tr("Réfléchi"), tr("Losange")}, s.gradientKind);
        addSpin(tr("Opacité"), 1, 100, s.opacity, QStringLiteral(" %"));
        addCheck(tr("Inverser"), s.gradientReverse);
        addCheck(tr("Tramage"), s.gradientDither);
        break;
    case ToolKind::Text: {
        auto *font = new QFontComboBox;
    font->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    font->setMinimumContentsLength(10);
        if (!s.fontFamily.isEmpty())
            font->setCurrentFont(QFont(s.fontFamily));
        row->addWidget(font);
        connect(font, &QFontComboBox::currentFontChanged, this, [this, changed](const QFont &f) {
            m_ws->settings().fontFamily = f.family();
            changed();
        });
        addSpin(tr("Taille"), 4, 1000, s.fontSize, QStringLiteral(" px"));
        addCheck(tr("Gras"), s.bold);
        addCheck(tr("Italique"), s.italic);
        addCombo(QString(), {tr("Gauche"), tr("Centre"), tr("Droite")}, s.textAlign);
        row->addWidget(caption(tr("Cliquez dans l'image pour ajouter un texte ; il se modifie dans Propriétés.")));
        break;
    }
    case ToolKind::Shape: {
        QStringList kinds;
        for (int k = 0; k <= int(ShapeKind::Heart); ++k)
            kinds << shapeKindName(ShapeKind(k));
        addCombo(tr("Forme"), kinds, s.shapeKind);
        addCheck(tr("Remplissage"), s.shapeFill);
        addCheck(tr("Contour"), s.shapeStroke);
        addSpin(tr("Épaisseur"), 1, 200, s.strokeWidth, QStringLiteral(" px"));
        addSpin(tr("Arrondi"), 0, 1000, s.cornerRadius, QStringLiteral(" px"));
        addSpin(tr("Côtés"), 3, 50, s.sides);
        break;
    }
    case ToolKind::Hand:
    case ToolKind::Zoom: {
        const QStringList labels{tr("Adapter à l'écran"), tr("100 %"), tr("Zoom +"), tr("Zoom −")};
        for (int i = 0; i < labels.size(); ++i) {
            auto *b = ui::button(labels[i]);
            connect(b, &QPushButton::clicked, this, [this, i] {
                if (!m_canvas)
                    return;
                switch (i) {
                case 0: m_canvas->fitToView(); break;
                case 1: m_canvas->actualSize(); break;
                case 2: m_canvas->zoomIn(); break;
                default: m_canvas->zoomOut(); break;
                }
            });
            row->addWidget(b);
        }
        row->addWidget(caption(tr("Astuce : maintenez Espace pour déplacer la vue avec n'importe quel outil.")));
        break;
    }
    case ToolKind::Count:
        break;
    }
    row->addStretch(1);
}

// ---------------------------------------------------------------------------
// ColorWell
// ---------------------------------------------------------------------------

ColorWell::ColorWell(Workspace *ws, QWidget *parent) : QWidget(parent), m_ws(ws)
{
    setFixedSize(56, 60);
    setCursor(Qt::PointingHandCursor);
    setToolTip(tr("Couleurs de premier plan et d'arrière-plan (X : inverser, D : par défaut)"));
    connect(ws, &Workspace::colorsChanged, this, qOverload<>(&QWidget::update));
}

void ColorWell::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    auto swatch = [&](const QRect &r, const QColor &c) {
        p.setPen(QPen(theme::isDark() ? QColor(255, 255, 255, 200) : QColor(0, 0, 0, 160), 1.5));
        p.setBrush(c);
        p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    };
    swatch(bgRect(), m_ws->background());
    swatch(fgRect(), m_ws->foreground());
    p.drawPixmap(swapRect(), icons::pixmap("photo/swap", theme::textMuted, 14));
    // Réinitialisation : mini noir/blanc.
    const QRect r = resetRect();
    p.setPen(QPen(theme::textMuted, 1));
    p.setBrush(Qt::white);
    p.drawRect(QRectF(r.left() + 5, r.top() + 5, 9, 9));
    p.setBrush(Qt::black);
    p.drawRect(QRectF(r.left() + 1, r.top() + 1, 9, 9));
}

void ColorWell::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    if (swapRect().contains(pos)) {
        m_ws->swapColors();
    } else if (resetRect().contains(pos)) {
        m_ws->resetColors();
    } else if (fgRect().contains(pos)) {
        const QColor c = QColorDialog::getColor(m_ws->foreground(), this, tr("Couleur de premier plan"));
        if (c.isValid())
            m_ws->setForeground(c);
    } else if (bgRect().contains(pos)) {
        const QColor c = QColorDialog::getColor(m_ws->background(), this, tr("Couleur d'arrière-plan"));
        if (c.isValid())
            m_ws->setBackground(c);
    }
}

} // namespace mt::photo
