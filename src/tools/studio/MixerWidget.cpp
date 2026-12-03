#include "tools/studio/MixerWidget.h"

#include "core/Ui.h"
#include "tools/studio/AudioMixer.h"
#include "tools/studio/StudioModel.h"

#include <QInputDialog>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QSlider>
#include <QToolButton>

#include <cmath>

namespace mt::studio {

// ---------------------------------------------------------------------------
// VuMeter
// ---------------------------------------------------------------------------
VuMeter::VuMeter(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(22);
}

void VuMeter::setLevels(const MeterLevels &l)
{
    m_levels = l;
    update();
}

void VuMeter::setMuted(bool muted)
{
    m_muted = muted;
    update();
}

void VuMeter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const double minDb = -60.0;
    const QRectF area = QRectF(rect()).adjusted(0, 0, 0, -6);
    auto xOf = [&](double db) { return area.left() + area.width() * (std::clamp(db, minDb, 0.0) - minDb) / -minDb; };
    const double barH = (area.height() - 2) / 2;
    const QColor green = m_muted ? QColor(0x6b, 0x70, 0x80) : QColor(0x34, 0xD3, 0x99);
    const QColor yellow = m_muted ? QColor(0x7b, 0x80, 0x90) : QColor(0xFB, 0xBF, 0x24);
    const QColor red = m_muted ? QColor(0x8b, 0x90, 0xa0) : QColor(0xF8, 0x71, 0x71);

    for (int ch = 0; ch < 2; ++ch) {
        const QRectF bar(area.left(), area.top() + ch * (barH + 2), area.width(), barH);
        // Fond : zones atténuées.
        p.fillRect(QRectF(bar.left(), bar.top(), xOf(-20) - bar.left(), bar.height()), QColor(green.red(), green.green(), green.blue(), 40));
        p.fillRect(QRectF(xOf(-20), bar.top(), xOf(-9) - xOf(-20), bar.height()), QColor(yellow.red(), yellow.green(), yellow.blue(), 40));
        p.fillRect(QRectF(xOf(-9), bar.top(), bar.right() - xOf(-9), bar.height()), QColor(red.red(), red.green(), red.blue(), 40));

        const double peak = linearToDb(m_levels.peak[ch]);
        const double rms = linearToDb(m_levels.rms[ch]);
        auto fill = [&](double db, int alpha) {
            const double x = xOf(db);
            auto seg = [&](double from, double to, QColor c) {
                if (x <= xOf(from))
                    return;
                c.setAlpha(alpha);
                p.fillRect(QRectF(xOf(from), bar.top(), std::min(x, xOf(to)) - xOf(from), bar.height()), c);
            };
            seg(minDb, -20, green);
            seg(-20, -9, yellow);
            seg(-9, 0, red);
        };
        fill(peak, 140);
        fill(rms, 255);
        const double hold = linearToDb(m_levels.hold[ch]);
        if (hold > minDb) {
            p.fillRect(QRectF(xOf(hold) - 1, bar.top(), 2, bar.height()), hold > -9 ? red : (hold > -20 ? yellow : green));
        }
    }
    // Graduations.
    p.setPen(QColor(255, 255, 255, 60));
    for (int db = -60; db <= 0; db += 5) {
        const double x = xOf(db);
        p.drawLine(QPointF(x, area.bottom() + 1), QPointF(x, area.bottom() + (db % 10 == 0 ? 5 : 3)));
    }
}

float faderToGain(double pos)
{
    pos = std::clamp(pos, 0.0, 1.0);
    return float(pos * pos * pos);
}

double gainToFader(float gain)
{
    return std::cbrt(std::clamp(double(gain), 0.0, 1.0));
}

// ---------------------------------------------------------------------------
// ChannelStrip
// ---------------------------------------------------------------------------
ChannelStrip::ChannelStrip(StudioModel *model, const QString &sourceId, QWidget *parent)
    : QWidget(parent), m_model(model), m_id(sourceId)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(8, 6, 8, 6);
    v->setSpacing(2);
    auto *top = new QHBoxLayout;
    m_name = new QLabel;
    QFont f = m_name->font();
    f.setBold(true);
    m_name->setFont(f);
    m_db = ui::label(QString(), "Muted");
    top->addWidget(m_name, 1);
    top->addWidget(m_db);
    v->addLayout(top);
    m_meter = new VuMeter;
    v->addWidget(m_meter);
    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    m_fader = new QSlider(Qt::Horizontal);
    m_fader->setRange(0, 1000);
    m_fader->setToolTip(tr("Volume"));
    row->addWidget(m_fader, 1);
    m_mute = new QToolButton;
    m_mute->setCheckable(true);
    m_mute->setAutoRaise(true);
    m_mute->setToolTip(tr("Couper le son"));
    m_monitor = new QToolButton;
    m_monitor->setAutoRaise(true);
    m_monitor->setIcon(icons::icon(QStringLiteral("studio-headphones"), theme::textMuted));
    m_monitor->setToolTip(tr("Écoute (monitoring)"));
    m_menu = new QToolButton;
    m_menu->setAutoRaise(true);
    m_menu->setIcon(icons::icon(QStringLiteral("studio-more"), theme::textMuted));
    m_menu->setToolTip(tr("Options"));
    row->addWidget(m_mute);
    row->addWidget(m_monitor);
    row->addWidget(m_menu);
    v->addLayout(row);

    connect(m_fader, &QSlider::valueChanged, this, [this](int v) {
        if (!m_model)
            return;
        auto src = m_model->source(m_id);
        if (!src)
            return;
        AudioParams p = src->audio();
        p.volume = faderToGain(v / 1000.0);
        m_model->setSourceAudio(m_id, p);
        refresh();
    });
    connect(m_mute, &QToolButton::toggled, this, [this](bool on) {
        if (auto src = m_model ? m_model->source(m_id) : nullptr) {
            AudioParams p = src->audio();
            p.muted = on;
            m_model->setSourceAudio(m_id, p);
            refresh();
        }
    });
    connect(m_monitor, &QToolButton::clicked, this, [this] {
        auto src = m_model ? m_model->source(m_id) : nullptr;
        if (!src)
            return;
        QMenu menu;
        const QStringList labels{tr("Écoute désactivée"), tr("Écoute seulement (sortie coupée)"), tr("Écoute et sortie")};
        for (int i = 0; i < 3; ++i) {
            QAction *a = menu.addAction(labels.at(i));
            a->setCheckable(true);
            a->setChecked(src->audio().monitoring == i);
            connect(a, &QAction::triggered, this, [this, i] {
                if (auto s = m_model->source(m_id)) {
                    AudioParams p = s->audio();
                    p.monitoring = i;
                    m_model->setSourceAudio(m_id, p);
                    refresh();
                }
            });
        }
        menu.exec(m_monitor->mapToGlobal(QPoint(0, m_monitor->height())));
    });
    connect(m_menu, &QToolButton::clicked, this, [this] {
        auto src = m_model ? m_model->source(m_id) : nullptr;
        if (!src)
            return;
        QMenu menu;
        menu.addAction(tr("Filtres audio…"), this, [this] { emit filtersRequested(m_id); });
        if (!src->isGlobal() || src->type().startsWith(QLatin1String("audio")))
            menu.addAction(tr("Propriétés…"), this, [this] { emit propertiesRequested(m_id); });
        menu.addAction(tr("Propriétés audio avancées…"), this, [this] { emit advancedRequested(); });
        if (!src->isGlobal())
            menu.addAction(tr("Renommer…"), this, [this] {
                auto s = m_model->source(m_id);
                bool ok = false;
                const QString n = QInputDialog::getText(this, tr("Renommer"), tr("Nom :"), QLineEdit::Normal, s->name(), &ok);
                if (ok)
                    m_model->renameSource(m_id, n);
            });
        QMenu *tracks = menu.addMenu(tr("Pistes"));
        for (int t = 0; t < kAudioTracks; ++t) {
            QAction *a = tracks->addAction(tr("Piste %1").arg(t + 1));
            a->setCheckable(true);
            a->setChecked(src->audio().tracks & (1 << t));
            connect(a, &QAction::toggled, this, [this, t](bool on) {
                if (auto s = m_model->source(m_id)) {
                    AudioParams p = s->audio();
                    p.tracks = on ? (p.tracks | (1 << t)) : (p.tracks & ~(1 << t));
                    m_model->setSourceAudio(m_id, p);
                }
            });
        }
        menu.exec(m_menu->mapToGlobal(QPoint(0, m_menu->height())));
    });
    refresh();
}

void ChannelStrip::refresh()
{
    auto src = m_model ? m_model->source(m_id) : nullptr;
    if (!src)
        return;
    const AudioParams &p = src->audio();
    m_name->setText(src->name());
    const QString st = src->status();
    m_name->setToolTip(st);
    const float db = linearToDb(p.volume);
    m_db->setText(p.volume <= 1e-6f ? QStringLiteral("-∞ dB") : QStringLiteral("%1 dB").arg(db, 0, 'f', 1));
    {
        const QSignalBlocker b(m_fader);
        m_fader->setValue(int(std::lround(gainToFader(p.volume) * 1000)));
    }
    {
        const QSignalBlocker b(m_mute);
        m_mute->setChecked(p.muted);
    }
    m_mute->setIcon(icons::icon(p.muted ? QStringLiteral("volume-x") : QStringLiteral("volume"),
                                p.muted ? theme::danger : theme::text));
    m_monitor->setIcon(icons::icon(QStringLiteral("studio-headphones"), p.monitoring ? theme::accent : theme::textMuted));
    m_meter->setMuted(p.muted);
}

void ChannelStrip::setLevels(const MeterLevels &l)
{
    m_meter->setLevels(l);
}

// ---------------------------------------------------------------------------
// MixerPanel
// ---------------------------------------------------------------------------
MixerPanel::MixerPanel(StudioModel *model, AudioMixer *mixer, QWidget *parent)
    : QWidget(parent), m_model(model), m_mixer(mixer)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget;
    m_list = new QVBoxLayout(content);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(0);
    m_empty = ui::label(tr("Aucune source audio. Réglez « Audio du bureau » et « Micro/Aux » dans les paramètres, "
                           "ou ajoutez une capture audio."),
                        "Muted");
    m_empty->setWordWrap(true);
    m_empty->setContentsMargins(10, 10, 10, 10);
    m_list->addWidget(m_empty);
    m_list->addStretch();
    scroll->setWidget(content);
    outer->addWidget(scroll);

    connect(model, &StudioModel::sourcesChanged, this, &MixerPanel::rebuild);
    connect(model, &StudioModel::sourceChanged, this, [this](const QString &id) {
        if (auto *s = m_strips.value(id))
            s->refresh();
    });
    connect(mixer, &AudioMixer::levelsUpdated, this, &MixerPanel::updateMeters);
    rebuild();
}

void MixerPanel::rebuild()
{
    for (ChannelStrip *s : std::as_const(m_strips))
        s->deleteLater();
    m_strips.clear();
    if (!m_model)
        return;
    int row = 0;
    for (const auto &src : m_model->allSources()) {
        if (!src->hasAudio())
            continue;
        auto *strip = new ChannelStrip(m_model, src->id());
        connect(strip, &ChannelStrip::filtersRequested, this, &MixerPanel::filtersRequested);
        connect(strip, &ChannelStrip::propertiesRequested, this, &MixerPanel::propertiesRequested);
        connect(strip, &ChannelStrip::advancedRequested, this, &MixerPanel::advancedRequested);
        m_list->insertWidget(row++, strip);
        m_strips.insert(src->id(), strip);
    }
    m_empty->setVisible(m_strips.isEmpty());
}

void MixerPanel::updateMeters()
{
    if (!m_mixer || !isVisible())
        return;
    for (auto it = m_strips.cbegin(); it != m_strips.cend(); ++it)
        it.value()->setLevels(m_mixer->levels(it.key()));
}

} // namespace mt::studio
