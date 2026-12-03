#include "tools/audio/AudioDialogs.h"

#include "core/Format.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/audio/AudioEngine.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QtConcurrent>

#include <climits>
#include <cmath>

namespace mt::audio {

// ---------------------------------------------------------------------------
// Calcul en arrière-plan
// ---------------------------------------------------------------------------

bool runBusy(QWidget *parent, const QString &label, const BusyTask &task, bool cancellable)
{
    std::atomic<double> progress{-1};
    std::atomic<bool> cancel{false};
    QProgressDialog dlg(label, cancellable ? QObject::tr("Annuler") : QString(), 0, 1000, parent);
    dlg.setWindowTitle(QStringLiteral("Multitonic"));
    dlg.setWindowModality(Qt::WindowModal);
    dlg.setMinimumDuration(250);
    dlg.setAutoClose(false);
    dlg.setAutoReset(false);
    if (!cancellable)
        dlg.setCancelButton(nullptr);
    QEventLoop loop;
    QFutureWatcher<void> watcher;
    QObject::connect(&watcher, &QFutureWatcher<void>::finished, &loop, &QEventLoop::quit);
    QTimer timer;
    timer.setInterval(80);
    QObject::connect(&timer, &QTimer::timeout, &dlg, [&] {
        const double p = progress.load();
        if (p < 0)
            dlg.setRange(0, 0);
        else {
            dlg.setRange(0, 1000);
            dlg.setValue(int(std::clamp(p, 0.0, 1.0) * 1000));
        }
        if (dlg.wasCanceled())
            cancel = true;
    });
    watcher.setFuture(QtConcurrent::run([&] { task(progress, cancel); }));
    timer.start();
    dlg.setValue(0);
    if (!watcher.isFinished())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    timer.stop();
    return !cancel.load();
}

// ---------------------------------------------------------------------------
// Courbes
// ---------------------------------------------------------------------------

CurveView::CurveView(Mode mode, QWidget *parent) : QWidget(parent), m_mode(mode)
{
    setMinimumHeight(140);
}

void CurveView::setFunction(std::function<double(double)> fn)
{
    m_fn = std::move(fn);
    update();
}

void CurveView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(34, 8, -8, -20);
    QPainterPath bg;
    bg.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    p.fillPath(bg, theme::surface);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.8);
    p.setFont(f);
    QColor grid = theme::border;

    if (m_mode == Mode::Frequency) {
        const double fMin = 20, fMax = 20000, dbRange = 24;
        auto xOf = [&](double fr) { return r.left() + std::log(fr / fMin) / std::log(fMax / fMin) * r.width(); };
        auto yOf = [&](double db) { return r.center().y() - std::clamp(db, -dbRange, dbRange) / dbRange * r.height() / 2; };
        for (double fr : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
            p.setPen(grid);
            p.drawLine(QPointF(xOf(fr), r.top()), QPointF(xOf(fr), r.bottom()));
            p.setPen(theme::textMuted);
            p.drawText(QRectF(xOf(fr) - 30, r.bottom() + 2, 60, 16), Qt::AlignCenter,
                       fr >= 1000 ? QStringLiteral("%1k").arg(fr / 1000) : QString::number(fr));
        }
        for (double db : {-18.0, -12.0, -6.0, 0.0, 6.0, 12.0, 18.0}) {
            p.setPen(db == 0 ? theme::textMuted : grid);
            p.drawLine(QPointF(r.left(), yOf(db)), QPointF(r.right(), yOf(db)));
            p.setPen(theme::textMuted);
            p.drawText(QRectF(0, yOf(db) - 8, 30, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(db));
        }
        if (!m_fn)
            return;
        QPainterPath path;
        for (int i = 0; i <= int(r.width()); ++i) {
            const double fr = fMin * std::pow(fMax / fMin, i / r.width());
            const QPointF pt(r.left() + i, yOf(m_fn(fr)));
            i == 0 ? path.moveTo(pt) : path.lineTo(pt);
        }
        QPainterPath fill = path;
        fill.lineTo(r.right(), yOf(0));
        fill.lineTo(r.left(), yOf(0));
        fill.closeSubpath();
        QColor a = theme::accent;
        a.setAlpha(50);
        p.fillPath(fill, a);
        p.setPen(QPen(theme::accent, 2));
        p.drawPath(path);
    } else {
        const double lo = -60, hi = 0;
        auto xOf = [&](double db) { return r.left() + (db - lo) / (hi - lo) * r.width(); };
        auto yOf = [&](double db) { return r.bottom() - (std::clamp(db, lo, hi + 12) - lo) / (hi - lo) * r.height(); };
        for (double db = lo; db <= hi; db += 12) {
            p.setPen(grid);
            p.drawLine(QPointF(xOf(db), r.top()), QPointF(xOf(db), r.bottom()));
            p.drawLine(QPointF(r.left(), yOf(db)), QPointF(r.right(), yOf(db)));
            p.setPen(theme::textMuted);
            p.drawText(QRectF(xOf(db) - 20, r.bottom() + 2, 40, 16), Qt::AlignCenter, QString::number(db));
            p.drawText(QRectF(0, yOf(db) - 8, 30, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(db));
        }
        p.setPen(QPen(theme::textMuted, 1, Qt::DashLine));
        p.drawLine(QPointF(xOf(lo), yOf(lo)), QPointF(xOf(hi), yOf(hi)));
        if (!m_fn)
            return;
        QPainterPath path;
        for (int i = 0; i <= int(r.width()); ++i) {
            const double in = lo + (hi - lo) * i / r.width();
            const QPointF pt(r.left() + i, yOf(m_fn(in)));
            i == 0 ? path.moveTo(pt) : path.lineTo(pt);
        }
        p.setPen(QPen(theme::accent, 2));
        p.drawPath(path);
    }
}

// ---------------------------------------------------------------------------
// Effets
// ---------------------------------------------------------------------------

namespace {

bool isLogParam(const fx::Param &p)
{
    return p.min > 0 && p.max / p.min >= 100;
}

QString settingsKey(const fx::Effect &e)
{
    return QStringLiteral("audio/fx/") + e.id;
}

} // namespace

fx::Values EffectDialog::lastValues(const fx::Effect &effect)
{
    fx::Values v = fx::defaults(effect);
    const QVariantMap saved = QSettings().value(settingsKey(effect)).toMap();
    for (auto it = saved.begin(); it != saved.end(); ++it)
        if (v.contains(it.key()))
            v.insert(it.key(), it.value());
    return v;
}

EffectDialog::EffectDialog(const fx::Effect &effect, const Buffer &previewSource, const fx::Context &context,
                           AudioEngine *engine, dsp::NoiseProfile *noiseProfile, std::function<Buffer()> noiseSelection,
                           QWidget *parent)
    : QDialog(parent), m_effect(effect), m_previewSource(previewSource), m_context(context), m_engine(engine),
      m_profile(noiseProfile), m_noiseSelection(std::move(noiseSelection))
{
    setWindowTitle(effect.name);
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);
    auto *title = ui::label(effect.name, "SectionTitle");
    root->addWidget(title);
    auto *desc = ui::label(effect.description, "Muted");
    desc->setWordWrap(true);
    root->addWidget(desc);

    if (!effect.presets.isEmpty()) {
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(tr("Préréglage")));
        auto *presets = new QComboBox;
        presets->addItem(tr("Choisir…"));
        for (const fx::Preset &p : effect.presets)
            presets->addItem(p.name);
        row->addWidget(presets, 1);
        root->addLayout(row);
        connect(presets, &QComboBox::activated, this, [this, presets](int i) {
            if (i <= 0)
                return;
            fx::Values v = values();
            const fx::Values &pv = m_effect.presets[i - 1].values;
            for (auto it = pv.begin(); it != pv.end(); ++it)
                v.insert(it.key(), it.value());
            setValues(v);
            presets->setCurrentIndex(0);
        });
    }

    const QString id = effect.id;
    if (id == "graphiceq" || id == "filter" || id == "basstreble")
        m_curve = new CurveView(CurveView::Mode::Frequency);
    else if (id == "compressor" || id == "limiter" || id == "gate")
        m_curve = new CurveView(CurveView::Mode::Transfer);
    if (m_curve)
        root->addWidget(m_curve);

    QWidget *paramsBox = new QWidget;
    if (id == "graphiceq") {
        // Égaliseur graphique : curseurs verticaux côte à côte.
        auto *row = new QHBoxLayout(paramsBox);
        row->setSpacing(6);
        for (const fx::Param &p : effect.params) {
            auto *col = new QVBoxLayout;
            auto *value = new QLabel;
            value->setAlignment(Qt::AlignCenter);
            value->setObjectName(QStringLiteral("Muted"));
            auto *slider = new QSlider(Qt::Vertical);
            slider->setRange(int(p.min * 10), int(p.max * 10));
            slider->setMinimumHeight(150);
            auto *name = new QLabel(p.label);
            name->setAlignment(Qt::AlignCenter);
            QFont f = name->font();
            f.setPointSizeF(f.pointSizeF() * 0.85);
            name->setFont(f);
            value->setFont(f);
            col->addWidget(value);
            col->addWidget(slider, 1, Qt::AlignHCenter);
            col->addWidget(name);
            row->addLayout(col);
            const QString key = p.key;
            connect(slider, &QSlider::valueChanged, this, [this, value](int v) {
                value->setText(QStringLiteral("%1%2").arg(v > 0 ? "+" : "").arg(v / 10.0, 0, 'f', 1));
                refreshCurve();
            });
            m_getters.insert(key, [slider] { return QVariant(slider->value() / 10.0); });
            m_setters.insert(key, [slider, value](const QVariant &v) {
                slider->setValue(int(std::lround(v.toDouble() * 10)));
                value->setText(QStringLiteral("%1%2").arg(slider->value() > 0 ? "+" : "").arg(slider->value() / 10.0, 0, 'f', 1));
            });
        }
    } else {
        auto *form = new QFormLayout(paramsBox);
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        form->setHorizontalSpacing(14);
        for (const fx::Param &p : effect.params) {
            const QString key = p.key;
            switch (p.kind) {
            case fx::Param::Number: {
                auto *row = new QHBoxLayout;
                auto *slider = new QSlider(Qt::Horizontal);
                slider->setRange(0, 1000);
                auto *spin = new QDoubleSpinBox;
                spin->setRange(p.min, p.max);
                spin->setDecimals(p.decimals);
                spin->setSingleStep(p.decimals == 0 ? 1 : std::pow(10.0, -p.decimals + 1) / 2);
                if (!p.unit.isEmpty())
                    spin->setSuffix(QStringLiteral(" ") + p.unit);
                spin->setMinimumWidth(110);
                row->addWidget(slider, 1);
                row->addWidget(spin);
                const bool log = isLogParam(p);
                const double mn = p.min, mx = p.max;
                auto toSlider = [log, mn, mx](double v) {
                    const double t = log ? std::log(v / mn) / std::log(mx / mn) : (v - mn) / (mx - mn);
                    return int(std::lround(std::clamp(t, 0.0, 1.0) * 1000));
                };
                auto fromSlider = [log, mn, mx](int s) {
                    const double t = s / 1000.0;
                    return log ? mn * std::pow(mx / mn, t) : mn + (mx - mn) * t;
                };
                connect(slider, &QSlider::valueChanged, this, [spin, fromSlider](int s) {
                    const QSignalBlocker b(spin);
                    spin->setValue(fromSlider(s));
                });
                connect(slider, &QSlider::valueChanged, this, &EffectDialog::refreshCurve);
                connect(spin, &QDoubleSpinBox::valueChanged, this, [this, slider, toSlider](double v) {
                    const QSignalBlocker b(slider);
                    slider->setValue(toSlider(v));
                    refreshCurve();
                });
                m_getters.insert(key, [spin] { return QVariant(spin->value()); });
                m_setters.insert(key, [spin, slider, toSlider](const QVariant &v) {
                    const QSignalBlocker b1(spin), b2(slider);
                    spin->setValue(v.toDouble());
                    slider->setValue(toSlider(spin->value()));
                });
                auto *label = new QLabel(p.label);
                if (!p.tip.isEmpty()) {
                    label->setToolTip(p.tip);
                    slider->setToolTip(p.tip);
                }
                form->addRow(label, row);
                break;
            }
            case fx::Param::Choice: {
                auto *combo = new QComboBox;
                combo->addItems(p.choices);
                connect(combo, &QComboBox::currentIndexChanged, this, &EffectDialog::refreshCurve);
                m_getters.insert(key, [combo] { return QVariant(combo->currentIndex()); });
                m_setters.insert(key, [combo](const QVariant &v) { combo->setCurrentIndex(v.toInt()); });
                form->addRow(p.label, combo);
                break;
            }
            case fx::Param::Toggle: {
                auto *check = new QCheckBox(p.label);
                connect(check, &QCheckBox::toggled, this, &EffectDialog::refreshCurve);
                m_getters.insert(key, [check] { return QVariant(check->isChecked()); });
                m_setters.insert(key, [check](const QVariant &v) { check->setChecked(v.toBool()); });
                form->addRow(QString(), check);
                break;
            }
            case fx::Param::Text: {
                auto *edit = new QLineEdit;
                m_getters.insert(key, [edit] { return QVariant(edit->text()); });
                m_setters.insert(key, [edit](const QVariant &v) { edit->setText(v.toString()); });
                form->addRow(p.label, edit);
                break;
            }
            }
        }
    }
    root->addWidget(paramsBox);

    if (effect.needsNoiseProfile) {
        auto *box = new QFrame;
        box->setObjectName(QStringLiteral("WarningBox"));
        auto *row = new QHBoxLayout(box);
        m_profileStatus = new QLabel;
        m_profileStatus->setWordWrap(true);
        auto *take = ui::button(tr("Prendre le profil de bruit"), QStringLiteral("audio-wand"));
        row->addWidget(m_profileStatus, 1);
        row->addWidget(take);
        root->addWidget(box);
        auto updateStatus = [this] {
            m_profileStatus->setText(m_profile && m_profile->isValid()
                                         ? tr("Profil de bruit prêt. Sélectionnez maintenant le passage à nettoyer.")
                                         : tr("Aucun profil : sélectionnez d'abord un passage où l'on n'entend que le bruit."));
        };
        updateStatus();
        connect(take, &QPushButton::clicked, this, [this, updateStatus] {
            const Buffer noise = m_noiseSelection ? m_noiseSelection() : Buffer();
            const dsp::NoiseProfile p = dsp::noiseProfile(noise);
            if (!p.isValid()) {
                m_profileStatus->setText(tr("La sélection est trop courte (au moins 0,05 s de bruit seul)."));
                return;
            }
            if (m_profile)
                *m_profile = p;
            m_context.noise = m_profile;
            updateStatus();
            // Comme dans Audacity, prendre le profil ferme la fenêtre : on sélectionne ensuite le passage à traiter.
            reject();
        });
    }

    auto *buttons = new QHBoxLayout;
    auto *previewButton = ui::button(tr("Aperçu"), QStringLiteral("play"));
    previewButton->setToolTip(tr("Écouter les premières secondes avec ces réglages"));
    auto *resetButton = ui::button(tr("Réinitialiser"), QStringLiteral("refresh"));
    buttons->addWidget(previewButton);
    buttons->addWidget(resetButton);
    buttons->addStretch();
    auto *cancel = ui::button(tr("Annuler"));
    auto *apply = ui::button(effect.generator ? tr("Générer") : tr("Appliquer"), QStringLiteral("check"), true);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    root->addLayout(buttons);
    previewButton->setEnabled(engine && AudioEngine::isSupported() && (effect.generator || !previewSource.isEmpty()));
    connect(previewButton, &QPushButton::clicked, this, &EffectDialog::preview);
    connect(resetButton, &QPushButton::clicked, this, [this] { setValues(fx::defaults(m_effect)); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, [this] {
        QSettings().setValue(settingsKey(m_effect), values());
        accept();
    });
    connect(this, &QDialog::finished, this, [this] {
        if (m_engine)
            m_engine->stop();
    });

    setValues(lastValues(effect));
    apply->setDefault(true);
}

fx::Values EffectDialog::values() const
{
    fx::Values v = fx::defaults(m_effect);
    for (auto it = m_getters.begin(); it != m_getters.end(); ++it)
        v.insert(it.key(), it.value()());
    return v;
}

void EffectDialog::setValues(const fx::Values &v)
{
    for (auto it = v.begin(); it != v.end(); ++it)
        if (auto s = m_setters.find(it.key()); s != m_setters.end())
            s.value()(it.value());
    refreshCurve();
}

void EffectDialog::refreshCurve()
{
    if (!m_curve)
        return;
    const fx::Values v = values();
    const QString id = m_effect.id;
    constexpr double rate = 48000;
    if (id == "graphiceq") {
        std::vector<dsp::Biquad> bands;
        for (int i = 0; i < dsp::kGraphicEqCount; ++i)
            bands.push_back(dsp::Biquad::make(dsp::Biquad::Peak, rate, dsp::kGraphicEqBands[i], 1.41,
                                              fx::number(v, QStringLiteral("b%1").arg(i))));
        m_curve->setFunction([bands](double f) {
            double db = 0;
            for (const dsp::Biquad &b : bands)
                db += b.responseDb(rate, f);
            return db;
        });
    } else if (id == "basstreble") {
        const dsp::Biquad lo = dsp::Biquad::make(dsp::Biquad::LowShelf, rate, 250, 0.7071, fx::number(v, "bass"));
        const dsp::Biquad hi = dsp::Biquad::make(dsp::Biquad::HighShelf, rate, 4000, 0.7071, fx::number(v, "treble"));
        const double vol = fx::number(v, "volume");
        m_curve->setFunction([lo, hi, vol](double f) { return lo.responseDb(rate, f) + hi.responseDb(rate, f) + vol; });
    } else if (id == "filter") {
        static const dsp::Biquad::Type types[] = {dsp::Biquad::LowPass, dsp::Biquad::HighPass, dsp::Biquad::BandPass,
                                                  dsp::Biquad::Notch, dsp::Biquad::Peak, dsp::Biquad::LowShelf,
                                                  dsp::Biquad::HighShelf};
        const int t = std::clamp(int(fx::number(v, "type")), 0, 6);
        const int stages = t <= 2 ? int(fx::number(v, "slope")) + 1 : 1;
        const dsp::Biquad b = dsp::Biquad::make(types[t], rate, fx::number(v, "freq"), fx::number(v, "q"), fx::number(v, "gain"));
        m_curve->setFunction([b, stages](double f) { return stages * b.responseDb(rate, f); });
    } else if (id == "compressor") {
        dsp::Compressor c;
        c.thresholdDb = fx::number(v, "threshold");
        c.ratio = fx::number(v, "ratio");
        c.kneeDb = fx::number(v, "knee");
        double makeup = fx::number(v, "makeup");
        if (v.value("auto").toBool())
            makeup += -dsp::compressorCurve(c, 0) / 2;
        m_curve->setFunction([c, makeup](double in) { return in + dsp::compressorCurve(c, in) + makeup; });
    } else if (id == "limiter") {
        const double input = fx::number(v, "input"), ceiling = fx::number(v, "ceiling");
        m_curve->setFunction([input, ceiling](double in) { return std::min(in + input, ceiling); });
    } else if (id == "gate") {
        const double thr = fx::number(v, "threshold"), red = fx::number(v, "reduction");
        m_curve->setFunction([thr, red](double in) { return in < thr ? in - red : in; });
    }
}

void EffectDialog::preview()
{
    if (!m_engine)
        return;
    if (m_engine->isPlaying()) {
        m_engine->stop();
        return;
    }
    fx::Context ctx = m_context;
    if (m_effect.generator)
        ctx.selectionFrames = std::min<qint64>(ctx.selectionFrames > 0 ? ctx.selectionFrames : qint64(5.0 * ctx.rate),
                                               qint64(6.0 * ctx.rate));
    Buffer out;
    const fx::Values v = values();
    const Buffer src = m_previewSource;
    const fx::Effect &e = m_effect;
    runBusy(this, tr("Calcul de l'aperçu…"), [&](std::atomic<double> &, std::atomic<bool> &) {
        out = e.apply(src, v, ctx);
        out.rate = ctx.rate;
    });
    if (!out.isEmpty())
        m_engine->playBuffer(out);
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

ExportDialog::ExportDialog(bool hasSelection, bool hasLabels, double projectSeconds, int projectRate, QWidget *parent)
    : QDialog(parent), m_seconds(projectSeconds), m_projectRate(projectRate)
{
    setWindowTitle(tr("Exporter l'audio"));
    setMinimumWidth(560);
    QSettings st;
    auto *root = new QVBoxLayout(this);
    root->addWidget(ui::label(tr("Exporter l'audio"), "SectionTitle"));
    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    m_format = new QComboBox;
    for (const io::Format &f : io::formats())
        m_format->addItem(f.label, f.id);
    m_format->setCurrentIndex(std::max(0, m_format->findData(st.value("audio/export/format", "mp3"))));
    form->addRow(tr("Format"), m_format);

    m_bitrate = new QComboBox;
    form->addRow(tr("Débit"), m_bitrate);

    m_rate = new QComboBox;
    m_rate->addItem(tr("Comme le projet (%1 Hz)").arg(projectRate), 0);
    for (int r : {8000, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 192000})
        m_rate->addItem(QStringLiteral("%1 Hz").arg(r), r);
    form->addRow(tr("Fréquence d'échantillonnage"), m_rate);

    m_channels = new QComboBox;
    m_channels->addItem(tr("Stéréo"), 2);
    m_channels->addItem(tr("Mono (mixage des canaux)"), 1);
    form->addRow(tr("Canaux"), m_channels);

    m_range = new QComboBox;
    m_range->addItem(tr("Tout le projet"), 0);
    if (hasSelection)
        m_range->addItem(tr("La sélection seulement"), 1);
    if (hasLabels)
        m_range->addItem(tr("Un fichier par marqueur (régions)"), 2);
    if (hasSelection)
        m_range->setCurrentIndex(1);
    form->addRow(tr("Plage"), m_range);
    root->addLayout(form);

    auto *tags = new QGroupBox(tr("Métadonnées"));
    auto *tagForm = new QFormLayout(tags);
    const std::pair<const char *, QString> fields[] = {{"title", tr("Titre")},   {"artist", tr("Artiste")},
                                                       {"album", tr("Album")},   {"year", tr("Année")},
                                                       {"track", tr("N° de piste")}, {"genre", tr("Genre")},
                                                       {"comment", tr("Commentaire")}};
    for (const auto &[key, label] : fields) {
        auto *e = new QLineEdit;
        if (QLatin1String(key) == QLatin1String("artist") || QLatin1String(key) == QLatin1String("album") ||
            QLatin1String(key) == QLatin1String("genre"))
            e->setText(st.value(QStringLiteral("audio/export/") + key).toString());
        m_tags.insert(QLatin1String(key), e);
        tagForm->addRow(label, e);
    }
    root->addWidget(tags);

    auto *pathRow = new QHBoxLayout;
    m_path = new QLineEdit;
    const QString dir = st.value("audio/export/dir", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
    m_path->setText(QDir(dir).filePath(tr("mon-son") + ".mp3"));
    auto *browse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    pathRow->addWidget(m_path, 1);
    pathRow->addWidget(browse);
    root->addWidget(ui::label(tr("Fichier de destination"), "Muted"));
    root->addLayout(pathRow);
    m_estimate = ui::label(QString(), "Muted");
    root->addWidget(m_estimate);

    auto *box = new QDialogButtonBox;
    auto *ok = box->addButton(tr("Exporter"), QDialogButtonBox::AcceptRole);
    ok->setProperty("primary", true);
    ok->setIcon(icons::icon(QStringLiteral("download"), Qt::white));
    box->addButton(tr("Annuler"), QDialogButtonBox::RejectRole);
    root->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (m_path->text().trimmed().isEmpty())
            return;
        QSettings s;
        s.setValue("audio/export/format", m_format->currentData());
        s.setValue("audio/export/dir", QFileInfo(m_path->text()).absolutePath());
        s.setValue("audio/export/bitrate", m_bitrate->currentData());
        for (const char *k : {"artist", "album", "genre"})
            s.setValue(QStringLiteral("audio/export/") + k, m_tags.value(QLatin1String(k))->text());
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(browse, &QPushButton::clicked, this, [this] {
        const io::Format *f = io::format(m_format->currentData().toString());
        const QString ext = f ? f->extension : QStringLiteral("wav");
        const QString path = QFileDialog::getSaveFileName(this, tr("Exporter sous"), m_path->text(),
                                                          tr("Fichier %1 (*.%2)").arg(ext.toUpper(), ext));
        if (!path.isEmpty())
            m_path->setText(path);
        updateFormat();
    });
    connect(m_format, &QComboBox::currentIndexChanged, this, &ExportDialog::updateFormat);
    connect(m_bitrate, &QComboBox::currentIndexChanged, this, &ExportDialog::updateEstimate);
    connect(m_rate, &QComboBox::currentIndexChanged, this, &ExportDialog::updateEstimate);
    connect(m_channels, &QComboBox::currentIndexChanged, this, &ExportDialog::updateEstimate);
    updateFormat();
}

void ExportDialog::updateFormat()
{
    const io::Format *f = io::format(m_format->currentData().toString());
    if (!f)
        return;
    {
        const QSignalBlocker b(m_bitrate);
        m_bitrate->clear();
        if (f->hasBitrate) {
            for (int kbps : f->bitrates)
                m_bitrate->addItem(QStringLiteral("%1 kb/s").arg(kbps), kbps);
            const int saved = QSettings().value("audio/export/bitrate", f->defaultBitrate).toInt();
            const int idx = m_bitrate->findData(f->bitrates.contains(saved) ? saved : f->defaultBitrate);
            m_bitrate->setCurrentIndex(std::max(0, idx));
        } else {
            m_bitrate->addItem(tr("Sans perte"), 0);
        }
        m_bitrate->setEnabled(f->hasBitrate);
    }
    QFileInfo fi(m_path->text());
    m_path->setText(QDir(fi.absolutePath()).filePath(fi.completeBaseName() + '.' + f->extension));
    updateEstimate();
}

void ExportDialog::updateEstimate()
{
    const io::Format *f = io::format(m_format->currentData().toString());
    if (!f)
        return;
    const int rate = m_rate->currentData().toInt() > 0 ? m_rate->currentData().toInt() : m_projectRate;
    const int ch = m_channels->currentData().toInt();
    double bytesPerSecond;
    if (f->hasBitrate)
        bytesPerSecond = m_bitrate->currentData().toInt() * 1000.0 / 8;
    else if (f->id == "flac")
        bytesPerSecond = rate * ch * 2 * 0.6;
    else
        bytesPerSecond = rate * ch * (f->id == "wav24" ? 3 : (f->id == "wav32f" ? 4 : 2));
    m_estimate->setText(tr("Taille estimée pour tout le projet (%1) : %2")
                            .arg(formatTime(m_seconds, 0), fmt::size(qint64(bytesPerSecond * m_seconds))));
}

ExportRequest ExportDialog::request() const
{
    ExportRequest r;
    r.options.format = m_format->currentData().toString();
    r.options.bitrateKbps = m_bitrate->currentData().toInt();
    r.options.sampleRate = m_rate->currentData().toInt();
    r.options.channels = m_channels->currentData().toInt();
    r.options.title = m_tags.value("title")->text();
    r.options.artist = m_tags.value("artist")->text();
    r.options.album = m_tags.value("album")->text();
    r.options.year = m_tags.value("year")->text();
    r.options.track = m_tags.value("track")->text();
    r.options.genre = m_tags.value("genre")->text();
    r.options.comment = m_tags.value("comment")->text();
    r.path = m_path->text().trimmed();
    r.selectionOnly = m_range->currentData().toInt() == 1;
    r.perLabel = m_range->currentData().toInt() == 2;
    return r;
}

// ---------------------------------------------------------------------------
// Spectre
// ---------------------------------------------------------------------------

namespace {

QString noteName(double freq)
{
    if (freq <= 0)
        return {};
    static const char *names[] = {"Do", "Do#", "Ré", "Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"};
    const double midi = 69 + 12 * std::log2(freq / 440.0);
    const int n = int(std::lround(midi));
    const int cents = int(std::lround((midi - n) * 100));
    return QStringLiteral("%1%2 %3%4 c").arg(QString::fromUtf8(names[((n % 12) + 12) % 12])).arg(n / 12 - 1)
        .arg(cents >= 0 ? "+" : "").arg(cents);
}

class SpectrumPlot : public QWidget
{
public:
    SpectrumPlot(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMouseTracking(true);
        setMinimumSize(640, 320);
    }
    void setData(std::vector<float> db, int rate, bool log)
    {
        m_db = std::move(db);
        m_rate = rate;
        m_log = log;
        update();
    }

protected:
    QRectF plotRect() const { return QRectF(rect()).adjusted(46, 12, -12, -26); }
    double freqAt(double x) const
    {
        const QRectF r = plotRect();
        const double t = std::clamp((x - r.left()) / r.width(), 0.0, 1.0);
        const double fMax = m_rate / 2.0;
        return m_log ? 20 * std::pow(fMax / 20, t) : t * fMax;
    }
    double xOf(double f) const
    {
        const QRectF r = plotRect();
        const double fMax = m_rate / 2.0;
        const double t = m_log ? std::log(std::max(f, 20.0) / 20) / std::log(fMax / 20) : f / fMax;
        return r.left() + t * r.width();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        m_mouse = e->position();
        update();
    }
    void leaveEvent(QEvent *) override
    {
        m_mouse = QPointF(-1, -1);
        update();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), theme::surface);
        const QRectF r = plotRect();
        const double dbMin = -100, dbMax = 0;
        auto yOf = [&](double db) { return r.bottom() - (std::clamp(db, dbMin, dbMax) - dbMin) / (dbMax - dbMin) * r.height(); };
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 0.8);
        p.setFont(f);
        for (double db = dbMin; db <= dbMax; db += 10) {
            p.setPen(theme::border);
            p.drawLine(QPointF(r.left(), yOf(db)), QPointF(r.right(), yOf(db)));
            p.setPen(theme::textMuted);
            p.drawText(QRectF(0, yOf(db) - 8, 40, 16), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 dB").arg(db));
        }
        const std::vector<double> ticks = m_log ? std::vector<double>{50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000}
                                                : std::vector<double>{2000, 4000, 6000, 8000, 10000, 12000, 14000, 16000, 18000, 20000};
        for (double fr : ticks) {
            if (fr > m_rate / 2.0)
                continue;
            p.setPen(theme::border);
            p.drawLine(QPointF(xOf(fr), r.top()), QPointF(xOf(fr), r.bottom()));
            p.setPen(theme::textMuted);
            p.drawText(QRectF(xOf(fr) - 30, r.bottom() + 4, 60, 16), Qt::AlignCenter,
                       fr >= 1000 ? QStringLiteral("%1 kHz").arg(fr / 1000) : QStringLiteral("%1 Hz").arg(fr));
        }
        if (m_db.size() < 2)
            return;
        const double binHz = m_rate / 2.0 / double(m_db.size() - 1);
        QPainterPath path;
        bool started = false;
        // Un point par pixel (maximum des cases couvertes) : lisible même avec de grandes FFT.
        for (int x = 0; x <= int(r.width()); ++x) {
            const double f0 = freqAt(r.left() + x), f1 = freqAt(r.left() + x + 1);
            size_t k0 = size_t(std::max(1.0, std::floor(f0 / binHz)));
            size_t k1 = size_t(std::max(double(k0), std::ceil(f1 / binHz)));
            k1 = std::min(k1, m_db.size() - 1);
            k0 = std::min(k0, k1);
            float v = -200;
            for (size_t k = k0; k <= k1; ++k)
                v = std::max(v, m_db[k]);
            const QPointF pt(r.left() + x, yOf(v));
            started ? path.lineTo(pt) : path.moveTo(pt);
            started = true;
        }
        QPainterPath fill = path;
        fill.lineTo(r.right(), r.bottom());
        fill.lineTo(r.left(), r.bottom());
        fill.closeSubpath();
        QLinearGradient g(r.topLeft(), r.bottomLeft());
        QColor a = theme::accent, b = theme::accentAlt;
        a.setAlpha(140);
        b.setAlpha(20);
        g.setColorAt(0, a);
        g.setColorAt(1, b);
        p.fillPath(fill, g);
        p.setPen(QPen(theme::accent.lighter(130), 1.5));
        p.drawPath(path);

        if (r.contains(m_mouse)) {
            const double fr = freqAt(m_mouse.x());
            const size_t k = std::min(m_db.size() - 1, size_t(std::lround(fr / binHz)));
            p.setPen(QPen(theme::text, 1, Qt::DashLine));
            p.drawLine(QPointF(m_mouse.x(), r.top()), QPointF(m_mouse.x(), r.bottom()));
            const QString text = tr("%1 Hz · %2 dB · %3").arg(QLocale().toString(fr, 'f', 0))
                                     .arg(QLocale().toString(m_db[k], 'f', 1)).arg(noteName(fr));
            const QRectF box(std::min(m_mouse.x() + 10, r.right() - 230), r.top() + 6, 220, 22);
            p.setPen(Qt::NoPen);
            p.setBrush(theme::surfaceRaised);
            p.drawRoundedRect(box, 6, 6);
            p.setPen(theme::text);
            p.drawText(box, Qt::AlignCenter, text);
        }
    }

private:
    std::vector<float> m_db;
    int m_rate = 44100;
    bool m_log = true;
    QPointF m_mouse{-1, -1};
};

} // namespace

SpectrumDialog::SpectrumDialog(const Buffer &b, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Spectre de fréquences"));
    auto *root = new QVBoxLayout(this);
    root->addWidget(ui::label(tr("Spectre de fréquences"), "SectionTitle"));
    auto *controls = new QHBoxLayout;
    auto *size = new QComboBox;
    for (int n : {512, 1024, 2048, 4096, 8192, 16384, 32768})
        size->addItem(tr("FFT %1 points").arg(n), n);
    size->setCurrentIndex(4);
    auto *axis = new QComboBox;
    axis->addItem(tr("Fréquences logarithmiques"));
    axis->addItem(tr("Fréquences linéaires"));
    controls->addWidget(size);
    controls->addWidget(axis);
    controls->addStretch();
    controls->addWidget(ui::label(tr("Durée analysée : %1").arg(formatTime(b.seconds(), 2)), "Muted"));
    root->addLayout(controls);
    auto *plot = new SpectrumPlot;
    root->addWidget(plot, 1);
    auto *closeRow = new QHBoxLayout;
    closeRow->addStretch();
    auto *close = ui::button(tr("Fermer"));
    closeRow->addWidget(close);
    root->addLayout(closeRow);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    auto recompute = [plot, size, axis, b] {
        plot->setData(dsp::spectrum(b, size->currentData().toInt()), b.rate, axis->currentIndex() == 0);
    };
    connect(size, &QComboBox::currentIndexChanged, this, recompute);
    connect(axis, &QComboBox::currentIndexChanged, this, recompute);
    recompute();
    resize(820, 480);
}

// ---------------------------------------------------------------------------
// Statistiques
// ---------------------------------------------------------------------------

StatsDialog::StatsDialog(const Buffer &b, const QString &scope, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Mesures du son"));
    auto *root = new QVBoxLayout(this);
    root->addWidget(ui::label(tr("Mesures du son"), "SectionTitle"));
    root->addWidget(ui::label(scope, "Muted"));
    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    auto db = [](double g) { return g <= 0 ? QStringLiteral("−∞ dB") : QStringLiteral("%1 dB").arg(QLocale().toString(dsp::gainToDb(g), 'f', 2)); };
    const double lufs = dsp::integratedLoudness(b);
    form->addRow(tr("Durée"), new QLabel(formatTime(b.seconds(), 3)));
    form->addRow(tr("Canaux"), new QLabel(b.channels() > 1 ? tr("Stéréo") : tr("Mono")));
    form->addRow(tr("Crête"), new QLabel(db(dsp::peak(b)) + QStringLiteral(" FS")));
    form->addRow(tr("Niveau moyen (RMS)"), new QLabel(db(dsp::rms(b)) + QStringLiteral(" FS")));
    form->addRow(tr("Sonie intégrée"),
                 new QLabel(lufs <= dsp::kMinDb + 1 ? tr("trop court ou silencieux")
                                                    : QStringLiteral("%1 LUFS").arg(QLocale().toString(lufs, 'f', 1))));
    form->addRow(tr("Composante continue"), new QLabel(QStringLiteral("%1 %").arg(QLocale().toString(dsp::dcOffset(b) * 100, 'f', 3))));
    const qint64 clipped = dsp::clippedSamples(b);
    auto *clip = new QLabel(clipped ? tr("%n échantillon(s) saturé(s)", nullptr, int(std::min<qint64>(clipped, INT_MAX)))
                                    : tr("Aucun écrêtage"));
    clip->setStyleSheet(QStringLiteral("color:%1;").arg((clipped ? theme::danger : theme::success).name()));
    form->addRow(tr("Écrêtage"), clip);
    root->addLayout(form);
    auto *hint = ui::label(tr("Repères : −14 LUFS pour YouTube et Spotify, −16 LUFS pour les podcasts, −23 LUFS pour la télévision."),
                           "Muted");
    hint->setWordWrap(true);
    root->addWidget(hint);
    auto *closeRow = new QHBoxLayout;
    closeRow->addStretch();
    auto *close = ui::button(tr("Fermer"));
    closeRow->addWidget(close);
    root->addLayout(closeRow);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
}

// ---------------------------------------------------------------------------
// Marqueurs
// ---------------------------------------------------------------------------

LabelsDialog::LabelsDialog(const std::vector<Label> &labels, int rate, QWidget *parent) : QDialog(parent), m_rate(rate)
{
    setWindowTitle(tr("Marqueurs"));
    auto *root = new QVBoxLayout(this);
    root->addWidget(ui::label(tr("Marqueurs"), "SectionTitle"));
    root->addWidget(ui::label(tr("Double-cliquez pour modifier un nom ou un temps (ex. 1:23.5)."), "Muted"));
    m_table = new QTableWidget(int(labels.size()), 3);
    m_table->setHorizontalHeaderLabels({tr("Nom"), tr("Début"), tr("Fin")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (size_t i = 0; i < labels.size(); ++i) {
        m_table->setItem(int(i), 0, new QTableWidgetItem(labels[i].text));
        m_table->setItem(int(i), 1, new QTableWidgetItem(formatTime(double(labels[i].start) / rate)));
        m_table->setItem(int(i), 2, new QTableWidgetItem(formatTime(double(labels[i].end) / rate)));
    }
    root->addWidget(m_table, 1);
    auto *row = new QHBoxLayout;
    auto *remove = ui::button(tr("Supprimer"), QStringLiteral("trash"));
    auto *jump = ui::button(tr("Aller au marqueur"), QStringLiteral("arrow-right"));
    row->addWidget(remove);
    row->addWidget(jump);
    row->addStretch();
    auto *box = new QDialogButtonBox;
    box->addButton(tr("Valider"), QDialogButtonBox::AcceptRole)->setProperty("primary", true);
    box->addButton(tr("Annuler"), QDialogButtonBox::RejectRole);
    row->addWidget(box);
    root->addLayout(row);
    connect(remove, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r >= 0)
            m_table->removeRow(r);
    });
    connect(jump, &QPushButton::clicked, this, [this] {
        m_jump = m_table->currentRow();
        if (m_jump >= 0)
            accept();
    });
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(520, 380);
}

std::vector<Label> LabelsDialog::labels() const
{
    std::vector<Label> out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        Label l;
        l.text = m_table->item(r, 0) ? m_table->item(r, 0)->text() : QString();
        const double a = m_table->item(r, 1) ? parseTime(m_table->item(r, 1)->text()) : 0;
        const double b = m_table->item(r, 2) ? parseTime(m_table->item(r, 2)->text()) : 0;
        l.start = qint64(std::llround(std::max(0.0, a) * m_rate));
        l.end = std::max(l.start, qint64(std::llround(std::max(0.0, b) * m_rate)));
        out.push_back(l);
    }
    std::sort(out.begin(), out.end(), [](const Label &x, const Label &y) { return x.start < y.start; });
    return out;
}

// ---------------------------------------------------------------------------
// Préférences
// ---------------------------------------------------------------------------

namespace prefs {
int defaultRate()
{
    return QSettings().value("audio/defaultRate", 44100).toInt();
}
int recordChannels()
{
    return QSettings().value("audio/recordChannels", 2).toInt();
}
bool playOthersWhileRecording()
{
    return QSettings().value("audio/overdub", true).toBool();
}
} // namespace prefs

AudioSettingsDialog::AudioSettingsDialog(AudioEngine *engine, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Réglages audio"));
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->addWidget(ui::label(tr("Réglages audio"), "SectionTitle"));
    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    auto *out = new QComboBox;
    out->addItem(tr("Sortie par défaut du système"), QByteArray());
    for (const AudioEngine::Device &d : AudioEngine::outputDevices())
        out->addItem(d.name + (d.isDefault ? tr(" (par défaut)") : QString()), d.id);
    out->setCurrentIndex(std::max(0, out->findData(engine->outputDevice())));
    auto *in = new QComboBox;
    in->addItem(tr("Entrée par défaut du système"), QByteArray());
    for (const AudioEngine::Device &d : AudioEngine::inputDevices())
        in->addItem(d.name + (d.isDefault ? tr(" (par défaut)") : QString()), d.id);
    in->setCurrentIndex(std::max(0, in->findData(engine->inputDevice())));
    auto *channels = new QComboBox;
    channels->addItem(tr("Mono (1 canal)"), 1);
    channels->addItem(tr("Stéréo (2 canaux)"), 2);
    channels->setCurrentIndex(prefs::recordChannels() == 1 ? 0 : 1);
    auto *rate = new QComboBox;
    for (int r : {22050, 32000, 44100, 48000, 88200, 96000})
        rate->addItem(QStringLiteral("%1 Hz").arg(r), r);
    rate->setCurrentIndex(std::max(0, rate->findData(prefs::defaultRate())));
    auto *overdub = new QCheckBox(tr("Écouter les autres pistes pendant l'enregistrement (re-recording)"));
    overdub->setChecked(prefs::playOthersWhileRecording());
    form->addRow(tr("Lecture"), out);
    form->addRow(tr("Enregistrement"), in);
    form->addRow(tr("Canaux enregistrés"), channels);
    form->addRow(tr("Fréquence des nouveaux projets"), rate);
    form->addRow(QString(), overdub);
    root->addLayout(form);
    if (!AudioEngine::isSupported()) {
        auto *warn = ui::label(tr("Cette version a été compilée sans Qt Multimedia : lecture et enregistrement indisponibles."), "Muted");
        warn->setWordWrap(true);
        root->addWidget(warn);
    }
    auto *box = new QDialogButtonBox;
    box->addButton(tr("Valider"), QDialogButtonBox::AcceptRole)->setProperty("primary", true);
    box->addButton(tr("Annuler"), QDialogButtonBox::RejectRole);
    root->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, this, [=] {
        engine->setOutputDevice(out->currentData().toByteArray());
        engine->setInputDevice(in->currentData().toByteArray());
        QSettings st;
        st.setValue("audio/recordChannels", channels->currentData());
        st.setValue("audio/defaultRate", rate->currentData());
        st.setValue("audio/overdub", overdub->isChecked());
        accept();
    });
}

} // namespace mt::audio
