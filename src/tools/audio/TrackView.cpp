#include "tools/audio/TrackView.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "tools/audio/WaveformCache.h"

#include <QContextMenuEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mt::audio {

namespace {

constexpr int kRulerHeight = 30;
constexpr int kLabelBand = 22;
constexpr int kTrackGap = 6;
constexpr int kScrollBar = 12;

QColor withAlpha(QColor c, int a)
{
    c.setAlpha(a);
    return c;
}

// Pas de graduation adapté au zoom (au moins ~90 px entre deux étiquettes).
double rulerStep(double secondsPerPixel)
{
    static const double steps[] = {0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30,
                                   60, 120, 300, 600, 900, 1800, 3600};
    for (double s : steps)
        if (s / secondsPerPixel >= 90)
            return s;
    return 7200;
}

QToolButton *smallToggle(const QString &text, const QString &tip, const QColor &on)
{
    auto *b = new QToolButton;
    b->setText(text);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setFixedSize(26, 22);
    b->setCursor(Qt::PointingHandCursor);
    b->setStyleSheet(QStringLiteral("QToolButton{border:1px solid %1;border-radius:6px;font-weight:700;font-size:11px;"
                                    "background:transparent;color:%2;}"
                                    "QToolButton:checked{background:%3;border-color:%3;color:#111;}")
                         .arg(theme::border.name(), theme::textMuted.name(), on.name()));
    return b;
}

} // namespace

// ---------------------------------------------------------------------------
// En-tête de piste
// ---------------------------------------------------------------------------

TrackHeader::TrackHeader(QWidget *parent) : QFrame(parent)
{
    setAutoFillBackground(false);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 6, 8, 6);
    v->setSpacing(3);

    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    m_name = new QLineEdit;
    m_name->setFrame(false);
    m_name->setStyleSheet(QStringLiteral("QLineEdit{background:transparent;font-weight:600;padding:0;}"
                                         "QLineEdit:focus{background:%1;border-radius:4px;}")
                              .arg(theme::surface.name()));
    m_name->setToolTip(tr("Nom de la piste (cliquer pour renommer)"));
    top->addWidget(m_name, 1);
    auto *menu = new QToolButton;
    menu->setText(QStringLiteral("⋯"));
    menu->setToolTip(tr("Options de la piste"));
    menu->setAutoRaise(true);
    menu->setCursor(Qt::PointingHandCursor);
    top->addWidget(menu);
    auto *close = new QToolButton;
    close->setIcon(icons::icon(QStringLiteral("x"), theme::textMuted));
    close->setIconSize(QSize(12, 12));
    close->setToolTip(tr("Supprimer la piste"));
    close->setAutoRaise(true);
    close->setCursor(Qt::PointingHandCursor);
    top->addWidget(close);
    v->addLayout(top);

    m_info = new QLabel;
    m_info->setObjectName(QStringLiteral("Muted"));
    QFont small = m_info->font();
    small.setPointSizeF(small.pointSizeF() * 0.85);
    m_info->setFont(small);
    v->addWidget(m_info);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    m_mute = smallToggle(QStringLiteral("M"), tr("Muet"), theme::warning);
    m_solo = smallToggle(QStringLiteral("S"), tr("Solo : n'écouter que cette piste (et les autres en solo)"), theme::success);
    buttons->addWidget(m_mute);
    buttons->addWidget(m_solo);
    buttons->addStretch();
    v->addLayout(buttons);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(0);
    m_gain = new QSlider(Qt::Horizontal);
    m_gain->setRange(-360, 120); // dixièmes de dB
    m_gain->setToolTip(tr("Volume de la piste (double-clic : 0 dB)"));
    m_pan = new QSlider(Qt::Horizontal);
    m_pan->setRange(-100, 100);
    m_pan->setToolTip(tr("Panoramique gauche / droite"));
    m_gainLabel = new QLabel;
    m_panLabel = new QLabel;
    for (QLabel *l : {m_gainLabel, m_panLabel}) {
        l->setFont(small);
        l->setObjectName(QStringLiteral("Muted"));
        l->setMinimumWidth(52);
        l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    grid->addWidget(m_gain, 0, 0);
    grid->addWidget(m_gainLabel, 0, 1);
    grid->addWidget(m_pan, 1, 0);
    grid->addWidget(m_panLabel, 1, 1);
    v->addLayout(grid);
    v->addStretch();

    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        m_name->clearFocus();
        emit renamed(m_name->text().trimmed());
    });
    connect(m_mute, &QToolButton::toggled, this, &TrackHeader::muteToggled);
    connect(m_solo, &QToolButton::toggled, this, &TrackHeader::soloToggled);
    connect(menu, &QToolButton::clicked, this, [this, menu] { emit menuRequested(menu->mapToGlobal(QPoint(0, menu->height()))); });
    connect(close, &QToolButton::clicked, this, &TrackHeader::closeRequested);
    connect(m_gain, &QSlider::valueChanged, this, [this](int v) {
        m_gainLabel->setText(QStringLiteral("%1 dB").arg(v / 10.0, 0, 'f', 1));
        emit gainChanged(v / 10.0, !m_gain->isSliderDown());
    });
    connect(m_gain, &QSlider::sliderReleased, this, [this] { emit gainChanged(m_gain->value() / 10.0, true); });
    connect(m_pan, &QSlider::valueChanged, this, [this](int v) {
        m_panLabel->setText(v == 0 ? tr("Centre") : (v < 0 ? tr("G %1").arg(-v) : tr("D %1").arg(v)));
        emit panChanged(v / 100.0, !m_pan->isSliderDown());
    });
    connect(m_pan, &QSlider::sliderReleased, this, [this] { emit panChanged(m_pan->value() / 100.0, true); });
}

void TrackHeader::setTrack(const Track &t, int rate, bool selected)
{
    const QSignalBlocker b1(m_name), b2(m_mute), b3(m_solo), b4(m_gain), b5(m_pan);
    if (!m_name->hasFocus())
        m_name->setText(t.name);
    QString info = tr("%1 · %2 kHz")
                       .arg(t.channelCount() > 1 ? tr("Stéréo") : tr("Mono"))
                       .arg(QLocale().toString(rate / 1000.0, 'f', rate % 1000 ? 1 : 0));
    if (t.view == Track::View::Spectrogram)
        info += tr(" · spectre");
    else if (t.view == Track::View::WaveformDb)
        info += tr(" · dB");
    m_info->setText(info);
    m_mute->setChecked(t.mute);
    m_solo->setChecked(t.solo);
    m_gain->setValue(int(std::lround(t.gainDb * 10)));
    m_pan->setValue(int(std::lround(t.pan * 100)));
    m_gainLabel->setText(QStringLiteral("%1 dB").arg(t.gainDb, 0, 'f', 1));
    const int pan = m_pan->value();
    m_panLabel->setText(pan == 0 ? tr("Centre") : (pan < 0 ? tr("G %1").arg(-pan) : tr("D %1").arg(pan)));
    m_color = t.color;
    m_selected = selected;
    // Les curseurs n'ont de place que si la piste est assez haute.
    const bool roomy = t.height >= 104;
    m_gain->setVisible(roomy);
    m_pan->setVisible(roomy);
    m_gainLabel->setVisible(roomy);
    m_panLabel->setVisible(roomy);
    update();
}

void TrackHeader::mousePressEvent(QMouseEvent *e)
{
    emit clicked(e->modifiers());
    QFrame::mousePressEvent(e);
}

void TrackHeader::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
    p.fillPath(path, m_selected ? theme::surfaceRaised.lighter(112) : theme::surfaceRaised);
    p.setPen(QPen(m_selected ? withAlpha(theme::accent, 160) : theme::border, 1));
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(m_color);
    p.drawRoundedRect(QRectF(4, 8, 4, height() - 16), 2, 2);
}

// ---------------------------------------------------------------------------
// Vue multipiste
// ---------------------------------------------------------------------------

TrackArea::TrackArea(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(220);
    m_hbar = new QScrollBar(Qt::Horizontal, this);
    m_vbar = new QScrollBar(Qt::Vertical, this);
    connect(m_hbar, &QScrollBar::valueChanged, this, [this](int v) {
        m_scroll = double(v) * m_spp;
        layoutHeaders();
        update();
        emit viewChanged();
    });
    connect(m_vbar, &QScrollBar::valueChanged, this, [this](int v) {
        m_vscroll = v;
        layoutHeaders();
        update();
    });
    m_autoScroll.setInterval(40);
    connect(&m_autoScroll, &QTimer::timeout, this, &TrackArea::autoScroll);
}

void TrackArea::setProject(Project *project)
{
    m_project = project;
    refresh();
}

int TrackArea::topHeight() const
{
    return kRulerHeight + (m_project && !m_project->labels.empty() ? kLabelBand : 0);
}

int TrackArea::contentHeight() const
{
    int h = 0;
    if (m_project)
        for (const Track &t : m_project->tracks)
            h += t.height + kTrackGap;
    return h + 40;
}

int TrackArea::trackY(int index) const
{
    int y = topHeight() - m_vscroll;
    for (int i = 0; i < index && m_project && i < int(m_project->tracks.size()); ++i)
        y += m_project->tracks[size_t(i)].height + kTrackGap;
    return y;
}

int TrackArea::trackAt(int y, bool *onBottomEdge) const
{
    if (!m_project)
        return -1;
    int top = topHeight() - m_vscroll;
    for (size_t i = 0; i < m_project->tracks.size(); ++i) {
        const int h = m_project->tracks[i].height;
        if (y >= top && y < top + h + kTrackGap) {
            if (onBottomEdge)
                *onBottomEdge = y >= top + h - 3;
            return int(i);
        }
        top += h + kTrackGap;
    }
    return -1;
}

int TrackArea::laneWidth() const
{
    return std::max(10, width() - kHeaderWidth - kScrollBar);
}

qint64 TrackArea::sampleAtX(int x) const
{
    return std::max<qint64>(0, qint64(std::llround(m_scroll + double(x - kHeaderWidth) * m_spp)));
}

int TrackArea::xForSample(qint64 sample) const
{
    return kHeaderWidth + int(std::lround((double(sample) - m_scroll) / m_spp));
}

void TrackArea::refresh()
{
    const size_t n = m_project ? m_project->tracks.size() : 0;
    while (m_headers.size() > n) {
        delete m_headers.back();
        m_headers.pop_back();
    }
    while (m_headers.size() < n) {
        auto *h = new TrackHeader(this);
        const size_t index = m_headers.size();
        m_headers.push_back(h);
        auto track = [this, index]() -> Track * {
            return m_project && index < m_project->tracks.size() ? &m_project->tracks[index] : nullptr;
        };
        connect(h, &TrackHeader::renamed, this, [this, track](const QString &name) {
            if (Track *t = track(); t && !name.isEmpty() && name != t->name) {
                t->name = name;
                emit trackEdited(tr("Renommer la piste"));
            }
        });
        connect(h, &TrackHeader::muteToggled, this, [this, track](bool on) {
            if (Track *t = track()) {
                t->mute = on;
                emit trackEdited(on ? tr("Couper le son de la piste") : tr("Rétablir le son de la piste"));
                update();
            }
        });
        connect(h, &TrackHeader::soloToggled, this, [this, track](bool on) {
            if (Track *t = track()) {
                t->solo = on;
                emit trackEdited(tr("Solo"));
                update();
            }
        });
        connect(h, &TrackHeader::gainChanged, this, [this, track](double db, bool final) {
            if (Track *t = track()) {
                t->gainDb = db;
                if (final)
                    emit trackEdited(tr("Volume de la piste"));
                update();
            }
        });
        connect(h, &TrackHeader::panChanged, this, [this, track](double pan, bool final) {
            if (Track *t = track()) {
                t->pan = pan;
                if (final)
                    emit trackEdited(tr("Panoramique de la piste"));
            }
        });
        connect(h, &TrackHeader::menuRequested, this, [this, index](const QPoint &g) { emit trackMenuRequested(int(index), g); });
        connect(h, &TrackHeader::closeRequested, this, [this, index] { emit trackRemoveRequested(int(index)); });
        connect(h, &TrackHeader::clicked, this, [this, index](Qt::KeyboardModifiers mods) {
            if (!m_project || index >= m_project->tracks.size())
                return;
            if (mods & Qt::ControlModifier) {
                m_project->tracks[index].selected = !m_project->tracks[index].selected;
            } else if (mods & Qt::ShiftModifier && m_anchorTrack >= 0) {
                selectTrackRange(m_anchorTrack, int(index));
            } else {
                for (Track &t : m_project->tracks)
                    t.selected = false;
                m_project->tracks[index].selected = true;
                m_anchorTrack = int(index);
            }
            refresh();
            emit selectionChanged();
        });
        h->show();
    }
    for (size_t i = 0; i < n; ++i)
        m_headers[i]->setTrack(m_project->tracks[i], m_project->rate, m_project->tracks[i].selected);
    updateScrollBars();
    layoutHeaders();
    update();
}

void TrackArea::layoutHeaders()
{
    if (!m_project)
        return;
    const int top = topHeight();
    for (size_t i = 0; i < m_headers.size() && i < m_project->tracks.size(); ++i) {
        const int y = trackY(int(i));
        const int h = m_project->tracks[i].height;
        m_headers[i]->setGeometry(4, y, kHeaderWidth - 12, h);
        // Masqué sous la règle quand on fait défiler.
        m_headers[i]->setVisible(y + h > top);
        if (y < top)
            m_headers[i]->setGeometry(4, y, kHeaderWidth - 12, h); // reste partiellement visible, la règle le recouvre
    }
    m_hbar->raise();
    m_vbar->raise();
}

void TrackArea::updateScrollBars()
{
    const qint64 len = m_project ? m_project->length() : 0;
    const double total = std::max(double(len) / m_spp + laneWidth() * 0.5, double(laneWidth()));
    {
        const QSignalBlocker b(m_hbar);
        m_hbar->setRange(0, std::max(0, int(total) - laneWidth() + 1));
        m_hbar->setPageStep(laneWidth());
        m_hbar->setSingleStep(std::max(1, laneWidth() / 20));
        m_hbar->setValue(int(std::lround(m_scroll / m_spp)));
        m_scroll = double(m_hbar->value()) * m_spp;
    }
    {
        const QSignalBlocker b(m_vbar);
        const int visible = height() - topHeight() - kScrollBar;
        m_vbar->setRange(0, std::max(0, contentHeight() - visible));
        m_vbar->setPageStep(std::max(1, visible));
        m_vbar->setSingleStep(30);
        m_vscroll = std::min(m_vscroll, m_vbar->maximum());
        m_vbar->setValue(m_vscroll);
    }
    m_hbar->setGeometry(kHeaderWidth, height() - kScrollBar, laneWidth(), kScrollBar);
    m_vbar->setGeometry(width() - kScrollBar, topHeight(), kScrollBar, height() - topHeight() - kScrollBar);
}

void TrackArea::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    updateScrollBars();
    layoutHeaders();
}

void TrackArea::setTool(Tool tool)
{
    m_tool = tool;
    setCursor(tool == Tool::Move ? Qt::SizeHorCursor : Qt::IBeamCursor);
}

void TrackArea::setSamplesPerPixel(double spp, int anchorX)
{
    spp = std::clamp(spp, 0.02, 1e6);
    if (anchorX < kHeaderWidth)
        anchorX = kHeaderWidth + laneWidth() / 2;
    const double anchorSample = m_scroll + double(anchorX - kHeaderWidth) * m_spp;
    m_spp = spp;
    m_scroll = std::max(0.0, anchorSample - double(anchorX - kHeaderWidth) * m_spp);
    updateScrollBars();
    {
        const QSignalBlocker b(m_hbar);
        m_hbar->setValue(int(std::lround(m_scroll / m_spp)));
    }
    update();
    emit viewChanged();
}

void TrackArea::zoomIn()
{
    setSamplesPerPixel(m_spp / 2, m_playhead >= 0 ? xForSample(m_playhead) : xForSample(selectionStart()));
}

void TrackArea::zoomOut()
{
    setSamplesPerPixel(m_spp * 2, m_playhead >= 0 ? xForSample(m_playhead) : xForSample(selectionStart()));
}

void TrackArea::zoomToSelection()
{
    if (!hasSelection())
        return;
    m_spp = std::max(0.02, double(selectionEnd() - selectionStart()) / (laneWidth() * 0.96));
    m_scroll = std::max(0.0, double(selectionStart()) - laneWidth() * 0.02 * m_spp);
    updateScrollBars();
    {
        const QSignalBlocker b(m_hbar);
        m_hbar->setValue(int(std::lround(m_scroll / m_spp)));
    }
    update();
    emit viewChanged();
}

void TrackArea::zoomToFit()
{
    const qint64 len = m_project ? m_project->length() : 0;
    const int rate = m_project ? m_project->rate : 44100;
    m_spp = std::max(0.02, double(len > 0 ? len : rate * 30) / (laneWidth() * 0.98));
    m_scroll = 0;
    updateScrollBars();
    update();
    emit viewChanged();
}

void TrackArea::scrollToSample(qint64 sample)
{
    m_scroll = std::max(0.0, double(sample));
    updateScrollBars();
    update();
}

void TrackArea::setSelection(qint64 a, qint64 b)
{
    m_selA = std::max<qint64>(0, a);
    m_selB = std::max<qint64>(0, b);
    update();
    emit selectionChanged();
}

void TrackArea::setPlayhead(qint64 pos, bool follow)
{
    m_playhead = pos;
    if (follow) {
        const int x = xForSample(pos);
        if (x > kHeaderWidth + laneWidth() - 20 || x < kHeaderWidth) // page suivante, comme Audacity
            scrollToSample(qint64(std::max(0.0, double(pos) - laneWidth() * 0.05 * m_spp)));
    }
    update();
}

void TrackArea::clearPlayhead()
{
    m_playhead = -1;
    update();
}

void TrackArea::selectTrackRange(int a, int b)
{
    if (!m_project)
        return;
    const int lo = std::min(a, b), hi = std::max(a, b);
    for (int i = 0; i < int(m_project->tracks.size()); ++i)
        m_project->tracks[size_t(i)].selected = i >= lo && i <= hi;
}

// ----- Dessin -----

void TrackArea::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), theme::background);
    const QRect lanes(kHeaderWidth, topHeight(), laneWidth(), height() - topHeight() - kScrollBar);

    if (!m_project || m_project->tracks.empty()) {
        p.setPen(theme::textMuted);
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 1.1);
        p.setFont(f);
        p.drawPixmap(QRect(width() / 2 - 28, height() / 2 - 76, 56, 56), icons::pixmap(QStringLiteral("audio-wave"), theme::textMuted, 56));
        p.drawText(rect().adjusted(40, 20, -40, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("Glissez des fichiers audio ou vidéo ici, cliquez sur « Importer »,\n"
                      "ou appuyez sur ⏺ (R) pour enregistrer avec votre micro."));
        paintRuler(p);
        return;
    }

    p.save();
    p.setClipRect(QRect(0, topHeight(), width(), lanes.height()));
    for (size_t i = 0; i < m_project->tracks.size(); ++i) {
        const Track &t = m_project->tracks[i];
        const int y = trackY(int(i));
        if (y > height() || y + t.height < topHeight())
            continue;
        paintTrack(p, t, QRect(kHeaderWidth, y, laneWidth(), t.height), int(i));
    }
    // Marqueurs : traits verticaux discrets sur toutes les pistes.
    p.setClipRect(lanes);
    for (const Label &l : m_project->labels) {
        p.setPen(QPen(withAlpha(theme::warning, 110), 1, Qt::DashLine));
        const int x = xForSample(l.start);
        p.drawLine(x, lanes.top(), x, lanes.bottom());
        if (l.end > l.start) {
            const int x2 = xForSample(l.end);
            p.fillRect(QRect(x, lanes.top(), x2 - x, lanes.height()), withAlpha(theme::warning, 18));
            p.drawLine(x2, lanes.top(), x2, lanes.bottom());
        }
    }
    // Tête de lecture
    if (m_playhead >= 0) {
        const int x = xForSample(m_playhead);
        p.setPen(QPen(theme::success, 2));
        p.drawLine(x, lanes.top(), x, lanes.bottom());
    }
    p.restore();
    paintRuler(p);
}

void TrackArea::paintRuler(QPainter &p)
{
    const int rate = m_project ? m_project->rate : 44100;
    const QRect ruler(kHeaderWidth, 0, laneWidth(), kRulerHeight);
    p.fillRect(QRect(0, 0, width(), topHeight()), theme::sidebar);
    p.setPen(theme::border);
    p.drawLine(0, topHeight() - 1, width(), topHeight() - 1);

    const double spp = m_spp / rate; // secondes par pixel
    const double step = rulerStep(spp);
    const double minor = step / 5;
    const double t0 = m_scroll / rate;
    const double t1 = t0 + laneWidth() * spp;
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.82);
    p.setFont(f);
    const int decimals = step < 0.01 ? 3 : (step < 0.1 ? 2 : (step < 1 ? 1 : 0));
    p.save();
    p.setClipRect(ruler);
    for (double t = std::floor(t0 / minor) * minor; t <= t1 + minor; t += minor) {
        const int x = kHeaderWidth + int(std::lround((t - t0) / spp));
        const bool major = std::abs(t / step - std::round(t / step)) < 1e-6;
        p.setPen(major ? theme::textMuted : withAlpha(theme::textMuted, 90));
        p.drawLine(x, kRulerHeight - (major ? 12 : 6), x, kRulerHeight - 1);
        if (major && t >= -1e-9) {
            p.setPen(theme::textMuted);
            p.drawText(x + 4, 4, 120, 16, Qt::AlignLeft | Qt::AlignVCenter, formatTime(std::max(0.0, t), decimals));
        }
    }
    // Sélection temporelle sur la règle
    if (hasSelection()) {
        const int a = xForSample(selectionStart()), b = xForSample(selectionEnd());
        p.fillRect(QRect(a, kRulerHeight - 6, std::max(1, b - a), 6), withAlpha(theme::accent, 200));
    }
    if (m_playhead >= 0) {
        const int x = xForSample(m_playhead);
        QPolygon tri;
        tri << QPoint(x - 6, kRulerHeight - 12) << QPoint(x + 6, kRulerHeight - 12) << QPoint(x, kRulerHeight - 2);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::success);
        p.drawPolygon(tri);
    }
    p.restore();

    // Bande des marqueurs
    if (m_project && !m_project->labels.empty()) {
        const QRect band(kHeaderWidth, kRulerHeight, laneWidth(), kLabelBand - 1);
        p.save();
        p.setClipRect(band);
        for (const Label &l : m_project->labels) {
            const int x = xForSample(l.start);
            const int w = l.end > l.start ? std::max(8, xForSample(l.end) - x) : p.fontMetrics().horizontalAdvance(l.text) + 16;
            const QRect r(x, band.top() + 3, w, band.height() - 6);
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(theme::warning, l.end > l.start ? 60 : 0));
            p.drawRoundedRect(r, 4, 4);
            p.setBrush(theme::warning);
            p.drawRect(QRect(x, band.top() + 2, 2, band.height() - 4));
            p.setPen(theme::warning.lighter(120));
            p.drawText(r.adjusted(6, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft, l.text);
        }
        p.restore();
        p.setPen(theme::textMuted);
        p.drawText(QRect(14, kRulerHeight, kHeaderWidth - 20, kLabelBand), Qt::AlignVCenter, tr("Marqueurs"));
    }
    // Coin gauche : durée totale
    p.setPen(theme::textMuted);
    p.drawText(QRect(14, 0, kHeaderWidth - 20, kRulerHeight), Qt::AlignVCenter,
               m_project && m_project->length() > 0 ? tr("Durée %1").arg(formatTime(m_project->seconds(), 1)) : tr("Projet vide"));
}

void TrackArea::paintTrack(QPainter &p, const Track &t, const QRect &lane, int)
{
    p.fillRect(lane, t.selected ? theme::surface.lighter(118) : theme::surface);
    // Zone occupée par le son de la piste
    const int x0 = std::max(lane.left(), xForSample(t.offset));
    const int x1 = std::min(lane.right(), xForSample(t.end()));
    if (x1 > x0) {
        p.fillRect(QRect(x0, lane.top(), x1 - x0, lane.height()), withAlpha(t.color, t.selected ? 26 : 16));
        p.fillRect(QRect(x0, lane.top(), x1 - x0, 3), withAlpha(t.color, 200));
    }
    const int nch = std::max(1, t.channelCount());
    const int chH = (lane.height() - 4) / nch;
    for (int c = 0; c < t.channelCount(); ++c)
        paintChannel(p, t, c, QRect(lane.left(), lane.top() + 4 + c * chH, lane.width(), chH));
    if (nch > 1) {
        p.setPen(withAlpha(theme::border, 160));
        p.drawLine(lane.left(), lane.top() + 4 + chH, lane.right(), lane.top() + 4 + chH);
    }
    // Sélection
    if (t.selected) {
        if (hasSelection()) {
            const int a = std::max(lane.left(), xForSample(selectionStart()));
            const int b = std::min(lane.right() + 1, xForSample(selectionEnd()));
            if (b > a)
                p.fillRect(QRect(a, lane.top(), b - a, lane.height()), withAlpha(theme::accent, 70));
        } else {
            const int x = xForSample(selectionStart());
            p.setPen(QPen(theme::text, 1));
            p.drawLine(x, lane.top(), x, lane.bottom());
        }
    }
    if (t.id == m_recordingTrack) {
        p.setPen(QPen(theme::danger, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(lane.adjusted(1, 1, -1, -1));
    }
    if (t.mute || (m_project && m_project->anySolo() && !t.solo))
        p.fillRect(lane, withAlpha(theme::background, 120));
}

void TrackArea::paintChannel(QPainter &p, const Track &t, int c, const QRect &r)
{
    const ChannelPtr &data = t.channels[size_t(c)];
    if (!data || data->empty())
        return;
    const int rate = m_project ? m_project->rate : 44100;
    const int x0 = std::max(r.left(), xForSample(t.offset));
    const int x1 = std::min(r.right(), xForSample(t.end()));
    if (x1 <= x0)
        return;

    if (t.view == Track::View::Spectrogram) {
        const QString key = t.id + QString::number(c);
        SpecCache &cache = m_spec[key];
        const double first = m_scroll + double(x0 - kHeaderWidth) * m_spp - double(t.offset);
        const QSize size(x1 - x0, r.height());
        if (cache.data != data.get() || cache.size != data->size() || std::abs(cache.first - first) > 0.5 ||
            cache.spp != m_spp || cache.size2 != size) {
            cache.data = data.get();
            cache.size = data->size();
            cache.first = first;
            cache.spp = m_spp;
            cache.size2 = size;
            cache.image = waveform::spectrogram(data, rate, first, m_spp, size.width(), size.height());
        }
        p.drawImage(QPoint(x0, r.top()), cache.image);
        return;
    }

    const bool db = t.view == Track::View::WaveformDb;
    const double mid = r.center().y();
    const double half = r.height() / 2.0 - 2;
    auto yOf = [&](double v) {
        if (db) {
            const double a = std::abs(v);
            const double norm = a <= 0 ? 0 : std::clamp(1 + dsp::gainToDb(a) / 60.0, 0.0, 1.0);
            v = v < 0 ? -norm : norm;
        }
        return mid - std::clamp(v, -1.0, 1.0) * half;
    };
    // Grille : 0, ±0,5
    p.setPen(withAlpha(theme::border, 140));
    p.drawLine(r.left(), int(mid), r.right(), int(mid));

    const QColor wave = t.color;
    const QColor rmsColor = t.color.lighter(150);
    const QColor clipColor = theme::danger;
    if (m_spp >= 1) {
        for (int x = x0; x < x1; ++x) {
            const double s0 = m_scroll + double(x - kHeaderWidth) * m_spp - double(t.offset);
            const waveform::Column col = waveform::column(data, qint64(std::floor(s0)), qint64(std::ceil(s0 + m_spp)));
            if (!col.valid)
                continue;
            const bool clipped = col.max >= 0.999f || col.min <= -0.999f;
            p.setPen(clipped ? clipColor : wave);
            p.drawLine(QPointF(x + 0.5, yOf(col.max)), QPointF(x + 0.5, yOf(col.min)));
            if (!db && m_spp > 4) {
                p.setPen(rmsColor);
                p.drawLine(QPointF(x + 0.5, yOf(std::min<double>(col.rms, col.max))),
                           QPointF(x + 0.5, yOf(std::max<double>(-col.rms, col.min))));
            }
        }
    } else {
        // Zoom très fort : on relie les échantillons (et on les marque).
        const qint64 first = std::max<qint64>(0, qint64(std::floor(m_scroll + double(x0 - kHeaderWidth) * m_spp)) - t.offset - 1);
        const qint64 last = std::min<qint64>(qint64(data->size()) - 1,
                                             qint64(std::ceil(m_scroll + double(x1 - kHeaderWidth) * m_spp)) - t.offset + 1);
        QPolygonF poly;
        for (qint64 i = first; i <= last; ++i)
            poly << QPointF(kHeaderWidth + (double(t.offset + i) - m_scroll) / m_spp, yOf((*data)[size_t(i)]));
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(wave, 1.5));
        p.drawPolyline(poly);
        if (m_spp < 0.12) {
            p.setBrush(wave);
            for (const QPointF &pt : poly)
                p.drawEllipse(pt, 2.2, 2.2);
        }
        p.setRenderHint(QPainter::Antialiasing, false);
    }
}

// ----- Souris -----

void TrackArea::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    if (!m_project || e->button() != Qt::LeftButton)
        return QWidget::mousePressEvent(e);
    const QPoint pos = e->position().toPoint();
    m_pressPos = pos;
    m_lastMouse = pos;
    const qint64 sample = sampleAtX(pos.x());
    m_pressSample = sample;

    if (pos.y() < topHeight()) { // règle : déplace le curseur / sélectionne une plage de temps
        if (pos.x() < kHeaderWidth)
            return;
        m_drag = Drag::Ruler;
        m_selA = m_selB = sample;
        emit seekRequested(sample);
        emit selectionChanged();
        update();
        return;
    }
    if (pos.x() < kHeaderWidth)
        return;
    bool edge = false;
    const int index = trackAt(pos.y(), &edge);
    if (index < 0) { // sous les pistes : tout désélectionner
        for (Track &t : m_project->tracks)
            t.selected = false;
        refresh();
        emit selectionChanged();
        return;
    }
    if (edge) {
        m_drag = Drag::Resize;
        m_dragTrack = index;
        m_resizeOrigin = m_project->tracks[size_t(index)].height;
        return;
    }
    Track &track = m_project->tracks[size_t(index)];
    if (m_tool == Tool::Move) {
        if (!track.selected) {
            for (Track &t : m_project->tracks)
                t.selected = false;
            track.selected = true;
            refresh();
        }
        m_drag = Drag::Move;
        m_dragTrack = index;
        m_moveOrigins.clear();
        for (const Track &t : m_project->tracks)
            m_moveOrigins.push_back(t.offset);
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    // Outil sélection
    if (e->modifiers() & Qt::ControlModifier) {
        track.selected = !track.selected;
        refresh();
        emit selectionChanged();
        return;
    }
    const int ax = xForSample(selectionStart()), bx = xForSample(selectionEnd());
    if (hasSelection() && track.selected && (std::abs(pos.x() - ax) <= 4 || std::abs(pos.x() - bx) <= 4)) {
        // Saisie d'un bord de la sélection
        m_drag = Drag::Edge;
        if (std::abs(pos.x() - ax) <= 4)
            m_selA = selectionEnd();
        else
            m_selA = selectionStart();
        m_selB = sample;
        update();
        emit selectionChanged();
        return;
    }
    if (e->modifiers() & Qt::ShiftModifier) {
        // Étend la sélection depuis le bord le plus éloigné
        const qint64 a = selectionStart(), b = selectionEnd();
        m_selA = std::abs(sample - a) > std::abs(sample - b) ? a : b;
        m_selB = sample;
        if (m_anchorTrack >= 0)
            selectTrackRange(m_anchorTrack, index);
        m_drag = Drag::Select;
        m_dragTrack = index;
        refresh();
        emit selectionChanged();
        return;
    }
    m_drag = Drag::Select;
    m_dragTrack = index;
    m_anchorTrack = index;
    m_selA = m_selB = sample;
    for (Track &t : m_project->tracks)
        t.selected = false;
    track.selected = true;
    refresh();
    emit seekRequested(sample);
    emit selectionChanged();
}

void TrackArea::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    m_lastMouse = pos;
    if (!m_project)
        return;
    if (m_drag == Drag::None) {
        bool edge = false;
        const int idx = pos.y() >= topHeight() && pos.x() >= kHeaderWidth ? trackAt(pos.y(), &edge) : -1;
        if (idx >= 0 && edge)
            setCursor(Qt::SizeVerCursor);
        else if (pos.y() < topHeight())
            setCursor(Qt::PointingHandCursor);
        else if (m_tool == Tool::Move)
            setCursor(Qt::OpenHandCursor);
        else if (idx >= 0 && hasSelection() && m_project->tracks[size_t(idx)].selected &&
                 (std::abs(pos.x() - xForSample(selectionStart())) <= 4 || std::abs(pos.x() - xForSample(selectionEnd())) <= 4))
            setCursor(Qt::SizeHorCursor);
        else
            setCursor(Qt::IBeamCursor);
        return;
    }
    const qint64 sample = sampleAtX(pos.x());
    switch (m_drag) {
    case Drag::Select:
    case Drag::Edge:
    case Drag::Ruler:
        m_selB = sample;
        if (m_drag == Drag::Select) {
            const int idx = trackAt(std::max(topHeight(), pos.y()));
            if (idx >= 0 && m_anchorTrack >= 0) {
                selectTrackRange(m_anchorTrack, idx);
                for (size_t i = 0; i < m_headers.size(); ++i)
                    m_headers[i]->setTrack(m_project->tracks[i], m_project->rate, m_project->tracks[i].selected);
            }
        }
        if (pos.x() < kHeaderWidth || pos.x() > kHeaderWidth + laneWidth())
            m_autoScroll.start();
        else
            m_autoScroll.stop();
        update();
        emit selectionChanged();
        break;
    case Drag::Move: {
        const qint64 delta = qint64(std::llround(double(pos.x() - m_pressPos.x()) * m_spp));
        for (size_t i = 0; i < m_project->tracks.size(); ++i)
            if (m_project->tracks[i].selected && i < m_moveOrigins.size())
                m_project->tracks[i].offset = std::max<qint64>(0, m_moveOrigins[i] + delta);
        update();
        break;
    }
    case Drag::Resize:
        if (m_dragTrack >= 0 && m_dragTrack < int(m_project->tracks.size())) {
            m_project->tracks[size_t(m_dragTrack)].height = std::clamp(m_resizeOrigin + pos.y() - m_pressPos.y(), 64, 600);
            refresh();
        }
        break;
    case Drag::None:
        break;
    }
}

void TrackArea::mouseReleaseEvent(QMouseEvent *e)
{
    m_autoScroll.stop();
    const Drag drag = m_drag;
    m_drag = Drag::None;
    if (!m_project)
        return QWidget::mouseReleaseEvent(e);
    if (drag == Drag::Move) {
        setCursor(Qt::OpenHandCursor);
        bool moved = false;
        for (size_t i = 0; i < m_project->tracks.size() && i < m_moveOrigins.size(); ++i)
            moved |= m_project->tracks[i].offset != m_moveOrigins[i];
        if (moved) {
            updateScrollBars();
            emit trackEdited(tr("Déplacer dans le temps"));
        }
    } else if (drag == Drag::Select || drag == Drag::Edge || drag == Drag::Ruler) {
        emit selectionChanged();
    }
}

void TrackArea::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!m_project)
        return;
    const QPoint pos = e->position().toPoint();
    if (pos.y() < topHeight() || pos.x() < kHeaderWidth)
        return;
    const int index = trackAt(pos.y());
    if (index < 0)
        return;
    // Double-clic : toute la piste
    for (Track &t : m_project->tracks)
        t.selected = false;
    Track &t = m_project->tracks[size_t(index)];
    t.selected = true;
    m_anchorTrack = index;
    m_selA = t.offset;
    m_selB = t.end();
    refresh();
    emit selectionChanged();
}

void TrackArea::wheelEvent(QWheelEvent *e)
{
    const QPoint d = e->angleDelta();
    if (e->modifiers() & Qt::ControlModifier) {
        const double factor = std::pow(1.0015, -d.y());
        setSamplesPerPixel(m_spp * factor, int(e->position().x()));
    } else if ((e->modifiers() & Qt::ShiftModifier) || std::abs(d.x()) > std::abs(d.y())) {
        const int delta = (std::abs(d.x()) > std::abs(d.y()) ? d.x() : d.y());
        m_hbar->setValue(m_hbar->value() - delta);
    } else if (m_vbar->maximum() > 0) {
        m_vbar->setValue(m_vbar->value() - d.y() / 2);
    } else {
        m_hbar->setValue(m_hbar->value() - d.y());
    }
    e->accept();
}

void TrackArea::contextMenuEvent(QContextMenuEvent *e)
{
    if (!m_project || e->pos().x() < kHeaderWidth || e->pos().y() < topHeight())
        return;
    const int index = trackAt(e->pos().y());
    if (index >= 0)
        emit trackMenuRequested(index, e->globalPos());
}

void TrackArea::autoScroll()
{
    if (m_drag == Drag::None) {
        m_autoScroll.stop();
        return;
    }
    const int x = m_lastMouse.x();
    if (x < kHeaderWidth)
        m_hbar->setValue(m_hbar->value() - std::max(4, (kHeaderWidth - x) / 2));
    else if (x > kHeaderWidth + laneWidth())
        m_hbar->setValue(m_hbar->value() + std::max(4, (x - kHeaderWidth - laneWidth()) / 2));
    m_selB = sampleAtX(std::clamp(x, kHeaderWidth, kHeaderWidth + laneWidth()));
    update();
    emit selectionChanged();
}

// ---------------------------------------------------------------------------
// Vumètre
// ---------------------------------------------------------------------------

LevelMeter::LevelMeter(QWidget *parent) : QWidget(parent)
{
    m_clock.start();
    setMinimumWidth(160);
    setFixedHeight(26);
    setCursor(Qt::PointingHandCursor);
}

void LevelMeter::setLevels(float left, float right)
{
    const float in[2] = {left, right};
    const qint64 now = m_clock.elapsed();
    for (int c = 0; c < 2; ++c) {
        // Retombée douce (~25 dB/s) pour une lecture confortable.
        const float fallen = m_level[c] * 0.82f;
        m_level[c] = std::max(in[c], fallen);
        if (in[c] >= m_peak[c] || now - m_peakTime[c] > 1500) {
            m_peak[c] = in[c];
            m_peakTime[c] = now;
        }
        if (in[c] >= 0.999f)
            m_clip = true;
    }
    update();
}

void LevelMeter::reset()
{
    m_level[0] = m_level[1] = m_peak[0] = m_peak[1] = 0;
    m_clip = false;
    update();
}

void LevelMeter::mousePressEvent(QMouseEvent *)
{
    m_clip = false;
    update();
    emit clicked();
}

void LevelMeter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area = QRectF(rect()).adjusted(0, 1, -12, -1);
    auto norm = [](float v) { return v <= 0 ? 0.0 : std::clamp(1 + dsp::gainToDb(v) / 60.0, 0.0, 1.0); };
    const double barH = (area.height() - 3) / 2;
    for (int c = 0; c < 2; ++c) {
        const QRectF bar(area.left(), area.top() + c * (barH + 3), area.width(), barH);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::surfaceRaised);
        p.drawRoundedRect(bar, 3, 3);
        const double w = norm(m_level[c]) * bar.width();
        if (w > 0) {
            QLinearGradient g(bar.topLeft(), bar.topRight());
            g.setColorAt(0, theme::success);
            g.setColorAt(0.75, theme::success);
            g.setColorAt(0.9, theme::warning);
            g.setColorAt(1, theme::danger);
            p.setBrush(g);
            p.drawRoundedRect(QRectF(bar.left(), bar.top(), w, bar.height()), 3, 3);
        }
        const double pk = norm(m_peak[c]) * bar.width();
        if (pk > 2) {
            p.setBrush(theme::text);
            p.drawRect(QRectF(bar.left() + pk - 2, bar.top(), 2, bar.height()));
        }
    }
    // Graduations −48, −36, −24, −12, −6 dB
    p.setPen(withAlpha(theme::background, 200));
    for (int db : {-48, -36, -24, -12, -6}) {
        const double x = area.left() + (1 + db / 60.0) * area.width();
        p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(m_clip ? theme::danger : theme::surfaceRaised);
    p.drawRoundedRect(QRectF(width() - 9, area.top(), 8, area.height()), 2, 2);
}

} // namespace mt::audio
