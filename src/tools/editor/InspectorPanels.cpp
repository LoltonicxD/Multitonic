#include "tools/editor/InspectorPanels.h"

#include "core/Format.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/editor/ColorWidgets.h"
#include "tools/editor/MediaPool.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QToolButton>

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
    for (const TransitionKind &k : transitionKinds())
        m_transition->addItem(k.label, k.id);
    tv->addWidget(m_transition);
    m_transitionDuration = seconds(0.1, 3, 0.1);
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

    v->addWidget(section(tr("STYLE")));
    m_font = new QFontComboBox;
    v->addWidget(m_font);
    connect(m_font, &QFontComboBox::currentFontChanged, this, [this](const QFont &f) {
        m_text.font = f.family();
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
    m_color = new ColorButton(true);
    m_color->setToolTip(tr("Couleur du texte"));
    styleRow->addWidget(m_bold);
    styleRow->addWidget(m_italic);
    styleRow->addStretch();
    styleRow->addWidget(ui::label(tr("Couleur"), "Muted"));
    styleRow->addWidget(m_color);
    v->addLayout(styleRow);
    connect(m_bold, &QToolButton::toggled, this, [this](bool on) {
        m_text.bold = on;
        edited(QStringLiteral("bold"));
    });
    connect(m_italic, &QToolButton::toggled, this, [this](bool on) {
        m_text.italic = on;
        edited(QStringLiteral("italic"));
    });
    connect(m_color, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_text.color = c;
        edited(QStringLiteral("color"));
    });

    m_size = new SliderRow(tr("Taille"), 2, 30, 8, QStringLiteral(" %"));
    m_size->setToolTips(tr("Hauteur des lettres, en % du petit côté de l'image"));
    v->addWidget(m_size);
    connect(m_size, &SliderRow::valueChanged, this, [this](int value) {
        m_text.size = value;
        edited(QStringLiteral("size"));
    });

    m_outline = new SliderRow(tr("Contour"), 0, 20, 0);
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

    m_shadow = new QCheckBox(tr("Ombre portée"));
    v->addWidget(m_shadow);
    connect(m_shadow, &QCheckBox::toggled, this, [this](bool on) {
        m_text.shadow = on;
        edited(QStringLiteral("shadow"));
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

    v->addWidget(section(tr("POSITION ET ANIMATION")));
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

    m_animation = new QComboBox;
    m_animation->addItem(tr("Aucune"), int(TextAnimation::None));
    m_animation->addItem(tr("Fondu"), int(TextAnimation::Fade));
    m_animation->addItem(tr("Apparition (pop)"), int(TextAnimation::Pop));
    m_animation->addItem(tr("Glissement vers le haut"), int(TextAnimation::Slide));
    v->addWidget(row(tr("Animation"), m_animation));
    connect(m_animation, &QComboBox::currentIndexChanged, this, [this] {
        m_text.animation = TextAnimation(m_animation->currentData().toInt());
        edited(QStringLiteral("animation"));
    });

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

void TextPanel::setText(const TextClip &text)
{
    const bool sameClip = text.id == m_text.id;
    m_text = text;
    const QSignalBlocker b1(m_edit), b2(m_font), b3(m_bold), b4(m_italic), b5(m_shadow), b6(m_background),
        b7(m_animation), b8(m_start), b9(m_duration);
    if (!sameClip || m_edit->toPlainText() != text.text)
        m_edit->setPlainText(text.text);
    m_font->setCurrentFont(text.font.isEmpty() ? QFont() : QFont(text.font));
    m_bold->setChecked(text.bold);
    m_italic->setChecked(text.italic);
    m_color->setColor(text.color);
    m_size->setValue(int(std::lround(text.size)));
    m_outline->setValue(int(std::lround(text.outline)));
    m_outlineColor->setColor(text.outlineColor);
    m_shadow->setChecked(text.shadow);
    m_background->setChecked(text.background);
    m_backgroundColor->setColor(text.backgroundColor);
    m_animation->setCurrentIndex(std::max(0, m_animation->findData(int(text.animation))));
    m_start->setValue(text.start);
    m_duration->setValue(text.duration);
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
                               "transition, la vidéo raccourcit d'autant."),
                            "Muted");
    intro->setWordWrap(true);
    v->addWidget(intro);
    m_type = new QComboBox;
    for (const TransitionKind &k : transitionKinds())
        m_type->addItem(k.label, k.id);
    v->addWidget(m_type);
    m_duration = seconds(0.1, 3, 0.1);
    v->addWidget(row(tr("Durée"), m_duration));
    m_note = ui::label(QString(), "Muted");
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    auto *all = ui::button(tr("Appliquer à toutes les coupes"), QStringLiteral("blend"));
    v->addWidget(all);
    v->addStretch();
    auto emitEdit = [this] {
        m_duration->setEnabled(!m_type->currentData().toString().isEmpty());
        emit transitionEdited(m_type->currentData().toString(), m_duration->value());
    };
    connect(m_type, &QComboBox::currentIndexChanged, this, emitEdit);
    connect(m_duration, &QDoubleSpinBox::valueChanged, this, emitEdit);
    connect(all, &QPushButton::clicked, this,
            [this] { emit transitionToAllRequested(m_type->currentData().toString(), m_duration->value()); });
}

void TransitionPanel::setClip(const VideoClip &clip, double effective)
{
    const QSignalBlocker b1(m_type), b2(m_duration);
    m_type->setCurrentIndex(std::max(0, m_type->findData(clip.transition)));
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
