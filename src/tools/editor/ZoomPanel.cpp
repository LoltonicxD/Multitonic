#include "tools/editor/ZoomPanel.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/editor/ColorWidgets.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace mt::editor {

namespace {

QLabel *section(const QString &text)
{
    auto *l = ui::label(text, "SidebarSection");
    l->setContentsMargins(0, 10, 0, 2);
    return l;
}

} // namespace

ZoomPanel::ZoomPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    v->addWidget(ui::label(tr("Zooms animés"), "SectionTitle"));
    auto *help = ui::label(tr("Un clic sur un préréglage anime tout le clip. Ajustez ensuite les images clés "
                              "ci-dessous, ou ajoutez-en à la tête de lecture."),
                           "Muted");
    help->setWordWrap(true);
    v->addWidget(help);

    v->addWidget(section(tr("PRÉRÉGLAGES")));
    m_intensity = new SliderRow(tr("Intensité"), 10, 100, 50, QStringLiteral(" %"));
    m_intensity->setValue(QSettings().value("editor/zoomIntensity", 50).toInt());
    connect(m_intensity, &SliderRow::valueChanged, this,
            [](int value) { QSettings().setValue("editor/zoomIntensity", value); });
    v->addWidget(m_intensity);

    auto *grid = new QGridLayout;
    grid->setSpacing(4);
    int n = 0;
    for (const zoom::Preset &p : zoom::presets()) {
        auto *b = new QToolButton;
        b->setText(p.label);
        b->setToolTip(p.description);
        b->setCursor(Qt::PointingHandCursor);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setMinimumHeight(30);
        grid->addWidget(b, n / 2, n % 2);
        ++n;
        connect(b, &QToolButton::clicked, this, [this, id = p.id] {
            m_keys = zoom::makePreset(id, m_length, m_intensity->value(), m_point);
            rebuildList();
            emitEdit(QStringLiteral("preset"));
        });
    }
    v->addLayout(grid);

    v->addWidget(section(tr("POINT VISÉ")));
    auto *pointRow = new QHBoxLayout;
    m_pointLabel = ui::label(QString(), "Muted");
    pointRow->addWidget(m_pointLabel, 1);
    m_pick = ui::button(tr("Choisir sur l'aperçu"), QStringLiteral("focus"));
    m_pick->setCheckable(true);
    m_pick->setToolTip(tr("Cliquez ensuite sur l'aperçu pour choisir le point vers lequel zoomer."));
    pointRow->addWidget(m_pick);
    v->addLayout(pointRow);
    connect(m_pick, &QPushButton::toggled, this, &ZoomPanel::pickPointRequested);
    updatePointLabel();

    v->addWidget(section(tr("IMAGES CLÉS")));
    m_listBox = new QWidget;
    m_list = new QVBoxLayout(m_listBox);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(2);
    v->addWidget(m_listBox);
    m_empty = ui::label(tr("Aucun zoom sur ce clip."), "Muted");
    v->addWidget(m_empty);

    auto *actions = new QHBoxLayout;
    m_addKey = ui::button(tr("Image clé ici"), QStringLiteral("plus"));
    m_addKey->setToolTip(tr("Ajoute une image clé à la tête de lecture, au point visé"));
    m_clear = ui::button(tr("Retirer le zoom"), QStringLiteral("trash"));
    actions->addWidget(m_addKey);
    actions->addWidget(m_clear);
    v->addLayout(actions);
    connect(m_addKey, &QPushButton::clicked, this, [this] {
        const double t = std::clamp(m_playhead < 0 ? 0.0 : m_playhead, 0.0, m_length);
        ZoomKey k;
        k.time = t;
        const zoom::State s = zoom::evaluate(m_keys, t);
        // Première image clé : on part d'un léger zoom pour voir l'effet tout de suite.
        k.scale = m_keys.isEmpty() ? 1.0 : s.scale;
        k.center = m_point;
        if (m_keys.isEmpty()) {
            ZoomKey first = k;
            first.time = 0;
            m_keys << first;
            if (t < 0.05) {
                k.time = std::min(m_length, 1.0);
            }
            k.scale = 1.5;
        }
        m_keys << k;
        zoom::normalize(m_keys);
        rebuildList();
        emitEdit(QStringLiteral("add"));
    });
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_keys.clear();
        rebuildList();
        emitEdit(QStringLiteral("clear"));
    });

    auto *note = ui::label(tr("Les zooms sont visibles dans l'aperçu et dans la vidéo exportée. Ils s'ajoutent au "
                              "cadrage de l'onglet Montage."),
                           "Muted");
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch();
}

void ZoomPanel::setClip(const QString &clipId, const QVector<ZoomKey> &keys, double length)
{
    const bool same = clipId == m_clipId && keys == m_keys && std::abs(length - m_length) < 1e-9;
    m_clipId = clipId;
    m_keys = keys;
    m_length = length;
    if (!same)
        rebuildList();
}

void ZoomPanel::setPlayhead(double local)
{
    m_playhead = local;
    m_addKey->setEnabled(local >= 0);
}

void ZoomPanel::setPoint(const QPointF &p)
{
    m_point = QPointF(std::clamp(p.x(), 0.0, 1.0), std::clamp(p.y(), 0.0, 1.0));
    updatePointLabel();
}

void ZoomPanel::setPicking(bool on)
{
    const QSignalBlocker b(m_pick);
    m_pick->setChecked(on);
}

void ZoomPanel::updatePointLabel()
{
    m_pointLabel->setText(tr("X %1 % · Y %2 %").arg(qRound(m_point.x() * 100)).arg(qRound(m_point.y() * 100)));
}

void ZoomPanel::emitEdit(const QString &key)
{
    emit keysEdited(m_keys, key);
}

void ZoomPanel::rebuildList()
{
    while (QLayoutItem *item = m_list->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    m_empty->setVisible(m_keys.isEmpty());
    m_clear->setEnabled(!m_keys.isEmpty());
    for (int i = 0; i < m_keys.size(); ++i) {
        const ZoomKey &k = m_keys.at(i);
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(3);

        auto *go = new QToolButton;
        go->setText(QStringLiteral("◆"));
        go->setToolTip(tr("Aller à cette image clé"));
        go->setCursor(Qt::PointingHandCursor);
        h->addWidget(go);

        auto *time = new QDoubleSpinBox;
        time->setRange(0, std::max(0.0, m_length));
        time->setDecimals(2);
        time->setSingleStep(0.1);
        time->setSuffix(QStringLiteral(" s"));
        time->setKeyboardTracking(false);
        time->setValue(k.time);
        time->setToolTip(tr("Instant dans le clip"));
        h->addWidget(time);

        auto *scale = new QSpinBox;
        scale->setRange(int(zoom::kMinScale * 100), int(zoom::kMaxScale * 100));
        scale->setSingleStep(10);
        scale->setSuffix(QStringLiteral(" %"));
        scale->setKeyboardTracking(false);
        scale->setValue(int(std::lround(k.scale * 100)));
        scale->setToolTip(tr("Niveau de zoom"));
        h->addWidget(scale);

        auto *ease = new QComboBox;
        for (const zoom::EaseKind &e : zoom::eases())
            ease->addItem(e.label, int(e.id));
        ease->setCurrentIndex(std::max(0, ease->findData(int(k.ease))));
        ease->setToolTip(tr("Courbe jusqu'à l'image clé suivante"));
        ease->setEnabled(i + 1 < m_keys.size());
        h->addWidget(ease, 1);

        auto *aim = ui::iconButton(QStringLiteral("focus"), tr("Viser le point choisi (X %1 %, Y %2 %)")
                                                              .arg(qRound(k.center.x() * 100))
                                                              .arg(qRound(k.center.y() * 100)));
        h->addWidget(aim);
        auto *del = ui::iconButton(QStringLiteral("x"), tr("Supprimer l'image clé"));
        h->addWidget(del);
        m_list->addWidget(row);

        const QString id = QString::number(i);
        connect(go, &QToolButton::clicked, this, [this, i] {
            if (i < m_keys.size())
                emit seekRequested(m_keys.at(i).time);
        });
        connect(time, &QDoubleSpinBox::valueChanged, this, [this, i](double t) {
            if (i >= m_keys.size())
                return;
            m_keys[i].time = t;
            QVector<ZoomKey> sorted = m_keys;
            zoom::normalize(sorted);
            if (sorted.size() == m_keys.size()) {
                m_keys = sorted;
                emitEdit(QStringLiteral("time"));
            }
            rebuildList();
        });
        connect(scale, &QSpinBox::valueChanged, this, [this, i, id](int value) {
            if (i >= m_keys.size())
                return;
            m_keys[i].scale = value / 100.0;
            emitEdit(QStringLiteral("scale") + id);
        });
        connect(ease, &QComboBox::currentIndexChanged, this, [this, i, ease] {
            if (i >= m_keys.size())
                return;
            m_keys[i].ease = ZoomEase(ease->currentData().toInt());
            emitEdit(QStringLiteral("ease"));
        });
        connect(aim, &QPushButton::clicked, this, [this, i] {
            if (i >= m_keys.size())
                return;
            m_keys[i].center = m_point;
            emitEdit(QStringLiteral("aim"));
            rebuildList();
        });
        connect(del, &QPushButton::clicked, this, [this, i] {
            if (i >= m_keys.size())
                return;
            m_keys.removeAt(i);
            emitEdit(QStringLiteral("remove"));
            rebuildList();
        });
    }
}

} // namespace mt::editor
