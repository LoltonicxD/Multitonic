#include "tools/studio/Properties.h"

#include "core/Ui.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>

#include <cmath>

namespace mt::studio {

Property Property::boolean(const QString &key, const QString &label, bool def)
{
    Property p;
    p.key = key;
    p.label = label;
    p.type = Bool;
    p.defaultValue = def;
    return p;
}

Property Property::integer(const QString &key, const QString &label, int def, int min, int max, const QString &suffix)
{
    Property p;
    p.key = key;
    p.label = label;
    p.type = Int;
    p.defaultValue = def;
    p.min = min;
    p.max = max;
    p.suffix = suffix;
    return p;
}

Property Property::number(const QString &key, const QString &label, double def, double min, double max, double step,
                          const QString &suffix)
{
    Property p = integer(key, label, 0, 0, 0, suffix);
    p.type = Double;
    p.defaultValue = def;
    p.min = min;
    p.max = max;
    p.step = step;
    return p;
}

Property Property::slider(const QString &key, const QString &label, double def, double min, double max, double step,
                          const QString &suffix)
{
    Property p = number(key, label, def, min, max, step, suffix);
    p.type = Slider;
    return p;
}

Property Property::text(const QString &key, const QString &label, const QString &def)
{
    Property p;
    p.key = key;
    p.label = label;
    p.type = Text;
    p.defaultValue = def;
    return p;
}

Property Property::multiline(const QString &key, const QString &label, const QString &def)
{
    Property p = text(key, label, def);
    p.type = MultilineText;
    return p;
}

Property Property::path(const QString &key, const QString &label, const QString &filter, bool directory)
{
    Property p = text(key, label);
    p.type = Path;
    p.fileFilter = filter;
    p.directory = directory;
    return p;
}

Property Property::color(const QString &key, const QString &label, const QColor &def)
{
    Property p = text(key, label);
    p.type = Color;
    p.defaultValue = def.name(QColor::HexArgb);
    return p;
}

Property Property::font(const QString &key, const QString &label, const QString &def)
{
    Property p = text(key, label, def);
    p.type = Font;
    return p;
}

Property Property::list(const QString &key, const QString &label, const QList<QPair<QString, QVariant>> &options,
                        const QVariant &def)
{
    Property p;
    p.key = key;
    p.label = label;
    p.type = List;
    p.options = options;
    p.defaultValue = def;
    return p;
}

Property Property::info(const QString &text)
{
    Property p;
    p.type = Info;
    p.label = text;
    return p;
}

QVariantMap withDefaults(const PropertyList &props, const QVariantMap &values)
{
    QVariantMap out = values;
    for (const Property &p : props)
        if (!p.key.isEmpty() && !out.contains(p.key) && p.defaultValue.isValid())
            out.insert(p.key, p.defaultValue);
    return out;
}

// ---------------------------------------------------------------------------

PropertiesView::PropertiesView(QWidget *parent) : QWidget(parent)
{
    m_form = new QFormLayout(this);
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setHorizontalSpacing(14);
    m_form->setVerticalSpacing(8);
    m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
}

void PropertiesView::setProperties(const PropertyList &props, const QVariantMap &values)
{
    m_props = props;
    m_values = withDefaults(props, values);
    rebuild();
}

void PropertiesView::set(const QString &key, const QVariant &value)
{
    if (m_values.value(key) == value)
        return;
    m_values.insert(key, value);
    updateVisibility();
    emit valueChanged(key, value);
    emit changed(m_values);
}

void PropertiesView::rebuild()
{
    while (m_form->rowCount() > 0)
        m_form->removeRow(0);
    m_rows.clear();

    for (const Property &p : m_props) {
        const QVariant v = m_values.value(p.key, p.defaultValue);
        QWidget *editor = nullptr;
        QWidget *labelWidget = nullptr;
        const QString key = p.key;

        switch (p.type) {
        case Property::Info: {
            auto *l = ui::label(p.label, "Muted");
            l->setWordWrap(true);
            editor = l;
            break;
        }
        case Property::Bool: {
            auto *c = new QCheckBox(p.label);
            c->setChecked(v.toBool());
            connect(c, &QCheckBox::toggled, this, [this, key](bool on) { set(key, on); });
            editor = c;
            break;
        }
        case Property::Int: {
            auto *s = new QSpinBox;
            s->setRange(int(p.min), int(p.max));
            s->setValue(v.toInt());
            if (!p.suffix.isEmpty())
                s->setSuffix(QLatin1Char(' ') + p.suffix);
            connect(s, qOverload<int>(&QSpinBox::valueChanged), this, [this, key](int x) { set(key, x); });
            editor = s;
            break;
        }
        case Property::Double: {
            auto *s = new QDoubleSpinBox;
            s->setRange(p.min, p.max);
            s->setSingleStep(p.step);
            s->setDecimals(p.step >= 1 ? 0 : (p.step >= 0.1 ? 1 : (p.step >= 0.01 ? 2 : 3)));
            s->setValue(v.toDouble());
            if (!p.suffix.isEmpty())
                s->setSuffix(QLatin1Char(' ') + p.suffix);
            connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, key](double x) { set(key, x); });
            editor = s;
            break;
        }
        case Property::Slider: {
            auto *w = new QWidget;
            auto *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            auto *sl = new QSlider(Qt::Horizontal);
            const double step = p.step > 0 ? p.step : 1;
            const int steps = int(std::lround((p.max - p.min) / step));
            sl->setRange(0, steps);
            sl->setValue(int(std::lround((v.toDouble() - p.min) / step)));
            auto *spin = new QDoubleSpinBox;
            spin->setRange(p.min, p.max);
            spin->setSingleStep(step);
            spin->setDecimals(step >= 1 ? 0 : (step >= 0.1 ? 1 : (step >= 0.01 ? 2 : 3)));
            spin->setValue(v.toDouble());
            spin->setFixedWidth(96);
            if (!p.suffix.isEmpty())
                spin->setSuffix(QLatin1Char(' ') + p.suffix);
            const double min = p.min;
            connect(sl, &QSlider::valueChanged, this, [=](int i) {
                const double x = min + i * step;
                const QSignalBlocker b(spin);
                spin->setValue(x);
                set(key, x);
            });
            connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [=](double x) {
                const QSignalBlocker b(sl);
                sl->setValue(int(std::lround((x - min) / step)));
                set(key, x);
            });
            h->addWidget(sl, 1);
            h->addWidget(spin);
            editor = w;
            break;
        }
        case Property::Text: {
            auto *e = new QLineEdit(v.toString());
            connect(e, &QLineEdit::textChanged, this, [this, key](const QString &t) { set(key, t); });
            editor = e;
            break;
        }
        case Property::MultilineText: {
            auto *e = new QPlainTextEdit(v.toString());
            e->setMinimumHeight(80);
            e->setMaximumHeight(140);
            connect(e, &QPlainTextEdit::textChanged, this, [this, key, e] { set(key, e->toPlainText()); });
            editor = e;
            break;
        }
        case Property::Path: {
            auto *w = new QWidget;
            auto *h = new QHBoxLayout(w);
            h->setContentsMargins(0, 0, 0, 0);
            auto *e = new QLineEdit(v.toString());
            auto *b = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
            connect(e, &QLineEdit::textChanged, this, [this, key](const QString &t) { set(key, t); });
            const Property prop = p;
            connect(b, &QPushButton::clicked, this, [this, e, prop] {
                const QString picked = prop.directory
                    ? QFileDialog::getExistingDirectory(this, prop.label, e->text())
                    : QFileDialog::getOpenFileName(this, prop.label, e->text(), prop.fileFilter);
                if (!picked.isEmpty())
                    e->setText(picked);
            });
            h->addWidget(e, 1);
            h->addWidget(b);
            editor = w;
            break;
        }
        case Property::Color: {
            auto *b = new QPushButton;
            auto paint = [b](const QColor &c) {
                b->setText(c.name(c.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb).toUpper());
                b->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border-radius: 8px; }")
                                     .arg(c.name(), c.lightnessF() > 0.55 ? QStringLiteral("#111") : QStringLiteral("#fff")));
            };
            paint(QColor(v.toString()));
            connect(b, &QPushButton::clicked, this, [this, b, key, paint] {
                const QColor c = QColorDialog::getColor(QColor(m_values.value(key).toString()), this, QString(),
                                                        QColorDialog::ShowAlphaChannel);
                if (c.isValid()) {
                    paint(c);
                    set(key, c.name(QColor::HexArgb));
                }
            });
            editor = b;
            break;
        }
        case Property::Font: {
            auto *f = new QFontComboBox;
            f->setCurrentFont(QFont(v.toString()));
            connect(f, &QFontComboBox::currentFontChanged, this, [this, key](const QFont &font) { set(key, font.family()); });
            editor = f;
            break;
        }
        case Property::List: {
            auto *c = new QComboBox;
            c->setEditable(p.editableList);
            int current = -1;
            for (int i = 0; i < p.options.size(); ++i) {
                c->addItem(p.options.at(i).first, p.options.at(i).second);
                if (p.options.at(i).second == v)
                    current = i;
            }
            if (current < 0 && v.isValid() && !v.toString().isEmpty()) {
                // Valeur absente (périphérique débranché…) : on la garde visible.
                c->addItem(tr("%1 (indisponible)").arg(v.toString()), v);
                current = c->count() - 1;
            }
            c->setCurrentIndex(qMax(0, current));
            connect(c, qOverload<int>(&QComboBox::activated), this, [this, c, key](int i) { set(key, c->itemData(i)); });
            if (p.editableList)
                connect(c, &QComboBox::editTextChanged, this, [this, c, key](const QString &t) {
                    if (c->findText(t) < 0)
                        set(key, t);
                });
            editor = c;
            if (current < 0 && c->count() > 0 && !v.isValid())
                m_values.insert(key, c->itemData(0));
            break;
        }
        case Property::Button:
            break;
        }
        if (!editor) {
            m_rows.append(qMakePair<QWidget *, QWidget *>(nullptr, nullptr));
            continue;
        }
        if (!p.tooltip.isEmpty())
            editor->setToolTip(p.tooltip);
        if (p.type == Property::Bool || p.type == Property::Info) {
            m_form->addRow(editor);
        } else {
            auto *l = new QLabel(p.label);
            labelWidget = l;
            m_form->addRow(l, editor);
        }
        m_rows.append(qMakePair(labelWidget, editor));
    }
    updateVisibility();
}

void PropertiesView::updateVisibility()
{
    for (int i = 0; i < m_props.size() && i < m_rows.size(); ++i) {
        const Property &p = m_props.at(i);
        if (p.visibleIfKey.isEmpty())
            continue;
        const QVariant cur = m_values.value(p.visibleIfKey);
        bool visible;
        if (p.visibleIfValue.typeId() == QMetaType::QStringList)
            visible = p.visibleIfValue.toStringList().contains(cur.toString());
        else
            visible = cur.toString() == p.visibleIfValue.toString();
        if (m_rows[i].first)
            m_rows[i].first->setVisible(visible);
        if (m_rows[i].second)
            m_rows[i].second->setVisible(visible);
    }
}

} // namespace mt::studio
