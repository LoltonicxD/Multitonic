#include "tools/photo/Widgets.h"

#include "core/Theme.h"
#include "tools/photo/Adjustments.h"
#include "tools/photo/ImageOps.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mt::photo {

// ---------------------------------------------------------------------------
// ColorButton
// ---------------------------------------------------------------------------

ColorButton::ColorButton(const QColor &color, QWidget *parent) : QToolButton(parent), m_color(color)
{
    setFixedSize(34, 24);
    setCursor(Qt::PointingHandCursor);
    setToolTip(tr("Choisir une couleur"));
    connect(this, &QToolButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_color, this, tr("Couleur"),
                                                m_alpha ? QColorDialog::ShowAlphaChannel : QColorDialog::ColorDialogOptions());
        if (c.isValid())
            setColor(c);
    });
}

void ColorButton::setColor(const QColor &c)
{
    if (c == m_color)
        return;
    m_color = c;
    update();
    emit colorChanged(c);
}

void ColorButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    QPainterPath path;
    path.addRoundedRect(r, 5, 5);
    p.setClipPath(path);
    // Damier sous les couleurs transparentes.
    for (int y = 0; y < height(); y += 6)
        for (int x = 0; x < width(); x += 6)
            p.fillRect(x, y, 6, 6, ((x + y) / 6) % 2 ? QColor(200, 200, 200) : Qt::white);
    p.fillRect(r, m_color);
    p.setClipping(false);
    p.setPen(QPen(underMouse() ? theme::accent : theme::border, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

// ---------------------------------------------------------------------------
// SliderField
// ---------------------------------------------------------------------------

SliderField::SliderField(double min, double max, double value, int decimals, const QString &suffix, QWidget *parent)
    : QWidget(parent), m_scale(std::pow(10.0, decimals))
{
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(int(std::round(min * m_scale)), int(std::round(max * m_scale)));
    m_spin = new QDoubleSpinBox;
    m_spin->setRange(min, max);
    m_spin->setDecimals(decimals);
    m_spin->setSuffix(suffix);
    m_spin->setSingleStep(decimals > 0 ? 1.0 / m_scale * (decimals > 1 ? 10 : 1) : 1);
    m_spin->setFixedWidth(suffix.size() > 2 ? 92 : 76);
    m_spin->setKeyboardTracking(false);
    m_spin->setAlignment(Qt::AlignRight);
    row->addWidget(m_slider, 1);
    row->addWidget(m_spin);
    setValue(value);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
        if (m_block)
            return;
        m_block = true;
        m_spin->setValue(v / m_scale);
        m_block = false;
        emit valueChanged(v / m_scale);
    });
    connect(m_spin, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_block)
            return;
        m_block = true;
        m_slider->setValue(int(std::round(v * m_scale)));
        m_block = false;
        emit valueChanged(v);
    });
}

double SliderField::value() const
{
    return m_spin->value();
}

void SliderField::setValue(double v)
{
    m_block = true;
    m_spin->setValue(v);
    m_slider->setValue(int(std::round(v * m_scale)));
    m_block = false;
}

void SliderField::setBipolar(bool on)
{
    m_slider->setProperty("bipolar", on);
}

// ---------------------------------------------------------------------------
// HistogramView
// ---------------------------------------------------------------------------

HistogramView::HistogramView(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(70);
}

void HistogramView::setHistogram(const std::vector<int> &h)
{
    m_hist = h;
    update();
}

void HistogramView::setChannel(int c)
{
    m_channel = std::clamp(c, 0, 3);
    update();
}

void HistogramView::setMarkers(const QVector<double> &x)
{
    m_markers = x;
    update();
}

namespace {
QColor channelColor(int c)
{
    switch (c) {
    case 1: return QColor(0xF8, 0x71, 0x71);
    case 2: return QColor(0x4A, 0xDE, 0x80);
    case 3: return QColor(0x60, 0xA5, 0xFA);
    default: return theme::text;
    }
}

void drawHistogram(QPainter &p, const QRectF &r, const std::vector<int> &hist, int channel)
{
    if (hist.size() < 1024)
        return;
    int peak = 1;
    for (int i = 1; i < 255; ++i) // on ignore les extrêmes pour l'échelle
        peak = std::max(peak, hist[channel * 256 + i]);
    QPainterPath path;
    path.moveTo(r.bottomLeft());
    for (int i = 0; i < 256; ++i) {
        const double v = std::min(1.0, std::sqrt(hist[channel * 256 + i] / double(peak)));
        path.lineTo(r.left() + i / 255.0 * r.width(), r.bottom() - v * r.height());
    }
    path.lineTo(r.bottomRight());
    path.closeSubpath();
    QColor c = channelColor(channel);
    c.setAlpha(90);
    p.fillPath(path, c);
}
} // namespace

void HistogramView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -12);
    p.fillRect(r, theme::background);
    drawHistogram(p, r, m_hist, m_channel);
    p.setPen(QPen(theme::border, 1));
    p.drawRect(r);
    // Dégradé de référence + repères.
    QLinearGradient g(r.bottomLeft(), r.bottomRight());
    g.setColorAt(0, Qt::black);
    g.setColorAt(1, m_channel == 0 ? Qt::white : channelColor(m_channel));
    p.fillRect(QRectF(r.left(), r.bottom() + 3, r.width(), 4), g);
    p.setPen(Qt::NoPen);
    for (int i = 0; i < m_markers.size(); ++i) {
        const double x = r.left() + m_markers[i] / 255.0 * r.width();
        QPolygonF tri{{x, r.bottom() + 3}, {x - 5, r.bottom() + 11}, {x + 5, r.bottom() + 11}};
        p.setBrush(i == 0 ? QColor(Qt::black) : (i == m_markers.size() - 1 ? QColor(Qt::white) : QColor(Qt::gray)));
        p.setPen(QPen(theme::textMuted, 1));
        p.drawPolygon(tri);
    }
}

// ---------------------------------------------------------------------------
// CurvesEditor
// ---------------------------------------------------------------------------

CurvesEditor::CurvesEditor(QWidget *parent) : QWidget(parent)
{
    QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    for (const char *k : {"rgb", "r", "g", "b"})
        m_curves.insert(QString::fromLatin1(k), defaultCurve());
}

void CurvesEditor::setValue(const QVariantMap &curves)
{
    m_curves = curves;
    for (const char *k : {"rgb", "r", "g", "b"})
        if (!m_curves.contains(QString::fromLatin1(k)))
            m_curves.insert(QString::fromLatin1(k), defaultCurve());
    update();
}

void CurvesEditor::setChannel(int c)
{
    m_channel = std::clamp(c, 0, 3);
    update();
}

QString CurvesEditor::channelKey() const
{
    static const char *k[] = {"rgb", "r", "g", "b"};
    return QString::fromLatin1(k[m_channel]);
}

QVector<QPointF> CurvesEditor::points() const
{
    QVector<QPointF> pts;
    for (const QVariant &v : m_curves.value(channelKey()).toList()) {
        const QVariantList xy = v.toList();
        if (xy.size() >= 2)
            pts << QPointF(xy[0].toDouble(), xy[1].toDouble());
    }
    std::sort(pts.begin(), pts.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
    return pts;
}

void CurvesEditor::setPoints(const QVector<QPointF> &pts)
{
    QVariantList l;
    for (const QPointF &p : pts)
        l << QVariant(QVariantList{std::round(p.x()), std::round(p.y())});
    m_curves.insert(channelKey(), l);
    update();
    emit changed(m_curves);
}

QRectF CurvesEditor::area() const
{
    const double s = std::min(width(), height()) - 2;
    return QRectF(1, 1, s, s);
}

QPointF CurvesEditor::toWidget(const QPointF &p) const
{
    const QRectF a = area();
    return QPointF(a.left() + p.x() / 255.0 * a.width(), a.bottom() - p.y() / 255.0 * a.height());
}

QPointF CurvesEditor::fromWidget(const QPointF &p) const
{
    const QRectF a = area();
    return QPointF(std::clamp((p.x() - a.left()) / a.width() * 255.0, 0.0, 255.0),
                   std::clamp((a.bottom() - p.y()) / a.height() * 255.0, 0.0, 255.0));
}

void CurvesEditor::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF a = area();
    p.fillRect(a, theme::background);
    drawHistogram(p, a, m_hist, m_channel);
    p.setPen(QPen(theme::border, 1));
    for (int i = 1; i < 4; ++i) {
        p.drawLine(QPointF(a.left() + a.width() * i / 4, a.top()), QPointF(a.left() + a.width() * i / 4, a.bottom()));
        p.drawLine(QPointF(a.left(), a.top() + a.height() * i / 4), QPointF(a.right(), a.top() + a.height() * i / 4));
    }
    p.drawRect(a);
    p.setPen(QPen(theme::textMuted, 1, Qt::DashLine));
    p.drawLine(a.bottomLeft(), a.topRight());
    // Courbe calculée par la même spline que le rendu.
    const auto table = curveTable(m_curves.value(channelKey()).toList());
    QPainterPath path;
    for (int i = 0; i < 256; ++i) {
        const QPointF w = toWidget(QPointF(i, table[i] * 255.0));
        if (i == 0)
            path.moveTo(w);
        else
            path.lineTo(w);
    }
    p.setPen(QPen(channelColor(m_channel), 2));
    p.drawPath(path);
    p.setBrush(theme::surface);
    for (const QPointF &pt : points())
        p.drawEllipse(toWidget(pt), 4.5, 4.5);
}

void CurvesEditor::mousePressEvent(QMouseEvent *e)
{
    QVector<QPointF> pts = points();
    const QPointF pos = e->position();
    m_drag = -1;
    for (int i = 0; i < pts.size(); ++i)
        if (QLineF(toWidget(pts[i]), pos).length() < 8)
            m_drag = i;
    if (e->button() == Qt::RightButton) {
        if (m_drag > 0 && m_drag < pts.size() - 1) {
            pts.removeAt(m_drag);
            setPoints(pts);
        }
        m_drag = -1;
        return;
    }
    if (m_drag < 0) {
        const QPointF v = fromWidget(pos);
        pts << v;
        std::sort(pts.begin(), pts.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
        m_drag = int(std::find(pts.begin(), pts.end(), v) - pts.begin());
        setPoints(pts);
    }
}

void CurvesEditor::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag < 0 || !(e->buttons() & Qt::LeftButton))
        return;
    QVector<QPointF> pts = points();
    if (m_drag >= pts.size())
        return;
    QPointF v = fromWidget(e->position());
    // Les points restent ordonnés : on borne entre les voisins.
    const double lo = m_drag > 0 ? pts[m_drag - 1].x() + 1 : 0;
    const double hi = m_drag < pts.size() - 1 ? pts[m_drag + 1].x() - 1 : 255;
    v.setX(std::clamp(v.x(), lo, hi));
    pts[m_drag] = v;
    setPoints(pts);
}

void CurvesEditor::mouseReleaseEvent(QMouseEvent *)
{
    m_drag = -1;
}

// ---------------------------------------------------------------------------
// ParamForm
// ---------------------------------------------------------------------------

ParamForm::ParamForm(const ParamList &defs, const QVariantMap &values, QWidget *parent)
    : QWidget(parent), m_defs(defs), m_values(defaultsOf(defs))
{
    for (auto it = m_values.begin(); it != m_values.end(); ++it)
        if (it->typeId() == QMetaType::QColor)
            *it = it->value<QColor>().name(QColor::HexArgb);
    for (auto it = values.begin(); it != values.end(); ++it)
        m_values.insert(it.key(), it.value());
    build();
}

void ParamForm::set(const QString &key, const QVariant &v)
{
    m_values.insert(key, v);
    if (!m_block)
        emit changed(m_values);
}

void ParamForm::build()
{
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    int row = 0;
    for (const ParamDef &d : m_defs) {
        const QVariant v = m_values.value(d.key, d.def);
        switch (d.type) {
        case ParamType::Section: {
            auto *l = new QLabel(d.label);
            l->setObjectName(QStringLiteral("SectionTitle"));
            l->setStyleSheet(QStringLiteral("font-weight: 700; padding-top: 6px;"));
            grid->addWidget(l, row++, 0, 1, 2);
            break;
        }
        case ParamType::Int:
        case ParamType::Double: {
            auto *f = new SliderField(d.min, d.max, v.toDouble(), d.type == ParamType::Int ? 0 : d.decimals, d.suffix);
            f->setBipolar(d.bipolar);
            grid->addWidget(new QLabel(d.label), row, 0);
            grid->addWidget(f, row++, 1);
            const QString key = d.key;
            const bool isInt = d.type == ParamType::Int;
            connect(f, &SliderField::valueChanged, this, [this, key, isInt](double x) {
                set(key, isInt ? QVariant(int(std::round(x))) : QVariant(x));
            });
            m_editors.insert(d.key, f);
            break;
        }
        case ParamType::Bool: {
            auto *c = new QCheckBox(d.label);
            c->setChecked(v.toBool());
            grid->addWidget(c, row++, 0, 1, 2);
            const QString key = d.key;
            connect(c, &QCheckBox::toggled, this, [this, key](bool on) { set(key, on); });
            m_editors.insert(d.key, c);
            break;
        }
        case ParamType::Color: {
            auto *b = new ColorButton(colorParam(m_values, d.key, d.def.value<QColor>()));
            grid->addWidget(new QLabel(d.label), row, 0);
            grid->addWidget(b, row++, 1, Qt::AlignLeft);
            const QString key = d.key;
            connect(b, &ColorButton::colorChanged, this, [this, key](const QColor &c) { set(key, c.name(QColor::HexArgb)); });
            m_editors.insert(d.key, b);
            break;
        }
        case ParamType::Choice: {
            auto *c = new QComboBox;
            c->addItems(d.choices);
            c->setCurrentIndex(v.toInt());
            grid->addWidget(new QLabel(d.label), row, 0);
            grid->addWidget(c, row++, 1);
            const QString key = d.key;
            connect(c, &QComboBox::currentIndexChanged, this, [this, key](int i) { set(key, i); });
            m_editors.insert(d.key, c);
            break;
        }
        case ParamType::Levels:
            grid->addWidget(levelsEditor(d.key), row++, 0, 1, 2);
            break;
        case ParamType::Curves:
            grid->addWidget(curvesEditor(d.key), row++, 0, 1, 2);
            break;
        }
    }
}

QWidget *ParamForm::levelsEditor(const QString &key)
{
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    auto *channel = new QComboBox;
    channel->addItems({tr("RVB"), tr("Rouge"), tr("Vert"), tr("Bleu")});
    auto *presets = new QComboBox;
    presets->addItems({tr("Préréglage…"), tr("Plus clair"), tr("Plus foncé"), tr("Plus de contraste"), tr("Moins de contraste"),
                       tr("Éclaircir les ombres"), tr("Valeur par défaut")});
    auto *top = new QHBoxLayout;
    top->addWidget(channel, 1);
    top->addWidget(presets, 1);
    v->addLayout(top);
    auto *hist = new HistogramView;
    m_histViews << hist;
    v->addWidget(hist);
    auto *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    const QStringList labels{tr("Noir (entrée)"), tr("Blanc (entrée)"), tr("Gamma"), tr("Noir (sortie)"), tr("Blanc (sortie)")};
    QVector<SliderField *> fields;
    for (int i = 0; i < 5; ++i) {
        auto *f = i == 2 ? new SliderField(0.1, 9.99, 1.0, 2) : new SliderField(0, 255, i == 1 || i == 4 ? 255 : 0);
        grid->addWidget(new QLabel(labels[i]), i, 0);
        grid->addWidget(f, i, 1);
        fields << f;
    }
    v->addLayout(grid);
    static const char *chans[] = {"rgb", "r", "g", "b"};
    auto load = [this, key, fields, channel, hist] {
        const QVariantMap m = m_values.value(key).toMap();
        const QVariantList l = m.value(QString::fromLatin1(chans[channel->currentIndex()]), defaultLevels()).toList();
        for (int i = 0; i < 5; ++i)
            fields[i]->setValue(l.value(i).toDouble());
        hist->setChannel(channel->currentIndex());
        hist->setMarkers({l.value(0).toDouble(), l.value(0).toDouble() + (l.value(1).toDouble() - l.value(0).toDouble()) * std::pow(0.5, l.value(2).toDouble()),
                          l.value(1).toDouble()});
    };
    auto store = [this, key, fields, channel, load] {
        QVariantMap m = m_values.value(key).toMap();
        QVariantList l;
        for (int i = 0; i < 5; ++i)
            l << (i == 2 ? QVariant(fields[i]->value()) : QVariant(int(fields[i]->value())));
        m.insert(QString::fromLatin1(chans[channel->currentIndex()]), l);
        set(key, m);
        load();
    };
    for (auto *f : fields)
        connect(f, &SliderField::valueChanged, this, store);
    connect(channel, &QComboBox::currentIndexChanged, this, load);
    connect(presets, &QComboBox::activated, this, [fields, presets, store](int i) {
        const QVector<QVector<double>> p{{}, {0, 230, 1.2, 0, 255}, {25, 255, 0.85, 0, 255}, {20, 235, 1, 0, 255},
                                         {0, 255, 1, 20, 235}, {0, 255, 1.6, 0, 255}, {0, 255, 1, 0, 255}};
        if (i <= 0 || i >= p.size())
            return;
        for (int k = 0; k < 5; ++k)
            fields[k]->setValue(p[i][k]);
        store();
        presets->setCurrentIndex(0);
    });
    load();
    return box;
}

QWidget *ParamForm::curvesEditor(const QString &key)
{
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    auto *channel = new QComboBox;
    channel->addItems({tr("RVB"), tr("Rouge"), tr("Vert"), tr("Bleu")});
    auto *presets = new QComboBox;
    presets->addItems({tr("Préréglage…"), tr("Contraste moyen (S)"), tr("Contraste fort"), tr("Plus clair"), tr("Plus foncé"),
                       tr("Négatif"), tr("Film délavé"), tr("Courbe croisée"), tr("Valeur par défaut")});
    auto *top = new QHBoxLayout;
    top->addWidget(channel, 1);
    top->addWidget(presets, 1);
    v->addLayout(top);
    auto *ed = new CurvesEditor;
    ed->setValue(m_values.value(key).toMap());
    m_curveViews << ed;
    v->addWidget(ed);
    auto *hint = new QLabel(tr("Cliquez pour ajouter un point, glissez pour le déplacer, clic droit pour le retirer."));
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("PageSubtitle"));
    v->addWidget(hint);
    connect(channel, &QComboBox::currentIndexChanged, ed, &CurvesEditor::setChannel);
    connect(ed, &CurvesEditor::changed, this, [this, key](const QVariantMap &m) { set(key, m); });
    connect(presets, &QComboBox::activated, this, [this, key, ed, presets](int i) {
        auto pts = [](std::initializer_list<std::pair<int, int>> l) {
            QVariantList out;
            for (const auto &[x, y] : l)
                out << QVariant(QVariantList{x, y});
            return out;
        };
        QVariantMap m = ed->value();
        switch (i) {
        case 1: m["rgb"] = pts({{0, 0}, {64, 52}, {192, 204}, {255, 255}}); break;
        case 2: m["rgb"] = pts({{0, 0}, {64, 40}, {192, 216}, {255, 255}}); break;
        case 3: m["rgb"] = pts({{0, 0}, {128, 158}, {255, 255}}); break;
        case 4: m["rgb"] = pts({{0, 0}, {128, 98}, {255, 255}}); break;
        case 5: m["rgb"] = pts({{0, 255}, {255, 0}}); break;
        case 6: m["rgb"] = pts({{0, 40}, {128, 132}, {255, 230}}); break;
        case 7:
            m["r"] = pts({{0, 0}, {64, 48}, {192, 210}, {255, 255}});
            m["g"] = pts({{0, 0}, {64, 72}, {192, 200}, {255, 255}});
            m["b"] = pts({{0, 30}, {255, 220}});
            break;
        case 8:
            for (const char *k : {"rgb", "r", "g", "b"})
                m[QString::fromLatin1(k)] = defaultCurve();
            break;
        default: return;
        }
        ed->setValue(m);
        set(key, m);
        presets->setCurrentIndex(0);
    });
    return box;
}

void ParamForm::setValues(const QVariantMap &values)
{
    m_block = true;
    for (auto it = values.begin(); it != values.end(); ++it) {
        m_values.insert(it.key(), it.value());
        QWidget *w = m_editors.value(it.key());
        if (auto *f = qobject_cast<SliderField *>(w))
            f->setValue(it.value().toDouble());
        else if (auto *c = qobject_cast<QCheckBox *>(w))
            c->setChecked(it.value().toBool());
        else if (auto *b = qobject_cast<ColorButton *>(w))
            b->setColor(colorParam(values, it.key()));
        else if (auto *cb = qobject_cast<QComboBox *>(w))
            cb->setCurrentIndex(it.value().toInt());
    }
    for (CurvesEditor *c : m_curveViews)
        c->setValue(m_values.value(QStringLiteral("curves")).toMap());
    m_block = false;
}

void ParamForm::setHistogramSource(const QImage &image)
{
    m_hist = ops::histogram(image);
    for (HistogramView *h : m_histViews)
        h->setHistogram(m_hist);
    for (CurvesEditor *c : m_curveViews)
        c->setHistogram(m_hist);
}

} // namespace mt::photo
