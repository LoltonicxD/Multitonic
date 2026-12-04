#include "tools/editor/SubtitlePanel.h"

#include "core/Format.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/editor/ColorWidgets.h"
#include "tools/editor/InspectorPanels.h"
#include "tools/editor/Subtitles.h"
#include "tools/editor/VisualGalleries.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace mt::editor {

namespace {

QLabel *section(const QString &text)
{
    auto *l = ui::label(text, "SidebarSection");
    l->setContentsMargins(0, 10, 0, 2);
    return l;
}

QWidget *row(const QString &label, QWidget *field)
{
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 2, 0, 2);
    h->addWidget(ui::label(label, "Muted"), 1);
    h->addWidget(field);
    return w;
}

QDoubleSpinBox *seconds()
{
    auto *s = new QDoubleSpinBox;
    s->setRange(0, 36000);
    s->setDecimals(2);
    s->setSingleStep(0.1);
    s->setSuffix(QStringLiteral(" s"));
    s->setKeyboardTracking(false);
    return s;
}

} // namespace

// ---------------------------------------------------------------------------
// SubtitlePanel
// ---------------------------------------------------------------------------

SubtitlePanel::SubtitlePanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);

    auto *head = new QHBoxLayout;
    head->addWidget(ui::label(tr("Sous-titre"), "SectionTitle"), 1);
    m_prev = ui::iconButton(QStringLiteral("skip-back"), tr("Sous-titre précédent"));
    m_next = ui::iconButton(QStringLiteral("skip-forward"), tr("Sous-titre suivant"));
    auto *split = ui::iconButton(QStringLiteral("scissors"), tr("Couper à la tête de lecture (S)"));
    auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer ce sous-titre (Suppr)"));
    head->addWidget(m_prev);
    head->addWidget(m_next);
    head->addWidget(split);
    head->addWidget(del);
    v->addLayout(head);
    m_counter = ui::label(QString(), "Muted");
    v->addWidget(m_counter);
    connect(m_prev, &QPushButton::clicked, this, [this] { emit navigateRequested(m_prevId); });
    connect(m_next, &QPushButton::clicked, this, [this] { emit navigateRequested(m_nextId); });
    connect(split, &QPushButton::clicked, this, &SubtitlePanel::splitRequested);
    connect(del, &QPushButton::clicked, this, &SubtitlePanel::deleteRequested);

    m_edit = new QPlainTextEdit;
    m_edit->setPlaceholderText(tr("Texte du sous-titre…"));
    m_edit->setFixedHeight(64);
    v->addWidget(m_edit);
    connect(m_edit, &QPlainTextEdit::textChanged, this, [this] {
        m_cue.text = m_edit->toPlainText();
        editCue(QStringLiteral("text"));
    });
    m_start = seconds();
    m_end = seconds();
    v->addWidget(row(tr("Début"), m_start));
    v->addWidget(row(tr("Fin"), m_end));
    connect(m_start, &QDoubleSpinBox::valueChanged, this, [this](double t) {
        const double end = m_cue.end();
        m_cue.start = std::min(t, end - EditProject::kMinClip);
        m_cue.duration = end - m_cue.start;
        editCue(QStringLiteral("start"));
    });
    connect(m_end, &QDoubleSpinBox::valueChanged, this, [this](double t) {
        m_cue.duration = std::max(EditProject::kMinClip, t - m_cue.start);
        editCue(QStringLiteral("end"));
    });

    v->addWidget(section(tr("APPARENCE (TOUS LES SOUS-TITRES)")));
    auto *grid = new QGridLayout;
    grid->setSpacing(4);
    int n = 0;
    for (const subtitles::Style &s : subtitles::styles()) {
        auto *b = new QToolButton;
        b->setText(s.name);
        b->setCursor(Qt::PointingHandCursor);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setMinimumHeight(28);
        grid->addWidget(b, n / 2, n % 2);
        ++n;
        connect(b, &QToolButton::clicked, this, [this, look = s.look] {
            m_style = look;
            editStyle(QStringLiteral("preset"));
        });
    }
    v->addLayout(grid);

    m_font = new FontPicker;
    v->addWidget(row(tr("Police"), m_font));
    connect(m_font, &FontPicker::familyPicked, this, [this](const QString &family) {
        m_style.font = family;
        editStyle(QStringLiteral("font"));
    });
    m_size = new QDoubleSpinBox;
    m_size->setRange(2, 20);
    m_size->setDecimals(1);
    m_size->setSingleStep(0.5);
    m_size->setSuffix(QStringLiteral(" %"));
    m_size->setToolTip(tr("Hauteur des lettres, en % de la hauteur de l'image"));
    v->addWidget(row(tr("Taille"), m_size));
    connect(m_size, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        m_style.size = s;
        editStyle(QStringLiteral("size"));
    });

    auto *colors = new QHBoxLayout;
    m_color = new ColorButton;
    m_color->setToolTip(tr("Couleur du texte"));
    m_bold = new QCheckBox(tr("Gras"));
    m_shadow = new QCheckBox(tr("Ombre"));
    colors->addWidget(ui::label(tr("Couleur"), "Muted"));
    colors->addWidget(m_color);
    colors->addStretch();
    colors->addWidget(m_bold);
    colors->addWidget(m_shadow);
    v->addLayout(colors);
    connect(m_color, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_style.color = c;
        m_style.gradient = false;
        editStyle(QStringLiteral("color"));
    });
    connect(m_bold, &QCheckBox::toggled, this, [this](bool on) {
        m_style.bold = on;
        editStyle(QStringLiteral("bold"));
    });
    connect(m_shadow, &QCheckBox::toggled, this, [this](bool on) {
        m_style.shadow = on;
        editStyle(QStringLiteral("shadow"));
    });

    auto *outlineRow = new QHBoxLayout;
    m_outline = new SliderRow(tr("Contour"), 0, 30, 0);
    m_outlineColor = new ColorButton;
    outlineRow->addWidget(m_outline, 1);
    outlineRow->addWidget(m_outlineColor);
    v->addLayout(outlineRow);
    connect(m_outline, &SliderRow::valueChanged, this, [this](int value) {
        m_style.outline = value;
        editStyle(QStringLiteral("outline"));
    });
    connect(m_outlineColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_style.outlineColor = c;
        editStyle(QStringLiteral("outlineColor"));
    });

    auto *bgRow = new QHBoxLayout;
    m_background = new QCheckBox(tr("Fond derrière le texte"));
    m_backgroundColor = new ColorButton(true);
    bgRow->addWidget(m_background, 1);
    bgRow->addWidget(m_backgroundColor);
    v->addLayout(bgRow);
    connect(m_background, &QCheckBox::toggled, this, [this](bool on) {
        m_style.background = on;
        editStyle(QStringLiteral("background"));
    });
    connect(m_backgroundColor, &ColorButton::colorPicked, this, [this](const QColor &c) {
        m_style.backgroundColor = c;
        m_style.background = true;
        editStyle(QStringLiteral("backgroundColor"));
    });

    m_position = new SliderRow(tr("Hauteur"), 5, 95, 86, QStringLiteral(" %"));
    m_position->setToolTips(tr("Position verticale des sous-titres (0 % = en haut, 100 % = en bas)"));
    v->addWidget(m_position);
    connect(m_position, &SliderRow::valueChanged, this, [this](int value) {
        m_style.position = QPointF(0.5, value / 100.0);
        editStyle(QStringLiteral("position"));
    });

    m_animation = new QComboBox;
    for (const TextAnimationKind &k : textAnimations()) {
        if (k.id == TextAnimation::Typewriter || k.id == TextAnimation::Letters)
            continue; // trop lents pour des répliques courtes
        m_animation->addItem(k.label, int(k.id));
    }
    v->addWidget(row(tr("Apparition"), m_animation));
    connect(m_animation, &QComboBox::currentIndexChanged, this, [this] {
        m_style.animationIn = TextAnimation(m_animation->currentData().toInt());
        m_style.animationOut = TextAnimation::None;
        m_style.animationDuration = 0.15;
        editStyle(QStringLiteral("animation"));
    });

    v->addWidget(section(tr("TOUS LES SOUS-TITRES")));
    auto *gen = ui::button(tr("Générer à nouveau…"), QStringLiteral("captions"));
    auto *imp = ui::button(tr("Importer .srt"), QStringLiteral("upload"));
    auto *exp = ui::button(tr("Exporter .srt"), QStringLiteral("download"));
    auto *clear = ui::button(tr("Tout supprimer"), QStringLiteral("trash"));
    auto *g2 = new QGridLayout;
    g2->setSpacing(4);
    g2->addWidget(gen, 0, 0);
    g2->addWidget(clear, 0, 1);
    g2->addWidget(imp, 1, 0);
    g2->addWidget(exp, 1, 1);
    v->addLayout(g2);
    connect(gen, &QPushButton::clicked, this, &SubtitlePanel::generateRequested);
    connect(imp, &QPushButton::clicked, this, &SubtitlePanel::importRequested);
    connect(exp, &QPushButton::clicked, this, &SubtitlePanel::exportRequested);
    connect(clear, &QPushButton::clicked, this, &SubtitlePanel::clearRequested);

    auto *note = ui::label(tr("Les sous-titres sont incrustés dans la vidéo exportée. Exportez aussi le fichier .srt "
                              "pour YouTube ou un lecteur vidéo."),
                           "Muted");
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch();
}

void SubtitlePanel::setProject(const EditProject &project, const QString &cueId)
{
    const int i = project.indexOfSubtitle(cueId);
    if (i < 0)
        return;
    const bool sameCue = m_cue.id == cueId;
    m_cue = project.subtitles.at(i);
    m_style = project.subtitleStyle;
    m_prevId = i > 0 ? project.subtitles.at(i - 1).id : QString();
    m_nextId = i + 1 < project.subtitles.size() ? project.subtitles.at(i + 1).id : QString();
    m_prev->setEnabled(!m_prevId.isEmpty());
    m_next->setEnabled(!m_nextId.isEmpty());
    m_counter->setText(tr("%1 sur %2 · %3 → %4")
                           .arg(i + 1)
                           .arg(project.subtitles.size())
                           .arg(subtitles::srtTime(m_cue.start).left(11), subtitles::srtTime(m_cue.end()).left(11)));

    const QSignalBlocker b1(m_edit), b2(m_start), b3(m_end), b4(m_size), b5(m_bold), b6(m_shadow), b7(m_background),
        b8(m_animation), b9(m_font);
    if (!sameCue || m_edit->toPlainText() != m_cue.text) {
        // Ne pas déplacer le curseur pendant la frappe.
        if (!(sameCue && m_edit->hasFocus()))
            m_edit->setPlainText(m_cue.text);
    }
    m_start->setValue(m_cue.start);
    m_end->setValue(m_cue.end());
    m_font->setFamily(m_style.font);
    m_size->setValue(m_style.size);
    m_color->setColor(m_style.color);
    m_bold->setChecked(m_style.bold);
    m_shadow->setChecked(m_style.shadow);
    m_outline->setValue(int(std::lround(m_style.outline)));
    m_outlineColor->setColor(m_style.outlineColor);
    m_background->setChecked(m_style.background);
    m_backgroundColor->setColor(m_style.backgroundColor);
    m_position->setValue(int(std::lround(m_style.position.y() * 100)));
    m_animation->setCurrentIndex(std::max(0, m_animation->findData(int(m_style.animationIn))));
}

void SubtitlePanel::focusEditor()
{
    m_edit->setFocus();
    m_edit->selectAll();
}

void SubtitlePanel::editCue(const QString &key)
{
    emit cueEdited(m_cue, key);
}

void SubtitlePanel::editStyle(const QString &key)
{
    emit styleEdited(m_style, key);
}

// ---------------------------------------------------------------------------
// SubtitleDialog
// ---------------------------------------------------------------------------

SubtitleDialog::SubtitleDialog(const EditProject &project, QWidget *parent)
    : QDialog(parent), m_project(project), m_recognizer(new SpeechRecognizer(this)),
      m_downloader(new ModelDownloader(this))
{
    setWindowTitle(tr("Sous-titres automatiques"));
    setMinimumWidth(500);
    QSettings settings;
    auto *v = new QVBoxLayout(this);
    v->setSpacing(6);
    auto *intro = ui::label(tr("Multitonic écoute le son de tout le montage et écrit les sous-titres, sans connexion "
                               "Internet (reconnaissance vocale Whisper sur votre ordinateur). Vous pourrez ensuite "
                               "corriger chaque réplique sur la timeline."),
                            "Muted");
    intro->setWordWrap(true);
    v->addWidget(intro);

    m_language = new QComboBox;
    for (const subtitles::Language &l : subtitles::languages())
        m_language->addItem(l.label, l.code);
    m_language->setCurrentIndex(std::max(0, m_language->findData(settings.value("subtitles/language", "fr").toString())));
    v->addWidget(row(tr("Langue parlée"), m_language));

    m_model = new QComboBox;
    for (const subtitles::Model &m : subtitles::models())
        m_model->addItem(tr("%1 (%2 Mo)").arg(m.label).arg(m.sizeMb), m.id);
    m_model->setCurrentIndex(std::max(0, m_model->findData(settings.value("subtitles/model", "small").toString())));
    v->addWidget(row(tr("Modèle"), m_model));
    m_modelState = ui::label(QString(), "Muted");
    m_modelState->setWordWrap(true);
    v->addWidget(m_modelState);
    auto *modelActions = new QHBoxLayout;
    m_download = ui::button(tr("Télécharger le modèle"), QStringLiteral("download"));
    m_browse = ui::button(tr("Utiliser un fichier…"), QStringLiteral("folder"));
    m_browse->setToolTip(tr("Choisir un modèle Whisper au format ggml (.bin) déjà présent sur l'ordinateur"));
    modelActions->addWidget(m_download);
    modelActions->addWidget(m_browse);
    modelActions->addStretch();
    v->addLayout(modelActions);

    m_maxChars = new QSpinBox;
    m_maxChars->setRange(10, 84);
    m_maxChars->setSuffix(tr(" caractères"));
    m_maxChars->setValue(settings.value("subtitles/maxChars", 42).toInt());
    m_maxChars->setToolTip(tr("16 – 24 : répliques courtes façon réseaux sociaux · 42 : sous-titres classiques"));
    v->addWidget(row(tr("Longueur max. d'une réplique"), m_maxChars));
    auto *lengths = new QHBoxLayout;
    lengths->addStretch();
    for (const auto &[label, chars] : {std::pair{tr("Mots courts"), 18}, std::pair{tr("Classique"), 42}}) {
        auto *b = new QToolButton;
        b->setText(label);
        b->setCursor(Qt::PointingHandCursor);
        lengths->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, chars = chars] { m_maxChars->setValue(chars); });
    }
    v->addLayout(lengths);

    m_translate = new QCheckBox(tr("Traduire en anglais"));
    m_translate->setToolTip(tr("Sous-titres en anglais, quelle que soit la langue parlée"));
    v->addWidget(m_translate);
    m_replace = new QCheckBox(tr("Remplacer les %n sous-titres existants", nullptr, int(project.subtitles.size())));
    m_replace->setChecked(true);
    m_replace->setVisible(!project.subtitles.isEmpty());
    v->addWidget(m_replace);

    m_stage = ui::label(QString(), "Muted");
    v->addWidget(m_stage);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    v->addWidget(m_progress);

    auto *buttons = new QHBoxLayout;
    auto *close = ui::button(tr("Fermer"));
    m_cancel = ui::button(tr("Annuler"));
    m_generate = ui::button(tr("Générer les sous-titres"), QStringLiteral("captions"), true);
    buttons->addWidget(close);
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_generate);
    v->addLayout(buttons);
    m_cancel->setVisible(false);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_model, &QComboBox::currentIndexChanged, this, [this] {
        m_customModel.clear();
        refreshModel();
    });
    connect(m_download, &QPushButton::clicked, this, &SubtitleDialog::startDownload);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Modèle Whisper"), QDir::homePath(),
                                                       tr("Modèles ggml (*.bin);;Tous les fichiers (*)"));
        if (!f.isEmpty()) {
            m_customModel = f;
            refreshModel();
        }
    });
    connect(m_generate, &QPushButton::clicked, this, &SubtitleDialog::generate);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_downloader->cancel();
        m_recognizer->cancel();
    });

    connect(m_downloader, &ModelDownloader::progress, this, [this](qint64 received, qint64 total) {
        m_progress->setValue(total > 0 ? int(received * 100 / total) : 0);
        m_stage->setText(tr("Téléchargement du modèle : %1 / %2")
                             .arg(fmt::size(received), total > 0 ? fmt::size(total) : QStringLiteral("?")));
    });
    connect(m_downloader, &ModelDownloader::finished, this, [this] {
        setBusy(false);
        m_stage->setText(tr("Modèle installé."));
        refreshModel();
        if (std::exchange(m_generateAfterDownload, false))
            QTimer::singleShot(0, this, &SubtitleDialog::generate);
    });
    connect(m_downloader, &ModelDownloader::failed, this, [this](const QString &msg) {
        m_generateAfterDownload = false;
        setBusy(false);
        m_stage->setText(msg);
        refreshModel();
    });

    connect(m_recognizer, &SpeechRecognizer::progress, this, [this](int percent, const QString &stage) {
        m_progress->setValue(percent);
        m_stage->setText(stage);
    });
    connect(m_recognizer, &SpeechRecognizer::failed, this, [this](const QString &msg) {
        setBusy(false);
        m_stage->setText(msg);
    });
    connect(m_recognizer, &SpeechRecognizer::finished, this, [this](const RecognitionResult &r) {
        setBusy(false);
        subtitles::CueOptions opt;
        opt.maxChars = m_maxChars->value();
        opt.lineChars = std::max(16, std::min(36, opt.maxChars * 3 / 4));
        m_cues = subtitles::cuesFromSegments(r.segments, opt);
        if (m_cues.isEmpty()) {
            m_stage->setText(tr("Aucune parole reconnue dans le montage."));
            return;
        }
        accept();
    });

    if (!SpeechRecognizer::isAvailable()) {
        m_generate->setEnabled(false);
        m_download->setEnabled(false);
        m_stage->setText(tr("Cette version a été compilée sans reconnaissance vocale. Vous pouvez importer un "
                            "fichier .srt depuis le panneau des sous-titres."));
    }
    refreshModel();
}

SubtitleDialog::~SubtitleDialog()
{
    m_downloader->cancel();
    m_recognizer->cancel();
}

bool SubtitleDialog::replaceExisting() const
{
    return m_replace->isVisible() && m_replace->isChecked();
}

QString SubtitleDialog::selectedModelPath() const
{
    if (!m_customModel.isEmpty())
        return m_customModel;
    const subtitles::Model *m = subtitles::model(m_model->currentData().toString());
    return m && subtitles::isModelInstalled(*m) ? subtitles::modelPath(*m) : QString();
}

void SubtitleDialog::refreshModel()
{
    const subtitles::Model *m = subtitles::model(m_model->currentData().toString());
    if (!m_customModel.isEmpty()) {
        m_modelState->setText(tr("Fichier choisi : %1").arg(QFileInfo(m_customModel).fileName()));
        m_download->setVisible(false);
    } else if (m && subtitles::isModelInstalled(*m)) {
        m_modelState->setText(m->description + ' ' + tr("Installé."));
        m_download->setVisible(false);
    } else if (m) {
        m_modelState->setText(m->description + ' '
                              + tr("À télécharger une seule fois (%1 Mo), ensuite tout fonctionne hors ligne.")
                                    .arg(m->sizeMb));
        m_download->setVisible(true);
    }
    m_generate->setEnabled(!m_busy && SpeechRecognizer::isAvailable() && !m_project.video.isEmpty());
    if (m_project.video.isEmpty())
        m_stage->setText(tr("Ajoutez d'abord des clips à la timeline."));
}

void SubtitleDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_progress->setVisible(busy);
    m_cancel->setVisible(busy);
    m_download->setEnabled(!busy);
    m_browse->setEnabled(!busy);
    m_model->setEnabled(!busy);
    m_language->setEnabled(!busy);
    m_maxChars->setEnabled(!busy);
    m_generate->setEnabled(!busy && SpeechRecognizer::isAvailable());
    if (busy)
        m_progress->setValue(0);
}

void SubtitleDialog::startDownload()
{
    const subtitles::Model *m = subtitles::model(m_model->currentData().toString());
    if (!m)
        return;
    setBusy(true);
    m_stage->setText(tr("Connexion…"));
    m_downloader->start(*m);
}

void SubtitleDialog::generate()
{
    QString model = selectedModelPath();
    if (model.isEmpty()) {
        // Pas encore de modèle : on le télécharge, puis on enchaîne.
        const subtitles::Model *m = subtitles::model(m_model->currentData().toString());
        if (!m)
            return;
        m_generateAfterDownload = true;
        startDownload();
        return;
    }
    QSettings settings;
    settings.setValue("subtitles/language", m_language->currentData().toString());
    settings.setValue("subtitles/model", m_model->currentData().toString());
    settings.setValue("subtitles/maxChars", m_maxChars->value());
    RecognitionOptions o;
    o.modelPath = model;
    o.language = m_language->currentData().toString();
    o.translate = m_translate->isChecked();
    o.maxChars = m_maxChars->value();
    setBusy(true);
    m_recognizer->start(m_project, o);
}

} // namespace mt::editor
