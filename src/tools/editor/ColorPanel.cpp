#include "tools/editor/ColorPanel.h"

#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/editor/ColorLut.h"
#include "tools/editor/ColorWidgets.h"
#include "tools/editor/PreviewEngine.h"

#include <QButtonGroup>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QToolButton>
#include <algorithm>
#include <cmath>

namespace mt::editor {

ColorGrade ColorPanel::s_clipboard;
bool ColorPanel::s_hasClipboard = false;

namespace {

QLabel *section(const QString &text)
{
    auto *l = ui::label(text, "SidebarSection");
    l->setContentsMargins(0, 10, 0, 2);
    return l;
}

// Image de démonstration quand le clip n'a pas encore d'image : dégradé de couleurs et de gris.
QImage sampleImage()
{
    QImage img(96, 54, QImage::Format_RGBX8888);
    for (int y = 0; y < 54; ++y)
        for (int x = 0; x < 96; ++x) {
            const double h = x / 96.0, v = 1 - y / 70.0;
            img.setPixelColor(x, y, y < 40 ? QColor::fromHsvF(h, 0.55, v) : QColor::fromHsvF(0, 0, x / 96.0));
        }
    return img;
}

} // namespace

ColorPanel::ColorPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    auto *reset = ui::iconButton(QStringLiteral("refresh"), tr("Réinitialiser la couleur de ce clip"));
    auto *all = ui::button(tr("Appliquer à tous"), QStringLiteral("blend"));
    all->setToolTip(tr("Applique ces réglages de couleur à tous les clips de la timeline"));
    auto *copy = ui::iconButton(QStringLiteral("copy"), tr("Copier les réglages de couleur"));
    m_paste = ui::iconButton(QStringLiteral("download"), tr("Coller les réglages de couleur"));
    m_paste->setEnabled(false);
    actions->addWidget(reset);
    actions->addWidget(all);
    actions->addStretch();
    actions->addWidget(copy);
    actions->addWidget(m_paste);
    v->addLayout(actions);

    connect(reset, &QPushButton::clicked, this, [this] {
        m_grade = {};
        refreshControls();
        emitChange(QStringLiteral("reset"));
    });
    connect(all, &QPushButton::clicked, this, &ColorPanel::applyToAllRequested);
    connect(copy, &QPushButton::clicked, this, [this] {
        s_clipboard = m_grade;
        s_hasClipboard = true;
        m_paste->setEnabled(true);
    });
    connect(m_paste, &QPushButton::clicked, this, [this] {
        if (!s_hasClipboard)
            return;
        m_grade = s_clipboard;
        refreshControls();
        emitChange(QStringLiteral("paste"));
    });

    v->addWidget(section(tr("FILTRES")));
    v->addWidget(buildFilters());
    v->addWidget(section(tr("RÉGLAGES")));
    v->addWidget(buildAdjustments());
    v->addWidget(section(tr("ROUES CHROMATIQUES")));
    v->addWidget(buildWheels());
    v->addWidget(section(tr("COURBES")));
    v->addWidget(buildCurves());
    v->addWidget(section(tr("LUT")));
    v->addWidget(buildLut());
    v->addStretch();
    refreshControls();
}

QWidget *ColorPanel::buildFilters()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    auto *grid = new QGridLayout;
    grid->setSpacing(4);
    m_filterGroup = new QButtonGroup(this);
    m_filterGroup->setExclusive(true);
    auto addTile = [&](const QString &id, const QString &name, int index) {
        auto *b = new QToolButton;
        b->setObjectName(QStringLiteral("FilterTile"));
        b->setText(QString(name).replace('&', QStringLiteral("&&")));
        b->setToolTip(name);
        b->setCheckable(true);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize(QSize(64, 36));
        b->setMinimumWidth(0);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setCursor(Qt::PointingHandCursor);
        m_filterGroup->addButton(b);
        m_filterTiles.insert(id, b);
        grid->addWidget(b, index / 3, index % 3);
        connect(b, &QToolButton::clicked, this, [this, id] {
            m_grade.filter = id;
            if (m_grade.filterIntensity <= 0)
                m_grade.filterIntensity = 100;
            refreshControls();
            emitChange(QStringLiteral("filter"));
        });
    };
    int i = 0;
    addTile(QString(), tr("Aucun"), i++);
    for (const FilterPreset &f : filterPresets())
        addTile(f.id, f.name, i++);
    v->addLayout(grid);
    m_filterIntensity = new SliderRow(tr("Intensité du filtre"), 0, 100, 100, QStringLiteral(" %"));
    connect(m_filterIntensity, &SliderRow::valueChanged, this, [this](int value) {
        m_grade.filterIntensity = value;
        emitChange(QStringLiteral("filterIntensity"));
    });
    v->addWidget(m_filterIntensity);
    return w;
}

QWidget *ColorPanel::buildAdjustments()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    struct Def
    {
        QString key;
        QString label;
        int min, max;
        double ColorGrade::*field;
        QString tip;
    };
    const QVector<Def> defs{
        {"exposure", tr("Exposition"), -100, 100, &ColorGrade::exposure, tr("±2 IL, comme en photo")},
        {"brightness", tr("Luminosité"), -100, 100, &ColorGrade::brightness, tr("Éclaircit les tons moyens")},
        {"contrast", tr("Contraste"), -100, 100, &ColorGrade::contrast, {}},
        {"highlights", tr("Hautes lumières"), -100, 100, &ColorGrade::highlights, tr("Récupère ou éclaire les zones claires")},
        {"shadows", tr("Ombres"), -100, 100, &ColorGrade::shadows, tr("Débouche ou assombrit les zones sombres")},
        {"whites", tr("Blancs"), -100, 100, &ColorGrade::whites, {}},
        {"blacks", tr("Noirs"), -100, 100, &ColorGrade::blacks, {}},
        {"temperature", tr("Température"), -100, 100, &ColorGrade::temperature, tr("Froid (bleu) ↔ chaud (orange)")},
        {"tint", tr("Teinte"), -100, 100, &ColorGrade::tint, tr("Vert ↔ magenta")},
        {"saturation", tr("Saturation"), -100, 100, &ColorGrade::saturation, {}},
        {"vibrance", tr("Vibrance"), -100, 100, &ColorGrade::vibrance, tr("Sature surtout les couleurs ternes (peaux préservées)")},
        {"hue", tr("Rotation de teinte"), -180, 180, &ColorGrade::hue, {}},
        {"fade", tr("Délavé"), 0, 100, &ColorGrade::fade, tr("Noirs relevés, aspect film")},
    };
    for (const Def &d : defs) {
        auto *row = new SliderRow(d.label, d.min, d.max, 0, d.key == QLatin1String("hue") ? QStringLiteral("°") : QString());
        if (!d.tip.isEmpty())
            row->setToolTips(d.tip);
        m_sliders.insert(d.key, row);
        if (d.key == QLatin1String("temperature"))
            v->addSpacing(8);
        if (d.key == QLatin1String("fade"))
            v->addSpacing(8);
        v->addWidget(row);
        const auto field = d.field;
        const QString key = d.key;
        connect(row, &SliderRow::valueChanged, this, [this, field, key](int value) {
            m_grade.*field = value;
            emitChange(key);
        });
    }
    return w;
}

QWidget *ColorPanel::buildWheels()
{
    auto *w = new QWidget;
    auto *grid = new QGridLayout(w);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);
    m_lift = new ColorWheelWidget;
    m_gamma = new ColorWheelWidget;
    m_gain = new ColorWheelWidget;
    const QList<QPair<ColorWheelWidget *, QString>> wheels{
        {m_lift, tr("Ombres")}, {m_gamma, tr("Tons moyens")}, {m_gain, tr("Hautes lum.")}};
    for (int i = 0; i < wheels.size(); ++i) {
        grid->addWidget(wheels[i].first, 0, i);
        auto *l = ui::label(wheels[i].second, "Muted");
        l->setAlignment(Qt::AlignCenter);
        grid->addWidget(l, 1, i);
    }
    connect(m_lift, &ColorWheelWidget::wheelChanged, this, [this](const ColorWheel &c) {
        m_grade.lift = c;
        emitChange(QStringLiteral("lift"));
    });
    connect(m_gamma, &ColorWheelWidget::wheelChanged, this, [this](const ColorWheel &c) {
        m_grade.gamma = c;
        emitChange(QStringLiteral("gamma"));
    });
    connect(m_gain, &ColorWheelWidget::wheelChanged, this, [this](const ColorWheel &c) {
        m_grade.gain = c;
        emitChange(QStringLiteral("gain"));
    });
    return w;
}

QVector<QPointF> &ColorPanel::curve(int channel)
{
    switch (channel) {
    case 1: return m_grade.curveRed;
    case 2: return m_grade.curveGreen;
    case 3: return m_grade.curveBlue;
    default: return m_grade.curveMaster;
    }
}

QWidget *ColorPanel::buildCurves()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    m_channelGroup = new QButtonGroup(this);
    const QStringList names{tr("Luminance"), tr("Rouge"), tr("Vert"), tr("Bleu")};
    for (int i = 0; i < names.size(); ++i) {
        auto *b = new QToolButton;
        b->setText(names[i]);
        b->setCheckable(true);
        b->setChecked(i == 0);
        b->setCursor(Qt::PointingHandCursor);
        m_channelGroup->addButton(b, i);
        row->addWidget(b);
    }
    row->addStretch();
    auto *resetCurve = ui::iconButton(QStringLiteral("refresh"), tr("Réinitialiser cette courbe"));
    row->addWidget(resetCurve);
    v->addLayout(row);
    m_curve = new CurveEditor;
    v->addWidget(m_curve);

    connect(m_channelGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_channel = id;
        refreshControls();
    });
    connect(m_curve, &CurveEditor::pointsChanged, this, [this](const QVector<QPointF> &pts) {
        curve(m_channel) = ToneCurve::isIdentityCurve(pts) && pts.size() <= 2 ? QVector<QPointF>() : pts;
        emitChange(QStringLiteral("curve%1").arg(m_channel));
    });
    connect(resetCurve, &QPushButton::clicked, this, [this] {
        curve(m_channel).clear();
        refreshControls();
        emitChange(QStringLiteral("curveReset"));
    });
    return w;
}

QWidget *ColorPanel::buildLut()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    auto *load = ui::button(tr("Charger une LUT…"), QStringLiteral("upload"));
    load->setToolTip(tr("Fichier .cube (LUT 3D) : conversion log → Rec.709, looks de films…"));
    m_lutRemove = ui::iconButton(QStringLiteral("x"), tr("Retirer la LUT"));
    row->addWidget(load);
    row->addStretch();
    row->addWidget(m_lutRemove);
    v->addLayout(row);
    m_lutName = ui::label(QString(), "Muted");
    m_lutName->setWordWrap(true);
    v->addWidget(m_lutName);
    m_lutIntensity = new SliderRow(tr("Intensité de la LUT"), 0, 100, 100, QStringLiteral(" %"));
    v->addWidget(m_lutIntensity);

    connect(load, &QPushButton::clicked, this, [this] {
        QSettings st;
        const QString file = QFileDialog::getOpenFileName(this, tr("Charger une LUT 3D"),
                                                          st.value("editor/lutDir").toString(),
                                                          tr("LUT 3D (*.cube)"));
        if (file.isEmpty())
            return;
        st.setValue("editor/lutDir", QFileInfo(file).absolutePath());
        CubeLut lut;
        QString error;
        if (!lut.load(file, &error)) {
            QMessageBox::warning(this, tr("LUT invalide"), error);
            return;
        }
        m_grade.lutPath = file;
        m_grade.lutIntensity = 100;
        refreshControls();
        emitChange(QStringLiteral("lut"));
    });
    connect(m_lutRemove, &QPushButton::clicked, this, [this] {
        m_grade.lutPath.clear();
        refreshControls();
        emitChange(QStringLiteral("lut"));
    });
    connect(m_lutIntensity, &SliderRow::valueChanged, this, [this](int value) {
        m_grade.lutIntensity = value;
        emitChange(QStringLiteral("lutIntensity"));
    });
    return w;
}

void ColorPanel::setGrade(const ColorGrade &grade)
{
    if (grade == m_grade)
        return;
    m_grade = grade;
    refreshControls();
}

void ColorPanel::setSourceImage(const QImage &image)
{
    if (image.isNull())
        return;
    // Les vignettes ne sont recalculées que si l'image a vraiment changé.
    const QImage small = image.scaled(96, 54, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGBX8888);
    if (small == m_source)
        return;
    m_source = small;
    refreshThumbnails();
}

void ColorPanel::refreshThumbnails()
{
    const QImage base = m_source.isNull() ? sampleImage() : m_source;
    for (auto it = m_filterTiles.begin(); it != m_filterTiles.end(); ++it) {
        QImage img = base.copy();
        if (!it.key().isEmpty()) {
            ColorGrade g;
            g.filter = it.key();
            PreviewEngine::applyGrade(img, g);
        }
        QPixmap pm(QSize(64, 36));
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0, 0, 64, 36), 6, 6);
        p.setClipPath(clip);
        p.drawImage(QRectF(0, 0, 64, 36), img);
        p.end();
        it.value()->setIcon(QIcon(pm));
    }
}

void ColorPanel::refreshControls()
{
    const ColorGrade &g = m_grade;
    const QHash<QString, double> values{
        {"exposure", g.exposure},     {"brightness", g.brightness}, {"contrast", g.contrast},
        {"highlights", g.highlights}, {"shadows", g.shadows},       {"whites", g.whites},
        {"blacks", g.blacks},         {"temperature", g.temperature}, {"tint", g.tint},
        {"saturation", g.saturation}, {"vibrance", g.vibrance},     {"hue", g.hue},
        {"fade", g.fade}};
    for (auto it = values.begin(); it != values.end(); ++it)
        if (SliderRow *row = m_sliders.value(it.key()))
            row->setValue(int(std::lround(it.value())));
    if (QToolButton *tile = m_filterTiles.value(findFilter(g.filter) ? g.filter : QString()))
        tile->setChecked(true);
    m_filterIntensity->setValue(int(std::lround(g.filterIntensity)));
    m_filterIntensity->setEnabled(findFilter(g.filter) != nullptr);
    m_lift->setWheel(g.lift);
    m_gamma->setWheel(g.gamma);
    m_gain->setWheel(g.gain);
    if (QAbstractButton *b = m_channelGroup->button(m_channel))
        b->setChecked(true);
    static const QColor channelColors[] = {QColor(0xE8, 0xEA, 0xF2), QColor(0xF8, 0x71, 0x71),
                                           QColor(0x34, 0xD3, 0x99), QColor(0x60, 0xA5, 0xFA)};
    m_curve->setCurveColor(m_channel == 0 ? theme::text : channelColors[m_channel]);
    m_curve->setPoints(curve(m_channel));
    const bool hasLut = !g.lutPath.isEmpty();
    m_lutName->setText(hasLut ? QFileInfo(g.lutPath).fileName() + (QFileInfo::exists(g.lutPath) ? QString() : tr(" (introuvable)"))
                              : tr("Aucune LUT. Une LUT s'applique avant les autres réglages."));
    m_lutIntensity->setValue(int(std::lround(g.lutIntensity)));
    m_lutIntensity->setEnabled(hasLut);
    m_lutRemove->setEnabled(hasLut);
}

void ColorPanel::emitChange(const QString &key)
{
    emit gradeChanged(m_grade, key);
}

} // namespace mt::editor
