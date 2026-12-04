#include "tools/editor/InspectorPanels.h"

#include "core/Format.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/editor/ColorWidgets.h"
#include "tools/editor/Effects.h"
#include "tools/editor/MediaPool.h"
#include "tools/editor/TextRenderer.h"
#include "tools/editor/VisualGalleries.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTransform>

#include <cmath>
#include <algorithm>

namespace mt::editor {

namespace {

QLabel *section(const QString &text)
{
    auto *l = ui::label(text, "SidebarSection");
    l->setContentsMargins(0, 10, 0, 2);
    return l;
}

QDoubleSpinBox *seconds(double min, double max, double step = 0.1)
{
    auto *s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setDecimals(2);
    s->setSingleStep(step);
    s->setSuffix(QStringLiteral(" s"));
    s->setKeyboardTracking(false);
    return s;
}

QWidget *row(const QString &label, QWidget *field)
{
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 2, 0, 2);
    auto *l = ui::label(label, "Muted");
    h->addWidget(l, 1);
    h->addWidget(field);
    return w;
}

} // namespace

// ---------------------------------------------------------------------------
// ColorButton
// ---------------------------------------------------------------------------

ColorButton::ColorButton(bool alpha, QWidget *parent) : QPushButton(parent), m_alpha(alpha)
{
    setFixedSize(44, 30);
    setCursor(Qt::PointingHandCursor);
    connect(this, &QPushButton::clicked, this, [this] {
        QColorDialog::ColorDialogOptions opts;
        if (m_alpha)
            opts |= QColorDialog::ShowAlphaChannel;
        const QColor c = QColorDialog::getColor(m_color, this, tr("Choisir une couleur"), opts);
        if (c.isValid()) {
            setColor(c);
            emit colorPicked(c);
        }
    });
}

void ColorButton::setColor(const QColor &c)
{
    m_color = c;
    QPixmap pm(26, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    // Damier pour les couleurs transparentes
    p.fillRect(QRect(0, 0, 26, 16), Qt::white);
    for (int y = 0; y < 16; y += 4)
        for (int x = (y / 4) % 2 * 4; x < 26; x += 8)
            p.fillRect(QRect(x, y, 4, 4), QColor(200, 200, 200));
    p.fillRect(QRect(0, 0, 26, 16), c);
    p.setPen(QColor(0, 0, 0, 80));
    p.drawRect(QRect(0, 0, 25, 15));
    p.end();
    setIcon(QIcon(pm));
    setIconSize(pm.size());
}

// ---------------------------------------------------------------------------
// ClipPanel
// ---------------------------------------------------------------------------

ClipPanel::ClipPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    m_title = ui::label(QString(), "SectionTitle");
    m_title->setWordWrap(true);
    m_info = ui::label(QString(), "Muted");
    m_info->setWordWrap(true);
    v->addWidget(m_title);
    v->addWidget(m_info);

    auto *actions = new QHBoxLayout;
    auto *split = ui::button(tr("Diviser"), QStringLiteral("scissors"));
    split->setToolTip(tr("Couper le clip à la tête de lecture (S)"));
    auto *dup = ui::iconButton(QStringLiteral("copy"), tr("Dupliquer (Ctrl+D)"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer (Suppr)"));
    actions->addWidget(split);
    actions->addStretch();
    actions->addWidget(dup);
    actions->addWidget(del);
    v->addLayout(actions);
    connect(split, &QPushButton::clicked, this, &ClipPanel::splitRequested);
    connect(dup, &QPushButton::clicked, this, &ClipPanel::duplicateRequested);
    connect(del, &QPushButton::clicked, this, &ClipPanel::deleteRequested);

    v->addWidget(section(tr("VITESSE")));
    m_speed = new SliderRow(tr("Vitesse"), 25, 400, 100, QStringLiteral(" %"));
    m_speed->setToolTips(tr("25 % (ralenti ×4) à 400 % (accéléré ×4). Le son suit sans changer de hauteur."));
    v->addWidget(m_speed);
    auto *presets = new QHBoxLayout;
    presets->setSpacing(4);
    for (const double s : {0.5, 1.0, 1.5, 2.0, 3.0}) {
        auto *b = new QToolButton;
        b->setText(QStringLiteral("%1×").arg(QLocale().toString(s)));
        b->setCursor(Qt::PointingHandCursor);
        presets->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, s] {
            m_speed->setValue(int(s * 100));
            m_clip.speed = s;
            edited(QStringLiteral("speedPreset"));
        });
    }
    presets->addStretch();
    v->addLayout(presets);
    connect(m_speed, &SliderRow::valueChanged, this, [this](int value) {
        m_clip.speed = value / 100.0;
        edited(QStringLiteral("speed"));
    });

    m_durationRow = new QWidget;
    auto *dr = new QVBoxLayout(m_durationRow);
    dr->setContentsMargins(0, 0, 0, 0);
    m_duration = seconds(0.1, 3600);
    dr->addWidget(row(tr("Durée de l'image"), m_duration));
    v->addWidget(m_durationRow);
    connect(m_duration, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_clip.out = d;
        edited(QStringLiteral("duration"));
    });

    v->addWidget(section(tr("SON")));
    m_volume = new SliderRow(tr("Volume"), 0, 200, 100, QStringLiteral(" %"));
    v->addWidget(m_volume);
    m_muted = new QCheckBox(tr("Couper le son du clip"));
    v->addWidget(m_muted);
    connect(m_volume, &SliderRow::valueChanged, this, [this](int value) {
        m_clip.volume = value / 100.0;
        edited(QStringLiteral("volume"));
    });
    connect(m_muted, &QCheckBox::toggled, this, [this](bool on) {
        m_clip.muted = on;
        edited(QStringLiteral("muted"));
    });

    v->addWidget(section(tr("CADRAGE")));
    m_fit = new QComboBox;
    m_fit->addItem(tr("Ajuster (bandes noires)"), 0);
    m_fit->addItem(tr("Remplir (rogner)"), 1);
    v->addWidget(row(tr("Dans l'image"), m_fit));
    m_zoom = new SliderRow(tr("Zoom"), 100, 300, 100, QStringLiteral(" %"));
    v->addWidget(m_zoom);
    connect(m_fit, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_clip.fit = i == 1 ? FitMode::Fill : FitMode::Fit;
        edited(QStringLiteral("fit"));
    });
    connect(m_zoom, &SliderRow::valueChanged, this, [this](int value) {
        m_clip.zoom = value / 100.0;
        edited(QStringLiteral("zoom"));
    });

    m_transitionBox = new QWidget;
    auto *tv = new QVBoxLayout(m_transitionBox);
    tv->setContentsMargins(0, 0, 0, 0);
    tv->addWidget(section(tr("TRANSITION VERS LE CLIP SUIVANT")));
    m_transition = new QComboBox;
    m_transition->setMaxVisibleItems(20);
    {
        QString category;
        for (const TransitionKind &k : transitionKinds()) {
            if (k.category != category) {
                category = k.category;
                m_transition->insertSeparator(m_transition->count());
            }
            m_transition->addItem(k.category.isEmpty() ? k.label : k.label + QStringLiteral("  ·  ") + k.category, k.id);
        }
    }
    tv->addWidget(m_transition);
    auto *more = ui::label(tr("Cliquez sur la pastille entre deux clips dans la timeline pour voir toutes les "
                              "transitions en vignettes animées."),
                           "Muted");
    more->setWordWrap(true);
    tv->addWidget(more);
    m_transitionDuration = seconds(0.1, 5, 0.1);
    tv->addWidget(row(tr("Durée"), m_transitionDuration));
    m_transitionAll = ui::button(tr("Appliquer à toutes les coupes"), QStringLiteral("blend"));
    tv->addWidget(m_transitionAll);
    v->addWidget(m_transitionBox);
    connect(m_transition, &QComboBox::currentIndexChanged, this, [this] {
        m_clip.transition = m_transition->currentData().toString();
        m_transitionDuration->setEnabled(!m_clip.transition.isEmpty());
        edited(QStringLiteral("transition"));
    });
    connect(m_transitionDuration, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_clip.transitionDuration = d;
        edited(QStringLiteral("transitionDuration"));
    });
    connect(m_transitionAll, &QPushButton::clicked, this, [this] {
        emit transitionToAllRequested(m_clip.transition, m_clip.transitionDuration);
    });
    v->addStretch();
}

void ClipPanel::setClip(const VideoClip &clip, const MediaEntry *media, bool isLast)
{
    m_clip = clip;
    m_title->setText(QFileInfo(clip.path).fileName());
    QStringList info;
    if (clip.kind == MediaKind::Image) {
        info << tr("Image fixe");
    } else {
        info << tr("Extrait %1 → %2 de %3")
                    .arg(fmt::duration(clip.in), fmt::duration(clip.out), fmt::duration(clip.sourceDuration));
        if (media && media->info.valid)
            info << media->info.shortDescription();
    }
    info << tr("Durée sur la timeline : %1").arg(fmt::duration(clip.length()));
    m_info->setText(info.join(QStringLiteral(" · ")));

    const QSignalBlocker b1(m_duration), b2(m_muted), b3(m_fit), b4(m_transition), b5(m_transitionDuration);
    m_speed->setValue(int(std::lround(clip.speed * 100)));
    m_volume->setValue(int(std::lround(clip.volume * 100)));
    m_zoom->setValue(int(std::lround(clip.zoom * 100)));
    m_muted->setChecked(clip.muted);
    const bool hasSound = clip.kind != MediaKind::Image && clip.hasAudio;
    m_volume->setEnabled(hasSound);
    m_muted->setEnabled(hasSound);
    m_durationRow->setVisible(clip.kind == MediaKind::Image);
    m_duration->setValue(clip.out);
    m_fit->setCurrentIndex(clip.fit == FitMode::Fill ? 1 : 0);
    m_transition->setCurrentIndex(std::max(0, m_transition->findData(clip.transition)));
    m_transitionDuration->setValue(clip.transitionDuration);
    m_transitionDuration->setEnabled(!clip.transition.isEmpty());
    m_transitionBox->setVisible(!isLast);
}

void ClipPanel::edited(const QString &key)
{
    emit clipEdited(m_clip, key);
}

// ---------------------------------------------------------------------------
// TextPanel
// ---------------------------------------------------------------------------

TextPanel::TextPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);

    auto *head = new QHBoxLayout;
    head->addWidget(ui::label(tr("Texte"), "SectionTitle"), 1);
    auto *dup = ui::iconButton(QStringLiteral("copy"), tr("Dupliquer (Ctrl+D)"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer (Suppr)"));
    head->addWidget(dup);
    head->addWidget(del);
    v->addLayout(head);
    connect(dup, &QPushButton::clicked, this, &TextPanel::duplicateRequested);
    connect(del, &QPushButton::clicked, this, &TextPanel::deleteRequested);

    m_edit = new QPlainTextEdit;
    m_edit->setPlaceholderText(tr("Votre texte…"));
    m_edit->setFixedHeight(70);
    v->addWidget(m_edit);
    connect(m_edit, &QPlainTextEdit::textChanged, this, [this] {
        m_text.text = m_edit->toPlainText();
        edited(QStringLiteral("text"));
    });

    // ----- Styles prêts à l'emploi -----
    v->addWidget(section(tr("STYLES")));
    m_styles = new TextStyleGallery;
    v->addWidget(m_styles);
    auto *styleAll = ui::button(tr("Appliquer ce style à tous les textes"), QStringLiteral("sparkles"));
    v->addWidget(styleAll);
    connect(m_styles, &TileGallery::picked, this, [this](const QString &id) {
        const int i = TextStyleGallery::styleIndex(id);
        if (i < 0)
            return;
        text::applyStyle(m_text, text::styles().at(i).look);
        edited(QStringLiteral("style"));
        setText(m_text);
    });
    connect(styleAll, &QPushButton::clicked, this, [this] { emit styleToAllRequested(m_text); });

    // ----- Police -----
    v->addWidget(section(tr("POLICE")));
    m_font = new FontPicker;
    v->addWidget(m_font);
    connect(m_font, &FontPicker::familyPicked, this, [this](const QString &family) {
        m_text.font = family;
        edited(QStringLiteral("font"));
    });
    auto *styleRow = new QHBoxLayout;
    m_bold = new QToolButton;
    m_bold->setText(QStringLiteral("G"));
    m_bold->setToolTip(tr("Gras"));
    m_bold->setCheckable(true);
    QFont bf = m_bold->font();
    bf.setBold(true);
    m_bold->setFont(bf);
    m_italic = new QToolButton;
    m_italic->setText(QStringLiteral("I"));
    m_italic->setToolTip(tr("Italique"));
    m_italic->setCheckable(true);
    QFont itf = m_italic->font();
    itf.setItalic(true);
    m_italic->setFont(itf);
    styleRow->addWidget(m_bold);
    styleRow->addWidget(m_italic);
    styleRow->addStretch();
    v->addLayout(styleRow);
    connect(m_bold, &QToolButton::toggled, this, [this](bool on) {
        m_text.bold = on;
        edited(QStringLiteral("bold"));
    });
    connect(m_italic, &QToolButton::toggled, this, [this](bool on) {
        m_text.italic = on;
        edited(QStringLiteral("italic"));
    });

    m_size = new SliderRow(tr("Taille"), 2, 30, 8, QStringLiteral(" %"));
    m_size->setToolTips(tr("Hauteur des lettres, en % du petit côté de l'image"));
    v->addWidget(m_size);
    connect(m_size, &SliderRow::valueChanged, this, [this](int value) {
        m_text.size = value;
        edited(QStringLiteral("size"));
    });
    m_spacing = new SliderRow(tr("Espacement"), -10, 80, 0, QStringLiteral(" %"));
    m_spacing->setToolTips(tr("Espace entre les lettres"));
    v->addWidget(m_spacing);
    connect(m_spacing, &SliderRow::valueChanged, this, [this](int value) {
        m_text.letterSpacing = value;
        edited(QStringLiteral("letterSpacing"));
    });

    // ----- Couleur et dégradé -----
    v->addWidget(section(tr("COULEUR")));
    auto *colorRow = new QHBoxLayout;
    m_color = new ColorButton(true);
    m_color->setToolTip(tr("Couleur du texte"));
    m_gradient = new QCheckBox(tr("Dégradé vers"));
    m_color2 = new ColorButton(true);
    m_color2->setToolTip(tr("Seconde couleur du dégradé"));
    colorRow->addWidget(m_color);
    colorRow->addSpacing(8);
    colorRow->addWidget(m_gradient);
    colorRow->addWidget(m_color2);
    colorRow->addStretch();
    v->addLayout(colorRow);
    m_gradientAngle = new SliderRow(tr("Angle du dégradé"), 0, 360, 90, QStringLiteral("°"));
    v->addWidget(m_gradientAngle);
    connect(m_color, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.color = c;
        edited(QStringLiteral("color"));
    });
    connect(m_gradient, &QCheckBox::toggled, this, [this](bool on) {
        m_text.gradient = on;
        updateEnabled();
        edited(QStringLiteral("gradient"));
    });
    connect(m_color2, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.color2 = c;
        m_text.gradient = true;
        const QSignalBlocker b(m_gradient);
        m_gradient->setChecked(true);
        updateEnabled();
        edited(QStringLiteral("color2"));
    });
    connect(m_gradientAngle, &SliderRow::valueChanged, this, [this](int value) {
        m_text.gradientAngle = value;
        edited(QStringLiteral("gradientAngle"));
    });

    // ----- Contour -----
    m_outline = new SliderRow(tr("Contour"), 0, 30, 0);
    m_outlineColor = new ColorButton(false);
    auto *outlineRow = new QHBoxLayout;
    outlineRow->addWidget(m_outline, 1);
    outlineRow->addWidget(m_outlineColor, 0, Qt::AlignBottom);
    v->addLayout(outlineRow);
    connect(m_outline, &SliderRow::valueChanged, this, [this](int value) {
        m_text.outline = value;
        edited(QStringLiteral("outline"));
    });
    connect(m_outlineColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.outlineColor = c;
        edited(QStringLiteral("outlineColor"));
    });

    // ----- Ombre -----
    v->addWidget(section(tr("OMBRE ET LUEUR")));
    auto *shadowRow = new QHBoxLayout;
    m_shadow = new QCheckBox(tr("Ombre portée"));
    m_shadowColor = new ColorButton(true);
    shadowRow->addWidget(m_shadow, 1);
    shadowRow->addWidget(m_shadowColor);
    v->addLayout(shadowRow);
    m_shadowBlur = new SliderRow(tr("Douceur"), 0, 100, 0);
    m_shadowDistance = new SliderRow(tr("Distance"), 0, 40, 8);
    v->addWidget(m_shadowBlur);
    v->addWidget(m_shadowDistance);
    connect(m_shadow, &QCheckBox::toggled, this, [this](bool on) {
        m_text.shadow = on;
        updateEnabled();
        edited(QStringLiteral("shadow"));
    });
    connect(m_shadowColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.shadowColor = c;
        edited(QStringLiteral("shadowColor"));
    });
    connect(m_shadowBlur, &SliderRow::valueChanged, this, [this](int value) {
        m_text.shadowBlur = value;
        edited(QStringLiteral("shadowBlur"));
    });
    connect(m_shadowDistance, &SliderRow::valueChanged, this, [this](int value) {
        m_text.shadowDistance = value;
        edited(QStringLiteral("shadowDistance"));
    });

    auto *glowRow = new QHBoxLayout;
    m_glow = new QCheckBox(tr("Lueur (néon)"));
    m_glowColor = new ColorButton(false);
    glowRow->addWidget(m_glow, 1);
    glowRow->addWidget(m_glowColor);
    v->addLayout(glowRow);
    m_glowSize = new SliderRow(tr("Rayonnement"), 0, 100, 40);
    v->addWidget(m_glowSize);
    connect(m_glow, &QCheckBox::toggled, this, [this](bool on) {
        m_text.glow = on;
        updateEnabled();
        edited(QStringLiteral("glow"));
    });
    connect(m_glowColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.glowColor = c;
        m_text.glow = true;
        const QSignalBlocker b(m_glow);
        m_glow->setChecked(true);
        updateEnabled();
        edited(QStringLiteral("glowColor"));
    });
    connect(m_glowSize, &SliderRow::valueChanged, this, [this](int value) {
        m_text.glowSize = value;
        edited(QStringLiteral("glowSize"));
    });

    auto *bgRow = new QHBoxLayout;
    m_background = new QCheckBox(tr("Fond (étiquette)"));
    m_backgroundColor = new ColorButton(true);
    bgRow->addWidget(m_background, 1);
    bgRow->addWidget(m_backgroundColor);
    v->addLayout(bgRow);
    connect(m_background, &QCheckBox::toggled, this, [this](bool on) {
        m_text.background = on;
        edited(QStringLiteral("background"));
    });
    connect(m_backgroundColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.backgroundColor = c;
        m_text.background = true;
        edited(QStringLiteral("backgroundColor"));
        const QSignalBlocker b(m_background);
        m_background->setChecked(true);
    });

    // ----- Position -----
    v->addWidget(section(tr("POSITION")));
    auto *pos = new QHBoxLayout;
    pos->setSpacing(4);
    const QList<QPair<QString, double>> places{{tr("Haut"), 0.14}, {tr("Centre"), 0.5}, {tr("Bas"), 0.84}};
    for (const auto &[name, y] : places) {
        auto *b = new QToolButton;
        b->setText(name);
        b->setCursor(Qt::PointingHandCursor);
        pos->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, y = y] {
            m_text.position = QPointF(0.5, y);
            edited(QStringLiteral("place"));
        });
    }
    pos->addStretch();
    v->addLayout(pos);
    auto *hint = ui::label(tr("Astuce : faites glisser le texte directement dans l'aperçu."), "Muted");
    hint->setWordWrap(true);
    v->addWidget(hint);

    // ----- Animations -----
    v->addWidget(section(tr("ANIMATIONS")));
    m_animIn = new QComboBox;
    m_animOut = new QComboBox;
    for (const TextAnimationKind &k : textAnimations()) {
        m_animIn->addItem(k.label, int(k.id));
        m_animOut->addItem(k.label, int(k.id));
    }
    m_loop = new QComboBox;
    for (const TextLoopKind &k : textLoops())
        m_loop->addItem(k.label, int(k.id));
    m_animDuration = seconds(0.1, 5, 0.1);
    v->addWidget(row(tr("Entrée"), m_animIn));
    v->addWidget(row(tr("Sortie"), m_animOut));
    v->addWidget(row(tr("En boucle"), m_loop));
    v->addWidget(row(tr("Durée de l'entrée / sortie"), m_animDuration));
    connect(m_animIn, &QComboBox::currentIndexChanged, this, [this] {
        m_text.animationIn = TextAnimation(m_animIn->currentData().toInt());
        edited(QStringLiteral("animationIn"));
    });
    connect(m_animOut, &QComboBox::currentIndexChanged, this, [this] {
        m_text.animationOut = TextAnimation(m_animOut->currentData().toInt());
        edited(QStringLiteral("animationOut"));
    });
    connect(m_loop, &QComboBox::currentIndexChanged, this, [this] {
        m_text.loop = TextLoop(m_loop->currentData().toInt());
        edited(QStringLiteral("loop"));
    });
    connect(m_animDuration, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_text.animationDuration = d;
        edited(QStringLiteral("animationDuration"));
    });

    v->addWidget(section(tr("MINUTAGE")));
    m_start = seconds(0, 36000);
    m_duration = seconds(0.1, 36000);
    v->addWidget(row(tr("Début"), m_start));
    v->addWidget(row(tr("Durée"), m_duration));
    connect(m_start, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        m_text.start = s;
        edited(QStringLiteral("start"));
    });
    connect(m_duration, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_text.duration = d;
        edited(QStringLiteral("textDuration"));
    });
    v->addStretch();
}

void TextPanel::updateEnabled()
{
    m_color2->setEnabled(m_text.gradient);
    m_gradientAngle->setEnabled(m_text.gradient);
    m_shadowColor->setEnabled(m_text.shadow);
    m_shadowBlur->setEnabled(m_text.shadow);
    m_shadowDistance->setEnabled(m_text.shadow);
    m_glowColor->setEnabled(m_text.glow);
    m_glowSize->setEnabled(m_text.glow);
}

void TextPanel::setText(const TextClip &text)
{
    const bool sameClip = text.id == m_text.id;
    m_text = text;
    const QSignalBlocker b1(m_edit), b2(m_font), b3(m_bold), b4(m_italic), b5(m_shadow), b6(m_background),
        b7(m_animIn), b8(m_start), b9(m_duration), b10(m_animOut), b11(m_loop), b12(m_animDuration), b13(m_gradient),
        b14(m_glow);
    if (!sameClip || m_edit->toPlainText() != text.text)
        m_edit->setPlainText(text.text);
    m_font->setFamily(text.font);
    m_bold->setChecked(text.bold);
    m_italic->setChecked(text.italic);
    m_size->setValue(int(std::lround(text.size)));
    m_spacing->setValue(int(std::lround(text.letterSpacing)));
    m_color->setColor(text.color);
    m_gradient->setChecked(text.gradient);
    m_color2->setColor(text.color2);
    m_gradientAngle->setValue(int(std::lround(text.gradientAngle)));
    m_outline->setValue(int(std::lround(text.outline)));
    m_outlineColor->setColor(text.outlineColor);
    m_shadow->setChecked(text.shadow);
    m_shadowColor->setColor(text.shadowColor);
    m_shadowBlur->setValue(int(std::lround(text.shadowBlur)));
    m_shadowDistance->setValue(int(std::lround(text.shadowDistance)));
    m_glow->setChecked(text.glow);
    m_glowColor->setColor(text.glowColor);
    m_glowSize->setValue(int(std::lround(text.glowSize)));
    m_background->setChecked(text.background);
    m_backgroundColor->setColor(text.backgroundColor);
    m_animIn->setCurrentIndex(std::max(0, m_animIn->findData(int(text.animationIn))));
    m_animOut->setCurrentIndex(std::max(0, m_animOut->findData(int(text.animationOut))));
    m_loop->setCurrentIndex(std::max(0, m_loop->findData(int(text.loop))));
    m_animDuration->setValue(text.animationDuration);
    m_start->setValue(text.start);
    m_duration->setValue(text.duration);
    updateEnabled();
}

void TextPanel::focusEditor()
{
    m_edit->setFocus();
    m_edit->selectAll();
}

void TextPanel::edited(const QString &key)
{
    emit textEdited(m_text, key);
}

// ---------------------------------------------------------------------------
// EffectsPanel
// ---------------------------------------------------------------------------

EffectsPanel::EffectsPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    v->addWidget(section(tr("EFFETS APPLIQUÉS")));
    m_empty = ui::label(tr("Aucun effet. Choisissez-en un ci-dessous : il s'applique au clip entier, "
                           "avec aperçu en direct."),
                        "Muted");
    m_empty->setWordWrap(true);
    v->addWidget(m_empty);
    m_listBox = new QWidget;
    m_list = new QVBoxLayout(m_listBox);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(2);
    v->addWidget(m_listBox);
    auto *actions = new QHBoxLayout;
    m_applyAll = ui::button(tr("À tous les clips"), QStringLiteral("copy"));
    m_applyAll->setToolTip(tr("Copier ces effets sur tous les clips de la timeline"));
    m_clear = ui::button(tr("Tout retirer"), QStringLiteral("x"));
    actions->addWidget(m_applyAll);
    actions->addWidget(m_clear);
    actions->addStretch();
    v->addLayout(actions);
    connect(m_applyAll, &QPushButton::clicked, this, &EffectsPanel::applyToAllRequested);
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_effects.clear();
        rebuildList();
        emitEdit(QStringLiteral("clear"));
    });

    v->addWidget(section(tr("AJOUTER UN EFFET")));
    auto *hint = ui::label(tr("Survolez une vignette pour voir l'effet animé ; cliquez pour l'ajouter ou le retirer."),
                           "Muted");
    hint->setWordWrap(true);
    v->addWidget(hint);
    m_gallery = new EffectGallery;
    v->addWidget(m_gallery);
    connect(m_gallery, &TileGallery::picked, this, [this](const QString &id) {
        for (int i = 0; i < m_effects.size(); ++i) {
            if (m_effects.at(i).id == id) {
                m_effects.removeAt(i);
                rebuildList();
                emitEdit(QStringLiteral("remove"));
                return;
            }
        }
        const EffectKind *k = effectKind(id);
        m_effects.append({id, k ? k->defaultAmount : 50});
        rebuildList();
        emitEdit(QStringLiteral("add"));
    });
    v->addStretch();
}

void EffectsPanel::setClip(const VideoClip &clip)
{
    const bool same = clip.id == m_clipId && clip.effects == m_effects;
    m_clipId = clip.id;
    m_effects = clip.effects;
    if (!same)
        rebuildList();
}

void EffectsPanel::setSourceImage(const QImage &image)
{
    m_gallery->setSource(image);
}

void EffectsPanel::rebuildList()
{
    while (QLayoutItem *item = m_list->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    QStringList ids;
    for (int i = 0; i < m_effects.size(); ++i) {
        const ClipEffect &e = m_effects.at(i);
        ids << e.id;
        const EffectKind *k = effectKind(e.id);
        auto *rowW = new QWidget;
        auto *h = new QHBoxLayout(rowW);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(2);
        if (k && k->hasAmount) {
            auto *slider = new SliderRow(k->label, 0, 100, int(k->defaultAmount));
            slider->setValue(int(std::lround(e.amount)));
            slider->setToolTips(k->description);
            h->addWidget(slider, 1);
            connect(slider, &SliderRow::valueChanged, this, [this, i](int value) {
                if (i < m_effects.size()) {
                    m_effects[i].amount = value;
                    emitEdit(QStringLiteral("amount%1").arg(i));
                }
            });
        } else {
            auto *l = ui::label(k ? k->label : e.id);
            l->setToolTip(k ? k->description : QString());
            h->addWidget(l, 1);
        }
        if (i == 0) {
            h->addSpacing(34); // aligne les curseurs avec ceux des lignes suivantes
        } else {
            auto *up = ui::iconButton(QStringLiteral("arrow-right"), tr("Appliquer plus tôt"));
            up->setIcon(QIcon(icons::pixmap(QStringLiteral("arrow-right"), theme::text, 16)
                                  .transformed(QTransform().rotate(-90))));
            h->addWidget(up, 0, Qt::AlignBottom);
            connect(up, &QPushButton::clicked, this, [this, i] {
                if (i > 0 && i < m_effects.size()) {
                    m_effects.swapItemsAt(i, i - 1);
                    QMetaObject::invokeMethod(this, [this] { rebuildList(); }, Qt::QueuedConnection);
                    emitEdit(QStringLiteral("order"));
                }
            });
        }
        auto *remove = ui::iconButton(QStringLiteral("x"), tr("Retirer l'effet"));
        h->addWidget(remove, 0, Qt::AlignBottom);
        connect(remove, &QPushButton::clicked, this, [this, i] {
            if (i < m_effects.size()) {
                m_effects.removeAt(i);
                QMetaObject::invokeMethod(this, [this] { rebuildList(); }, Qt::QueuedConnection);
                emitEdit(QStringLiteral("remove"));
            }
        });
        m_list->addWidget(rowW);
    }
    m_empty->setVisible(m_effects.isEmpty());
    m_applyAll->setEnabled(!m_effects.isEmpty());
    m_clear->setEnabled(!m_effects.isEmpty());
    m_gallery->setSelected(ids);
}

void EffectsPanel::emitEdit(const QString &key)
{
    QStringList ids;
    for (const ClipEffect &e : m_effects)
        ids << e.id;
    m_gallery->setSelected(ids);
    emit effectsEdited(m_effects, key);
}

// ---------------------------------------------------------------------------
// AudioPanel
// ---------------------------------------------------------------------------

AudioPanel::AudioPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    m_title = ui::label(QString(), "SectionTitle");
    m_title->setWordWrap(true);
    m_info = ui::label(QString(), "Muted");
    m_info->setWordWrap(true);
    v->addWidget(m_title);
    v->addWidget(m_info);
    auto *actions = new QHBoxLayout;
    auto *split = ui::button(tr("Diviser"), QStringLiteral("scissors"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer (Suppr)"));
    actions->addWidget(split);
    actions->addStretch();
    actions->addWidget(del);
    v->addLayout(actions);
    connect(split, &QPushButton::clicked, this, &AudioPanel::splitRequested);
    connect(del, &QPushButton::clicked, this, &AudioPanel::deleteRequested);

    v->addWidget(section(tr("SON")));
    m_volume = new SliderRow(tr("Volume"), 0, 200, 100, QStringLiteral(" %"));
    v->addWidget(m_volume);
    m_fadeIn = seconds(0, 30, 0.25);
    m_fadeOut = seconds(0, 30, 0.25);
    v->addWidget(row(tr("Fondu d'entrée"), m_fadeIn));
    v->addWidget(row(tr("Fondu de sortie"), m_fadeOut));
    connect(m_volume, &SliderRow::valueChanged, this, [this](int value) {
        m_audio.volume = value / 100.0;
        edited(QStringLiteral("volume"));
    });
    connect(m_fadeIn, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_audio.fadeIn = d;
        edited(QStringLiteral("fadeIn"));
    });
    connect(m_fadeOut, &QDoubleSpinBox::valueChanged, this, [this](double d) {
        m_audio.fadeOut = d;
        edited(QStringLiteral("fadeOut"));
    });
    auto *hint = ui::label(tr("Glissez le clip sur la piste pour le déplacer, tirez ses bords pour le raccourcir. "
                              "Le son est coupé à la fin de la vidéo."),
                           "Muted");
    hint->setWordWrap(true);
    v->addSpacing(8);
    v->addWidget(hint);
    v->addStretch();
}

void AudioPanel::setAudio(const AudioClip &audio)
{
    m_audio = audio;
    m_title->setText(QFileInfo(audio.path).fileName());
    m_info->setText(tr("De %1 à %2 sur la timeline · extrait %3 → %4")
                        .arg(fmt::duration(audio.start), fmt::duration(audio.end()), fmt::duration(audio.in),
                             fmt::duration(audio.out)));
    const QSignalBlocker b1(m_fadeIn), b2(m_fadeOut);
    m_volume->setValue(int(std::lround(audio.volume * 100)));
    m_fadeIn->setMaximum(audio.length() / 2);
    m_fadeOut->setMaximum(audio.length() / 2);
    m_fadeIn->setValue(audio.fadeIn);
    m_fadeOut->setValue(audio.fadeOut);
}

void AudioPanel::edited(const QString &key)
{
    emit audioEdited(m_audio, key);
}

// ---------------------------------------------------------------------------
// TransitionPanel
// ---------------------------------------------------------------------------

TransitionPanel::TransitionPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    v->addWidget(ui::label(tr("Transition"), "SectionTitle"));
    auto *intro = ui::label(tr("Effet de passage entre deux clips. Les deux clips se chevauchent pendant la "
                               "transition, la vidéo raccourcit d'autant. Survolez une vignette pour la voir."),
                            "Muted");
    intro->setWordWrap(true);
    v->addWidget(intro);
    m_current = ui::label(QString());
    m_current->setWordWrap(true);
    v->addWidget(m_current);
    m_duration = seconds(0.1, 5, 0.1);
    v->addWidget(row(tr("Durée"), m_duration));
    m_note = ui::label(QString(), "Muted");
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    auto *all = ui::button(tr("Appliquer à toutes les coupes"), QStringLiteral("blend"));
    v->addWidget(all);
    m_gallery = new TransitionGallery;
    v->addWidget(m_gallery);
    v->addStretch();
    connect(m_gallery, &TileGallery::picked, this, [this](const QString &id) {
        m_type = id;
        m_gallery->setSelected({id});
        emitEdit();
    });
    connect(m_duration, &QDoubleSpinBox::valueChanged, this, &TransitionPanel::emitEdit);
    connect(all, &QPushButton::clicked, this, [this] { emit transitionToAllRequested(m_type, m_duration->value()); });
}

void TransitionPanel::emitEdit()
{
    m_duration->setEnabled(!m_type.isEmpty());
    m_current->setText(tr("Transition choisie : <b>%1</b>").arg(transitionLabel(m_type).toHtmlEscaped()));
    emit transitionEdited(m_type, m_duration->value());
}

void TransitionPanel::setClip(const VideoClip &clip, double effective)
{
    const QSignalBlocker b2(m_duration);
    m_type = clip.transition;
    m_gallery->setSelected({clip.transition});
    m_current->setText(tr("Transition choisie : <b>%1</b>").arg(transitionLabel(m_type).toHtmlEscaped()));
    m_duration->setValue(clip.transitionDuration);
    m_duration->setEnabled(!clip.transition.isEmpty());
    if (!clip.transition.isEmpty() && effective + 1e-3 < clip.transitionDuration)
        m_note->setText(tr("Limitée à %1 s : un clip voisin est trop court.").arg(QLocale().toString(effective, 'f', 2)));
    else
        m_note->clear();
}

// ---------------------------------------------------------------------------
// ProjectPanel
// ---------------------------------------------------------------------------

ProjectPanel::ProjectPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    v->addWidget(ui::label(tr("Projet"), "SectionTitle"));
    m_summary = ui::label(QString(), "Muted");
    m_summary->setWordWrap(true);
    v->addWidget(m_summary);

    v->addWidget(section(tr("FORMAT")));
    m_aspect = new QComboBox;
    for (const AspectRatio &a : aspectRatios())
        m_aspect->addItem(a.label, a.id);
    v->addWidget(m_aspect);
    m_fps = new QComboBox;
    for (const double f : {24.0, 25.0, 30.0, 50.0, 60.0})
        m_fps->addItem(QStringLiteral("%1 i/s").arg(fmt::rate(f)), f);
    v->addWidget(row(tr("Cadence"), m_fps));

    v->addWidget(section(tr("APERÇU")));
    m_quality = new QComboBox;
    m_quality->addItem(tr("Fluide (360p)"), 360);
    m_quality->addItem(tr("Équilibré (540p)"), 540);
    m_quality->addItem(tr("Net (720p)"), 720);
    v->addWidget(row(tr("Qualité de l'aperçu"), m_quality));

    v->addWidget(section(tr("RACCOURCIS")));
    auto *keys = ui::label(tr("Espace : lecture / pause\n"
                              "S : diviser à la tête de lecture\n"
                              "Suppr : supprimer la sélection\n"
                              "Ctrl+D : dupliquer\n"
                              "← / → : image précédente / suivante\n"
                              "Début / Fin : aller au début / à la fin\n"
                              "Ctrl+Z / Ctrl+Y : annuler / rétablir\n"
                              "Ctrl+molette : zoom de la timeline"),
                           "Muted");
    v->addWidget(keys);
    v->addStretch();

    connect(m_aspect, &QComboBox::currentIndexChanged, this,
            [this] { emit aspectChanged(m_aspect->currentData().toString()); });
    connect(m_fps, &QComboBox::currentIndexChanged, this, [this] { emit fpsChanged(m_fps->currentData().toDouble()); });
    connect(m_quality, &QComboBox::currentIndexChanged, this,
            [this] { emit previewQualityChanged(m_quality->currentData().toInt()); });
}

void ProjectPanel::setProject(const EditProject &project, int previewQuality)
{
    const QSignalBlocker b1(m_aspect), b2(m_fps), b3(m_quality);
    m_aspect->setCurrentIndex(std::max(0, m_aspect->findData(project.aspect)));
    int fi = m_fps->findData(project.fps);
    if (fi < 0) {
        m_fps->addItem(QStringLiteral("%1 i/s").arg(fmt::rate(project.fps)), project.fps);
        fi = m_fps->count() - 1;
    }
    m_fps->setCurrentIndex(fi);
    m_quality->setCurrentIndex(std::max(0, m_quality->findData(previewQuality)));
    m_summary->setText(tr("%n clip(s), ", nullptr, int(project.video.size()))
                       + tr("%n texte(s), ", nullptr, int(project.texts.size()))
                       + tr("%n son(s) · durée %1", nullptr, int(project.audio.size())).arg(fmt::duration(project.videoDuration())));
}

} // namespace mt::editor
