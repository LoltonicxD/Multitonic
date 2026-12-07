#include "tools/studio/StudioSettingsDialog.h"
#include "tools/studio/StudioDialogs.h"

#include "core/Ui.h"
#include "tools/studio/OutputArgs.h"
#include "tools/studio/Platform.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QUrl>

#ifdef MULTITONIC_HAS_AUDIO
#include <QAudioDevice>
#include <QMediaDevices>
#endif

namespace mt::studio {

namespace {

QWidget *scrollPage(QWidget *content)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);
    return scroll;
}

void selectData(QComboBox *c, const QVariant &v)
{
    const int i = c->findData(v);
    if (i >= 0)
        c->setCurrentIndex(i);
}

QSize parseSize(const QString &text, const QSize &fallback)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)\\s*[x×]\\s*(\\d+)"));
    const auto m = re.match(text);
    if (!m.hasMatch())
        return fallback;
    const QSize s(m.captured(1).toInt(), m.captured(2).toInt());
    return (s.width() >= 16 && s.height() >= 16 && s.width() <= 8192 && s.height() <= 8192) ? s : fallback;
}

QString sizeText(const QSize &s)
{
    return QStringLiteral("%1x%2").arg(s.width()).arg(s.height());
}

QComboBox *resolutionCombo(const QSize &current)
{
    auto *c = new QComboBox;
    c->setEditable(true);
    for (const QSize &s : commonResolutions())
        c->addItem(sizeText(s));
    c->setCurrentText(sizeText(current));
    return c;
}

} // namespace

// ===========================================================================
// EncoderForm
// ===========================================================================
EncoderForm::EncoderForm(bool streaming, QWidget *parent) : QWidget(parent), m_streaming(streaming)
{
    auto *f = new QFormLayout(this);
    f->setContentsMargins(0, 0, 0, 0);
    m_encoder = new QComboBox;
    for (const EncoderInfo &e : streaming ? EncoderCatalog::forStreaming() : EncoderCatalog::all())
        m_encoder->addItem(e.label, e.id);
    m_rc = new QComboBox;
    m_bitrate = new QSpinBox;
    m_bitrate->setRange(200, 200000);
    m_bitrate->setSingleStep(500);
    m_bitrate->setSuffix(QStringLiteral(" kb/s"));
    m_maxBitrate = new QSpinBox;
    m_maxBitrate->setRange(0, 300000);
    m_maxBitrate->setSingleStep(500);
    m_maxBitrate->setSuffix(QStringLiteral(" kb/s"));
    m_maxBitrate->setSpecialValueText(tr("Auto (1,5 × débit)"));
    m_quality = new QSpinBox;
    m_keyframe = new QSpinBox;
    m_keyframe->setRange(0, 20);
    m_keyframe->setSuffix(QStringLiteral(" s"));
    m_keyframe->setSpecialValueText(tr("Automatique"));
    m_preset = new QComboBox;
    m_profile = new QComboBox;
    m_tune = new QComboBox;
    m_bframes = new QSpinBox;
    m_bframes->setRange(0, 16);
    m_psycho = new QCheckBox(tr("Optimisation psychovisuelle / AQ"));
    m_custom = new QLineEdit;
    m_custom->setPlaceholderText(tr("Options FFmpeg supplémentaires, ex. -rc-lookahead 20"));
    m_qualityLabel = new QLabel(tr("Qualité"));
    m_bitrateLabel = new QLabel(tr("Débit vidéo"));
    m_maxLabel = new QLabel(tr("Débit maximal"));

    f->addRow(tr("Encodeur"), m_encoder);
    f->addRow(tr("Contrôle du débit"), m_rc);
    f->addRow(m_bitrateLabel, m_bitrate);
    f->addRow(m_maxLabel, m_maxBitrate);
    f->addRow(m_qualityLabel, m_quality);
    f->addRow(tr("Intervalle d'images clés"), m_keyframe);
    f->addRow(tr("Préréglage"), m_preset);
    f->addRow(tr("Profil"), m_profile);
    f->addRow(tr("Réglage fin (tune)"), m_tune);
    f->addRow(tr("Images B"), m_bframes);
    f->addRow(m_psycho);
    f->addRow(tr("Options avancées"), m_custom);

    connect(m_encoder, qOverload<int>(&QComboBox::currentIndexChanged), this, &EncoderForm::encoderChanged);
    connect(m_rc, qOverload<int>(&QComboBox::currentIndexChanged), this, &EncoderForm::rateControlChanged);
    refreshAvailability();
}

void EncoderForm::refreshAvailability()
{
    auto *model = qobject_cast<QStandardItemModel *>(m_encoder->model());
    for (int i = 0; i < m_encoder->count(); ++i) {
        const QString id = m_encoder->itemData(i).toString();
        const EncoderInfo *e = EncoderCatalog::find(id);
        const bool ok = !EncoderCatalog::probed() || EncoderCatalog::isAvailable(id);
        m_encoder->setItemText(i, e->label + (ok ? QString() : tr(" — indisponible")));
        if (model && model->item(i))
            model->item(i)->setEnabled(ok || id == QLatin1String("x264"));
    }
}

void EncoderForm::encoderChanged()
{
    const EncoderInfo *e = EncoderCatalog::find(m_encoder->currentData().toString());
    if (!e)
        return;
    const QString rc = m_rc->currentData().toString();
    {
        const QSignalBlocker b(m_rc);
        m_rc->clear();
        const QHash<QString, QString> labels{{"CBR", tr("CBR : débit constant (recommandé en direct)")},
                                             {"VBR", tr("VBR : débit variable")},
                                             {"CRF", tr("CRF / CQ : qualité constante")},
                                             {"CQP", tr("CQP : quantification constante")}};
        for (const QString &r : e->rateControls)
            if (!m_streaming || r == QLatin1String("CBR") || r == QLatin1String("VBR"))
                m_rc->addItem(labels.value(r, r), r);
        selectData(m_rc, rc);
    }
    const QString preset = m_preset->currentData().toString();
    m_preset->clear();
    for (const auto &p : e->presets)
        m_preset->addItem(p.second, p.first);
    selectData(m_preset, preset.isEmpty() ? e->defaultPreset : preset);
    if (m_preset->currentIndex() < 0 || m_preset->currentData().toString() != preset)
        selectData(m_preset, m_preset->findData(preset) >= 0 ? preset : e->defaultPreset);
    const QString profile = m_profile->currentData().toString();
    m_profile->clear();
    m_profile->addItem(tr("(par défaut)"), QString());
    for (const QString &p : e->profiles)
        m_profile->addItem(p, p);
    selectData(m_profile, profile);
    m_profile->setEnabled(!e->profiles.isEmpty());
    const QString tune = m_tune->currentData().toString();
    m_tune->clear();
    m_tune->addItem(tr("(aucun)"), QString());
    for (const QString &t : e->tunes)
        m_tune->addItem(t, t);
    selectData(m_tune, tune);
    m_tune->setEnabled(!e->tunes.isEmpty());
    m_quality->setRange(e->qualityMin, e->qualityMax);
    m_bframes->setEnabled(e->family != QLatin1String("svt"));
    rateControlChanged();
}

void EncoderForm::rateControlChanged()
{
    const QString rc = m_rc->currentData().toString();
    const bool bitrate = rc == QLatin1String("CBR") || rc == QLatin1String("VBR");
    m_bitrate->setVisible(bitrate);
    m_bitrateLabel->setVisible(bitrate);
    m_maxBitrate->setVisible(rc == QLatin1String("VBR"));
    m_maxLabel->setVisible(rc == QLatin1String("VBR"));
    m_quality->setVisible(!bitrate);
    m_qualityLabel->setVisible(!bitrate);
    m_qualityLabel->setText(rc == QLatin1String("CQP") ? tr("QP (plus bas = meilleur)") : tr("Qualité (plus bas = meilleur)"));
}

void EncoderForm::load(const EncoderSettings &e)
{
    selectData(m_encoder, e.encoder);
    encoderChanged();
    selectData(m_rc, e.rateControl);
    m_bitrate->setValue(e.bitrateKbps);
    m_maxBitrate->setValue(e.maxBitrateKbps);
    m_quality->setValue(e.quality);
    m_keyframe->setValue(e.keyframeSec);
    if (!e.preset.isEmpty())
        selectData(m_preset, e.preset);
    selectData(m_profile, e.profile);
    selectData(m_tune, e.tune);
    m_bframes->setValue(e.bframes);
    m_psycho->setChecked(e.psychoVisual);
    m_custom->setText(e.customOptions);
    rateControlChanged();
}

EncoderSettings EncoderForm::value() const
{
    EncoderSettings e;
    e.encoder = m_encoder->currentData().toString();
    e.rateControl = m_rc->currentData().toString();
    e.bitrateKbps = m_bitrate->value();
    e.maxBitrateKbps = m_maxBitrate->value();
    e.quality = m_quality->value();
    e.keyframeSec = m_keyframe->value();
    e.preset = m_preset->currentData().toString();
    e.profile = m_profile->currentData().toString();
    e.tune = m_tune->currentData().toString();
    e.bframes = m_bframes->value();
    e.psychoVisual = m_psycho->isChecked();
    e.customOptions = m_custom->text().trimmed();
    return e;
}

// ===========================================================================
// StudioSettingsDialog
// ===========================================================================
StudioSettingsDialog::StudioSettingsDialog(const StudioSettings &settings, bool outputsActive, QWidget *parent)
    : QDialog(parent), m_s(settings), m_outputsActive(outputsActive)
{
    setWindowTitle(tr("Paramètres du studio"));
    resize(980, 720);
    auto *v = new QVBoxLayout(this);
    auto *h = new QHBoxLayout;
    m_nav = new QListWidget;
    m_nav->setFixedWidth(190);
    m_nav->setIconSize(QSize(18, 18));
    m_pages = new QStackedWidget;
    h->addWidget(m_nav);
    h->addWidget(m_pages, 1);
    v->addLayout(h, 1);

    auto addPage = [&](const QString &id, const QString &label, const QString &icon, QWidget *page) {
        m_nav->addItem(new QListWidgetItem(icons::icon(icon, theme::text), label));
        m_pages->addWidget(scrollPage(page));
        m_pageIds << id;
    };
    addPage("general", tr("Général"), "settings", buildGeneral());
    addPage("stream", tr("Diffusion"), "studio-radio", buildStream());
    addPage("output", tr("Sortie"), "upload", buildOutput());
    addPage("audio", tr("Audio"), "volume", buildAudio());
    addPage("video", tr("Vidéo"), "studio-monitor", buildVideo());
    addPage("hotkeys", tr("Raccourcis clavier"), "terminal", buildHotkeys());
    addPage("advanced", tr("Avancé"), "sliders", buildAdvanced());
    connect(m_nav, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    m_nav->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    localizeButtons(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(buttons);
}

void StudioSettingsDialog::showPage(const QString &page)
{
    const int i = m_pageIds.indexOf(page);
    if (i >= 0)
        m_nav->setCurrentRow(i);
}

QWidget *StudioSettingsDialog::buildGeneral()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *out = new QGroupBox(tr("SORTIES"));
    auto *ov = new QVBoxLayout(out);
    m_confirmStart = new QCheckBox(tr("Demander confirmation avant de lancer la diffusion"));
    m_confirmStop = new QCheckBox(tr("Demander confirmation avant d'arrêter la diffusion"));
    m_confirmStopRec = new QCheckBox(tr("Demander confirmation avant d'arrêter l'enregistrement"));
    m_recordWhenStreaming = new QCheckBox(tr("Enregistrer automatiquement pendant la diffusion"));
    m_keepRecording = new QCheckBox(tr("Continuer l'enregistrement quand la diffusion s'arrête"));
    for (QCheckBox *c : {m_confirmStart, m_confirmStop, m_confirmStopRec, m_recordWhenStreaming, m_keepRecording})
        ov->addWidget(c);
    m_confirmStart->setChecked(m_s.general.confirmStartStream);
    m_confirmStop->setChecked(m_s.general.confirmStopStream);
    m_confirmStopRec->setChecked(m_s.general.confirmStopRecord);
    m_recordWhenStreaming->setChecked(m_s.general.recordWhenStreaming);
    m_keepRecording->setChecked(m_s.general.keepRecordingWhenStreamStops);
    v->addWidget(out);

    auto *ed = new QGroupBox(tr("APERÇU ET MODE STUDIO"));
    auto *ef = new QFormLayout(ed);
    m_snapping = new QCheckBox(tr("Magnétisme des sources (bords et centre du canevas)"));
    m_snapping->setChecked(m_s.general.snapping);
    m_snapDistance = new QSpinBox;
    m_snapDistance->setRange(1, 50);
    m_snapDistance->setSuffix(QStringLiteral(" px"));
    m_snapDistance->setValue(m_s.general.snapDistance);
    m_swap = new QCheckBox(tr("Échanger aperçu et programme après une transition"));
    m_swap->setChecked(m_s.general.swapScenesAfterTransition);
    m_safeAreas = new QCheckBox(tr("Afficher les zones de sécurité (titre / action)"));
    m_safeAreas->setChecked(m_s.general.showSafeAreas);
    ef->addRow(m_snapping);
    ef->addRow(tr("Distance de magnétisme"), m_snapDistance);
    ef->addRow(m_swap);
    ef->addRow(m_safeAreas);
    v->addWidget(ed);
    v->addStretch();
    return w;
}

QWidget *StudioSettingsDialog::buildStream()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *box = new QGroupBox(tr("DESTINATION PRINCIPALE"));
    auto *f = new QFormLayout(box);
    m_primaryEnabled = new QCheckBox(tr("Diffuser sur cette destination"));
    m_primaryEnabled->setChecked(m_s.stream.primaryEnabled);
    f->addRow(m_primaryEnabled);
    m_service = new QComboBox;
    for (const StreamService &s : streamServices())
        m_service->addItem(s.name, s.id);
    m_server = new QComboBox;
    m_server->setEditable(true);
    m_server->setMinimumWidth(380);
    m_refreshServers = ui::button(tr("Actualiser"), QStringLiteral("refresh"));
    auto *serverRow = new QHBoxLayout;
    serverRow->addWidget(m_server, 1);
    serverRow->addWidget(m_refreshServers);
    m_key = new QLineEdit(m_s.stream.key);
    m_key->setEchoMode(QLineEdit::Password);
    m_key->setPlaceholderText(tr("Collez ici votre clé de flux (ne la partagez jamais)"));
    auto *show = ui::button(tr("Afficher"));
    show->setCheckable(true);
    connect(show, &QPushButton::toggled, this, [this, show](bool on) {
        m_key->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        show->setText(on ? tr("Masquer") : tr("Afficher"));
    });
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(show);
    m_keyLink = new QLabel;
    m_keyLink->setOpenExternalLinks(true);
    m_serviceHelp = ui::label(QString(), "Muted");
    m_serviceHelp->setWordWrap(true);
    m_recommend = ui::label(QString(), "Muted");
    m_recommend->setWordWrap(true);
    m_useAuth = new QCheckBox(tr("Utiliser une authentification"));
    m_useAuth->setChecked(m_s.stream.useAuth);
    m_user = new QLineEdit(m_s.stream.username);
    m_pass = new QLineEdit(m_s.stream.password);
    m_pass->setEchoMode(QLineEdit::Password);
    f->addRow(tr("Service"), m_service);
    f->addRow(tr("Serveur"), serverRow);
    f->addRow(tr("Clé de flux"), keyRow);
    f->addRow(QString(), m_keyLink);
    f->addRow(QString(), m_serviceHelp);
    f->addRow(QString(), m_recommend);
    f->addRow(m_useAuth);
    f->addRow(tr("Utilisateur"), m_user);
    f->addRow(tr("Mot de passe"), m_pass);
    auto authVisible = [this] {
        m_user->setEnabled(m_useAuth->isChecked());
        m_pass->setEnabled(m_useAuth->isChecked());
    };
    connect(m_useAuth, &QCheckBox::toggled, this, authVisible);
    authVisible();
    v->addWidget(box);

    // ----- Multi-diffusion -----
    auto *multi = new QGroupBox(tr("MULTI-DIFFUSION : PLATEFORMES SUPPLÉMENTAIRES"));
    auto *mv = new QVBoxLayout(multi);
    auto *intro = ui::label(tr("Diffusez en même temps sur plusieurs plateformes (YouTube, Twitch, Facebook, Kick, "
                               "serveur RTMP personnalisé…). L'image est encodée une seule fois puis envoyée à chaque "
                               "plateforme cochée : prévoyez un débit montant d'au moins « débit vidéo + audio » × "
                               "nombre de plateformes. Si une plateforme décroche, les autres continuent."),
                            "Muted");
    intro->setWordWrap(true);
    mv->addWidget(intro);
    m_destList = new QListWidget;
    m_destList->setMinimumHeight(110);
    mv->addWidget(m_destList);
    auto *destButtons = new QHBoxLayout;
    auto *add = ui::button(tr("Ajouter une plateforme"), QStringLiteral("plus"), true);
    auto *edit = ui::button(tr("Modifier"));
    auto *del = ui::button(tr("Supprimer"));
    destButtons->addWidget(add);
    destButtons->addWidget(edit);
    destButtons->addWidget(del);
    destButtons->addStretch();
    mv->addLayout(destButtons);
    v->addWidget(multi);
    m_extraDests = m_s.stream.extraDestinations;
    refreshDestinationList();
    auto updateButtons = [this, edit, del] {
        const bool sel = m_destList->currentRow() >= 0;
        edit->setEnabled(sel);
        del->setEnabled(sel);
    };
    connect(m_destList, &QListWidget::currentRowChanged, this, updateButtons);
    connect(m_destList, &QListWidget::itemChanged, this, [this](QListWidgetItem *it) {
        const int i = m_destList->row(it);
        if (i >= 0 && i < m_extraDests.size())
            m_extraDests[i].enabled = it->checkState() == Qt::Checked;
    });
    connect(m_destList, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *it) { editDestination(m_destList->row(it)); });
    connect(add, &QPushButton::clicked, this, [this] { editDestination(-1); });
    connect(edit, &QPushButton::clicked, this, [this] { editDestination(m_destList->currentRow()); });
    connect(del, &QPushButton::clicked, this, [this] {
        const int i = m_destList->currentRow();
        if (i < 0 || i >= m_extraDests.size())
            return;
        m_extraDests.removeAt(i);
        refreshDestinationList();
    });
    updateButtons();

    auto *note = ui::label(tr("Les clés sont enregistrées localement sur cet ordinateur, chiffrées et liées à votre "
                              "session Windows. Elles n'apparaissent jamais dans les messages d'erreur ni dans les "
                              "journaux."),
                           "Muted");
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch();

    selectData(m_service, m_s.stream.service);
    connect(m_service, qOverload<int>(&QComboBox::currentIndexChanged), this, &StudioSettingsDialog::serviceChanged);
    connect(m_refreshServers, &QPushButton::clicked, this, &StudioSettingsDialog::refreshTwitchServers);
    serviceChanged();
    if (!m_s.stream.server.isEmpty()) {
        const int i = m_server->findData(m_s.stream.server);
        if (i >= 0)
            m_server->setCurrentIndex(i);
        else
            m_server->setCurrentText(m_s.stream.server);
    }
    return w;
}

void StudioSettingsDialog::refreshDestinationList()
{
    const QSignalBlocker block(m_destList);
    const int current = m_destList->currentRow();
    m_destList->clear();
    for (const StreamDestination &d : std::as_const(m_extraDests)) {
        const QString url = maskedDestinationUrl(d);
        auto *it = new QListWidgetItem(QStringLiteral("%1   —   %2").arg(d.displayName(),
                                                                          url.isEmpty() ? tr("serveur à renseigner") : url));
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(d.enabled ? Qt::Checked : Qt::Unchecked);
        const QString problem = checkDestination(d);
        if (!problem.isEmpty()) {
            it->setToolTip(problem);
            it->setForeground(theme::warning);
        }
        m_destList->addItem(it);
    }
    if (m_extraDests.isEmpty()) {
        auto *it = new QListWidgetItem(tr("Aucune plateforme supplémentaire : « Ajouter une plateforme » pour "
                                          "diffuser à plusieurs endroits."));
        it->setFlags(Qt::NoItemFlags);
        m_destList->addItem(it);
    } else {
        m_destList->setCurrentRow(qMin(current, int(m_extraDests.size()) - 1));
    }
}

void StudioSettingsDialog::editDestination(int index)
{
    const bool isNew = index < 0 || index >= m_extraDests.size();
    StreamDestination d = isNew ? StreamDestination() : m_extraDests.at(index);
    if (isNew) {
        // Propose une plateforme qui n'est pas encore utilisée.
        QStringList used{m_service->currentData().toString()};
        for (const StreamDestination &e : std::as_const(m_extraDests))
            used << e.service;
        for (const char *id : {"youtube", "twitch", "facebook", "kick", "trovo", "tiktok", "custom"})
            if (!used.contains(QLatin1String(id))) {
                d.service = QLatin1String(id);
                break;
            }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(isNew ? tr("Ajouter une plateforme") : tr("Modifier la plateforme"));
    dlg.setMinimumWidth(560);
    auto *f = new QFormLayout(&dlg);
    auto *service = new QComboBox;
    for (const StreamService &s : streamServices())
        service->addItem(s.name, s.id);
    auto *name = new QLineEdit(d.name);
    name->setPlaceholderText(tr("Facultatif (ex. « Chaîne secondaire »)"));
    auto *server = new QComboBox;
    server->setEditable(true);
    auto *key = new QLineEdit(d.key);
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText(tr("Clé de flux de cette plateforme"));
    auto *show = ui::button(tr("Afficher"));
    show->setCheckable(true);
    connect(show, &QPushButton::toggled, &dlg, [key, show](bool on) {
        key->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        show->setText(on ? tr("Masquer") : tr("Afficher"));
    });
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(key, 1);
    keyRow->addWidget(show);
    auto *link = new QLabel;
    link->setOpenExternalLinks(true);
    auto *help = ui::label(QString(), "Muted");
    help->setWordWrap(true);
    auto *useAuth = new QCheckBox(tr("Utiliser une authentification"));
    useAuth->setChecked(d.useAuth);
    auto *user = new QLineEdit(d.username);
    auto *pass = new QLineEdit(d.password);
    pass->setEchoMode(QLineEdit::Password);
    auto *enabled = new QCheckBox(tr("Activée (diffuser sur cette plateforme)"));
    enabled->setChecked(d.enabled);
    f->addRow(tr("Plateforme"), service);
    f->addRow(tr("Nom"), name);
    f->addRow(tr("Serveur"), server);
    f->addRow(tr("Clé de flux"), keyRow);
    f->addRow(QString(), link);
    f->addRow(QString(), help);
    f->addRow(useAuth);
    f->addRow(tr("Utilisateur"), user);
    f->addRow(tr("Mot de passe"), pass);
    f->addRow(enabled);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto auth = [useAuth, user, pass] {
        user->setEnabled(useAuth->isChecked());
        pass->setEnabled(useAuth->isChecked());
    };
    connect(useAuth, &QCheckBox::toggled, &dlg, auth);
    auth();
    auto fillServers = [service, server, link, help] {
        const StreamService *svc = findService(service->currentData().toString());
        server->clear();
        if (!svc)
            return;
        for (const StreamServer &s : svc->servers)
            server->addItem(QStringLiteral("%1 — %2").arg(s.name, s.url), s.url);
        if (svc->servers.isEmpty())
            server->setCurrentText(QString());
        link->setText(svc->keyUrl.isEmpty()
                          ? QString()
                          : QStringLiteral("<a href=\"%1\">%2</a>").arg(svc->keyUrl, tr("Obtenir ma clé de flux ↗")));
        help->setText(svc->help);
    };
    selectData(service, d.service);
    fillServers();
    if (!d.server.isEmpty()) {
        const int i = server->findData(d.server);
        if (i >= 0)
            server->setCurrentIndex(i);
        else
            server->setCurrentText(d.server);
    }
    connect(service, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, fillServers);

    if (dlg.exec() != QDialog::Accepted)
        return;
    d.service = service->currentData().toString();
    d.name = name->text().trimmed();
    const QString typed = server->currentText().trimmed();
    const int idx = server->findText(typed);
    d.server = idx >= 0 ? server->itemData(idx).toString() : typed;
    if (d.server.isEmpty())
        d.server = server->currentData().toString();
    d.key = key->text().trimmed();
    d.useAuth = useAuth->isChecked();
    d.username = user->text();
    d.password = pass->text();
    d.enabled = enabled->isChecked();
    if (isNew)
        m_extraDests.append(d);
    else
        m_extraDests[index] = d;
    refreshDestinationList();
    m_destList->setCurrentRow(isNew ? int(m_extraDests.size()) - 1 : index);
}

void StudioSettingsDialog::serviceChanged()
{
    const StreamService *svc = findService(m_service->currentData().toString());
    if (!svc)
        return;
    m_server->clear();
    for (const StreamServer &s : svc->servers)
        m_server->addItem(QStringLiteral("%1 — %2").arg(s.name, s.url), s.url);
    m_server->setEditable(svc->customServer || svc->servers.isEmpty());
    if (svc->servers.isEmpty())
        m_server->setCurrentText(QString());
    m_refreshServers->setVisible(svc->id == QLatin1String("twitch"));
    m_keyLink->setText(svc->keyUrl.isEmpty() ? QString()
                                             : QStringLiteral("<a href=\"%1\">%2</a>").arg(svc->keyUrl, tr("Obtenir ma clé de flux ↗")));
    m_serviceHelp->setText(svc->help);
    m_recommend->setText(svc->maxVideoKbps > 0
                             ? tr("Recommandation du service : vidéo jusqu'à %1 kb/s, audio jusqu'à %2 kb/s, H.264, "
                                  "images clés toutes les 2 s.").arg(svc->maxVideoKbps).arg(svc->maxAudioKbps)
                             : QString());
}

void StudioSettingsDialog::refreshTwitchServers()
{
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    m_refreshServers->setEnabled(false);
    QNetworkRequest req(QUrl(QStringLiteral("https://ingest.twitch.tv/ingests")));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Multitonic"));
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_refreshServers->setEnabled(true);
        const QList<StreamServer> servers = parseTwitchIngests(reply->readAll());
        if (servers.isEmpty())
            return;
        const QString current = m_server->currentData().toString();
        m_server->clear();
        m_server->addItem(tr("Automatique (recommandé) — rtmp://live.twitch.tv/app"), QStringLiteral("rtmp://live.twitch.tv/app"));
        for (const StreamServer &s : servers)
            m_server->addItem(s.name, s.url);
        selectData(m_server, current);
    });
}

QWidget *StudioSettingsDialog::buildOutput()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    if (m_outputsActive) {
        auto *warn = ui::label(tr("Une sortie est active : les changements d'encodage s'appliqueront au prochain démarrage."),
                               "WarningBox");
        warn->setWordWrap(true);
        v->addWidget(warn);
    }
    auto *stream = new QGroupBox(tr("DIFFUSION"));
    auto *sv = new QVBoxLayout(stream);
    m_streamEnc = new EncoderForm(true);
    m_streamEnc->load(m_s.stream.video);
    sv->addWidget(m_streamEnc);
    auto *sf = new QFormLayout;
    m_streamAudioBitrate = new QSpinBox;
    m_streamAudioBitrate->setRange(64, 512);
    m_streamAudioBitrate->setSingleStep(32);
    m_streamAudioBitrate->setSuffix(QStringLiteral(" kb/s"));
    m_streamAudioBitrate->setValue(m_s.stream.audioBitrate);
    m_streamTrack = new QComboBox;
    for (int t = 1; t <= kAudioTracks; ++t)
        m_streamTrack->addItem(tr("Piste %1").arg(t), t);
    selectData(m_streamTrack, m_s.stream.audioTrack);
    sf->addRow(tr("Débit audio (AAC)"), m_streamAudioBitrate);
    sf->addRow(tr("Piste audio diffusée"), m_streamTrack);
    sv->addLayout(sf);
    v->addWidget(stream);

    auto *rec = new QGroupBox(tr("ENREGISTREMENT"));
    auto *rv = new QVBoxLayout(rec);
    auto *rf = new QFormLayout;
    m_folder = new QLineEdit(m_s.record.folder);
    auto *browse = ui::button(tr("Parcourir…"), QStringLiteral("folder"));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Dossier d'enregistrement"), m_folder->text());
        if (!d.isEmpty())
            m_folder->setText(d);
    });
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    m_format = new QComboBox;
    m_format->addItem(tr("MKV (recommandé : résiste aux coupures)"), "mkv");
    m_format->addItem(tr("MP4"), "mp4");
    m_format->addItem(tr("MP4 fragmenté (résiste aux coupures)"), "fmp4");
    m_format->addItem(tr("MOV"), "mov");
    m_format->addItem(tr("FLV"), "flv");
    m_format->addItem(tr("MPEG-TS"), "ts");
    selectData(m_format, m_s.record.format);
    m_pattern = new QLineEdit(m_s.record.filenamePattern);
    m_pattern->setToolTip(tr("%Y année, %m mois, %d jour, %H heure, %M minute, %S seconde"));
    m_remux = new QCheckBox(tr("Créer automatiquement une copie MP4 après un enregistrement MKV"));
    m_remux->setChecked(m_s.record.remuxToMp4);
    rf->addRow(tr("Dossier"), folderRow);
    rf->addRow(tr("Format"), m_format);
    rf->addRow(tr("Nom des fichiers"), m_pattern);
    rf->addRow(m_remux);
    rv->addLayout(rf);
    m_sameAsStream = new QCheckBox(tr("Utiliser l'encodeur de la diffusion"));
    m_sameAsStream->setChecked(m_s.record.sameAsStream);
    rv->addWidget(m_sameAsStream);
    m_recordEnc = new EncoderForm(false);
    m_recordEnc->load(m_s.record.video);
    m_recordEnc->setEnabled(!m_s.record.sameAsStream);
    connect(m_sameAsStream, &QCheckBox::toggled, m_recordEnc, [this](bool on) { m_recordEnc->setEnabled(!on); });
    rv->addWidget(m_recordEnc);
    auto *af = new QFormLayout;
    m_audioEncoder = new QComboBox;
    m_audioEncoder->addItem(QStringLiteral("AAC"), "aac");
    m_audioEncoder->addItem(QStringLiteral("Opus"), "opus");
    m_audioEncoder->addItem(tr("FLAC (sans perte, MKV/MOV)"), "flac");
    m_audioEncoder->addItem(tr("PCM 24 bits (sans perte, MKV/MOV)"), "pcm");
    selectData(m_audioEncoder, m_s.record.audioEncoder);
    m_recordAudioBitrate = new QSpinBox;
    m_recordAudioBitrate->setRange(64, 1024);
    m_recordAudioBitrate->setSingleStep(32);
    m_recordAudioBitrate->setSuffix(QStringLiteral(" kb/s"));
    m_recordAudioBitrate->setValue(m_s.record.audioBitrate);
    auto *tracksRow = new QHBoxLayout;
    for (int t = 0; t < kAudioTracks; ++t) {
        auto *c = new QCheckBox(QString::number(t + 1));
        c->setChecked(m_s.record.tracksMask & (1 << t));
        m_tracks.append(c);
        tracksRow->addWidget(c);
    }
    tracksRow->addStretch();
    af->addRow(tr("Encodeur audio"), m_audioEncoder);
    af->addRow(tr("Débit audio"), m_recordAudioBitrate);
    af->addRow(tr("Pistes audio enregistrées"), tracksRow);
    rv->addLayout(af);
    v->addWidget(rec);

    auto *replay = new QGroupBox(tr("TAMPON DE RELECTURE"));
    auto *pf = new QFormLayout(replay);
    m_replay = new QCheckBox(tr("Activer le tampon de relecture (garde les dernières secondes en mémoire disque)"));
    m_replay->setChecked(m_s.record.replayBuffer);
    m_replaySeconds = new QSpinBox;
    m_replaySeconds->setRange(5, 600);
    m_replaySeconds->setSuffix(QStringLiteral(" s"));
    m_replaySeconds->setValue(m_s.record.replaySeconds);
    pf->addRow(m_replay);
    pf->addRow(tr("Durée maximale"), m_replaySeconds);
    v->addWidget(replay);
    v->addStretch();
    return w;
}

QWidget *StudioSettingsDialog::buildAudio()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *g = new QGroupBox(tr("GÉNÉRAL"));
    auto *gf = new QFormLayout(g);
    m_rate = new QComboBox;
    m_rate->addItem(QStringLiteral("48 kHz"), 48000);
    m_rate->addItem(QStringLiteral("44,1 kHz"), 44100);
    selectData(m_rate, m_s.audio.sampleRate);
    m_channels = new QComboBox;
    m_channels->addItem(tr("Stéréo"), 2);
    m_channels->addItem(tr("Mono"), 1);
    selectData(m_channels, m_s.audio.channels);
    gf->addRow(tr("Fréquence d'échantillonnage"), m_rate);
    gf->addRow(tr("Canaux"), m_channels);
    v->addWidget(g);

    QList<QPair<QString, QVariant>> outputs{{tr("Par défaut"), "default"}, {tr("Désactivé"), "disabled"}};
    QList<QPair<QString, QVariant>> inputs = outputs;
    QList<QPair<QString, QVariant>> monitors{{tr("Par défaut"), "default"}, {tr("Désactivé"), "disabled"}};
    if (platform::loopbackSupported()) {
        for (const platform::AudioEndpoint &e : platform::loopbackEndpoints())
            outputs.append({e.name, e.id});
    }
#ifdef MULTITONIC_HAS_AUDIO
    for (const QAudioDevice &d : QMediaDevices::audioInputs())
        if (!d.id().endsWith(".monitor"))
            inputs.append({d.description(), QString::fromUtf8(d.id())});
    for (const QAudioDevice &d : QMediaDevices::audioOutputs()) {
        monitors.append({d.description(), QString::fromUtf8(d.id())});
        if (!platform::loopbackSupported())
            outputs.append({d.description(), QString::fromUtf8(d.id())});
    }
#endif
    auto combo = [](const QList<QPair<QString, QVariant>> &opts, const QString &cur) {
        auto *c = new QComboBox;
        for (const auto &o : opts)
            c->addItem(o.first, o.second);
        if (c->findData(cur) < 0)
            c->addItem(tr("%1 (indisponible)").arg(cur), cur);
        selectData(c, cur);
        return c;
    };
    auto *dev = new QGroupBox(tr("PÉRIPHÉRIQUES AUDIO GLOBAUX"));
    auto *df = new QFormLayout(dev);
    m_desktop1 = combo(outputs, m_s.audio.desktop1);
    m_desktop2 = combo(outputs, m_s.audio.desktop2);
    m_mic1 = combo(inputs, m_s.audio.mic1);
    m_mic2 = combo(inputs, m_s.audio.mic2);
    m_mic3 = combo(inputs, m_s.audio.mic3);
    df->addRow(tr("Audio du bureau"), m_desktop1);
    df->addRow(tr("Audio du bureau 2"), m_desktop2);
    df->addRow(tr("Micro/Aux"), m_mic1);
    df->addRow(tr("Micro/Aux 2"), m_mic2);
    df->addRow(tr("Micro/Aux 3"), m_mic3);
    v->addWidget(dev);

    auto *adv = new QGroupBox(tr("ÉCOUTE ET VUMÈTRES"));
    auto *af = new QFormLayout(adv);
    m_monitorDev = combo(monitors, m_s.audio.monitorDevice);
    m_decay = new QComboBox;
    m_decay->addItem(tr("Rapide"), "fast");
    m_decay->addItem(tr("Moyenne"), "medium");
    m_decay->addItem(tr("Lente (crêtemètre)"), "slow");
    selectData(m_decay, m_s.audio.meterDecay);
    m_peakHold = new QCheckBox(tr("Maintien de crête"));
    m_peakHold->setChecked(m_s.audio.peakHold);
    af->addRow(tr("Périphérique d'écoute"), m_monitorDev);
    af->addRow(tr("Retombée des vumètres"), m_decay);
    af->addRow(m_peakHold);
    v->addWidget(adv);
#ifndef MULTITONIC_HAS_AUDIO
    auto *warn = ui::label(tr("Multitonic a été compilé sans Qt Multimedia : micros et écoute indisponibles."), "WarningBox");
    warn->setWordWrap(true);
    v->addWidget(warn);
#endif
    v->addStretch();
    return w;
}

QWidget *StudioSettingsDialog::buildVideo()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *g = new QGroupBox(tr("VIDÉO"));
    auto *f = new QFormLayout(g);
    m_base = resolutionCombo(m_s.video.base);
    m_output = resolutionCombo(m_s.video.output);
    m_scale = new QComboBox;
    m_scale->addItem(tr("Bilinéaire (le plus rapide)"), "bilinear");
    m_scale->addItem(tr("Bicubique (netteté, 16 échantillons)"), "bicubic");
    m_scale->addItem(tr("Lanczos (le plus net, 36 échantillons)"), "lanczos");
    m_scale->addItem(tr("Zone (réduction douce)"), "area");
    selectData(m_scale, m_s.video.scaleFilter);
    m_fps = new QComboBox;
    for (const FpsPreset &p : commonFps())
        m_fps->addItem(p.label, QStringLiteral("%1/%2").arg(p.num).arg(p.den));
    selectData(m_fps, QStringLiteral("%1/%2").arg(m_s.video.fpsNum).arg(m_s.video.fpsDen));
    f->addRow(tr("Résolution de base (canevas)"), m_base);
    f->addRow(tr("Résolution de sortie (mise à l'échelle)"), m_output);
    f->addRow(tr("Filtre de mise à l'échelle"), m_scale);
    f->addRow(tr("Images par seconde"), m_fps);
    v->addWidget(g);
    auto *c = new QGroupBox(tr("COULEUR"));
    auto *cf = new QFormLayout(c);
    m_colorFormat = new QComboBox;
    m_colorFormat->addItem(tr("NV12 (4:2:0, recommandé)"), "nv12");
    m_colorFormat->addItem(tr("I420 (4:2:0)"), "i420");
    m_colorFormat->addItem(tr("I444 (4:4:4, enregistrement uniquement)"), "i444");
    selectData(m_colorFormat, m_s.video.colorFormat);
    m_colorSpace = new QComboBox;
    m_colorSpace->addItem(QStringLiteral("Rec. 709"), "709");
    m_colorSpace->addItem(QStringLiteral("Rec. 601"), "601");
    selectData(m_colorSpace, m_s.video.colorSpace);
    m_colorRange = new QComboBox;
    m_colorRange->addItem(tr("Limitée (recommandé)"), "partial");
    m_colorRange->addItem(tr("Complète"), "full");
    selectData(m_colorRange, m_s.video.colorRange);
    cf->addRow(tr("Format de couleur"), m_colorFormat);
    cf->addRow(tr("Espace colorimétrique"), m_colorSpace);
    cf->addRow(tr("Plage de couleurs"), m_colorRange);
    v->addWidget(c);
    if (m_outputsActive) {
        m_base->setEnabled(false);
        m_fps->setEnabled(false);
        auto *warn = ui::label(tr("Arrêtez la diffusion et l'enregistrement pour changer le canevas ou la cadence."),
                               "WarningBox");
        warn->setWordWrap(true);
        v->addWidget(warn);
    }
    v->addStretch();
    return w;
}

QWidget *StudioSettingsDialog::buildHotkeys()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *g = new QGroupBox(tr("RACCOURCIS (ACTIFS QUAND MULTITONIC EST AU PREMIER PLAN)"));
    auto *f = new QFormLayout(g);
    for (const HotkeyAction &a : hotkeyActions()) {
        auto *e = new QKeySequenceEdit(QKeySequence(m_s.hotkeys.value(a.id), QKeySequence::PortableText));
        auto *clear = ui::iconButton(QStringLiteral("x"), tr("Effacer"));
        connect(clear, &QPushButton::clicked, e, &QKeySequenceEdit::clear);
        auto *row = new QHBoxLayout;
        row->addWidget(e, 1);
        row->addWidget(clear);
        f->addRow(a.label, row);
        m_keys.insert(a.id, e);
    }
    v->addWidget(g);
    v->addStretch();
    return w;
}

QWidget *StudioSettingsDialog::buildAdvanced()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *g = new QGroupBox(tr("RECONNEXION AUTOMATIQUE"));
    auto *f = new QFormLayout(g);
    m_reconnect = new QCheckBox(tr("Se reconnecter si la diffusion est coupée"));
    m_reconnect->setChecked(m_s.advanced.autoReconnect);
    m_retryDelay = new QSpinBox;
    m_retryDelay->setRange(1, 120);
    m_retryDelay->setSuffix(QStringLiteral(" s"));
    m_retryDelay->setValue(m_s.advanced.retryDelaySec);
    m_maxRetries = new QSpinBox;
    m_maxRetries->setRange(0, 1000);
    m_maxRetries->setValue(m_s.advanced.maxRetries);
    m_nodelay = new QCheckBox(tr("Envoi à faible latence (TCP_NODELAY) en RTMP"));
    m_nodelay->setChecked(m_s.advanced.lowLatencyTcp);
    f->addRow(m_reconnect);
    f->addRow(tr("Délai avant nouvel essai"), m_retryDelay);
    f->addRow(tr("Nombre maximal d'essais"), m_maxRetries);
    f->addRow(m_nodelay);
    v->addWidget(g);
    auto *o = new QGroupBox(tr("DIVERS"));
    auto *of = new QFormLayout(o);
    m_previewFps = new QSpinBox;
    m_previewFps->setRange(5, 60);
    m_previewFps->setSuffix(QStringLiteral(" i/s"));
    m_previewFps->setValue(m_s.advanced.previewFps);
    m_shots = new QLineEdit(m_s.advanced.screenshotFolder);
    m_shots->setPlaceholderText(tr("Dossier d'enregistrement"));
    of->addRow(tr("Cadence d'affichage de l'aperçu"), m_previewFps);
    of->addRow(tr("Dossier des captures d'écran"), m_shots);
    v->addWidget(o);
    v->addStretch();
    return w;
}

StudioSettings StudioSettingsDialog::settings() const
{
    StudioSettings s = m_s;
    s.general.confirmStartStream = m_confirmStart->isChecked();
    s.general.confirmStopStream = m_confirmStop->isChecked();
    s.general.confirmStopRecord = m_confirmStopRec->isChecked();
    s.general.recordWhenStreaming = m_recordWhenStreaming->isChecked();
    s.general.keepRecordingWhenStreamStops = m_keepRecording->isChecked();
    s.general.snapping = m_snapping->isChecked();
    s.general.snapDistance = m_snapDistance->value();
    s.general.swapScenesAfterTransition = m_swap->isChecked();
    s.general.showSafeAreas = m_safeAreas->isChecked();

    s.stream.service = m_service->currentData().toString();
    const QString typed = m_server->currentText().trimmed();
    const int idx = m_server->findText(typed);
    s.stream.server = idx >= 0 ? m_server->itemData(idx).toString() : typed;
    if (s.stream.server.isEmpty())
        s.stream.server = m_server->currentData().toString();
    s.stream.key = m_key->text().trimmed();
    s.stream.useAuth = m_useAuth->isChecked();
    s.stream.primaryEnabled = m_primaryEnabled->isChecked();
    s.stream.extraDestinations = m_extraDests;
    s.stream.username = m_user->text();
    s.stream.password = m_pass->text();
    s.stream.video = m_streamEnc->value();
    s.stream.audioBitrate = m_streamAudioBitrate->value();
    s.stream.audioTrack = m_streamTrack->currentData().toInt();

    s.record.folder = m_folder->text().trimmed();
    s.record.format = m_format->currentData().toString();
    s.record.filenamePattern = m_pattern->text().trimmed();
    s.record.sameAsStream = m_sameAsStream->isChecked();
    s.record.video = m_recordEnc->value();
    s.record.audioEncoder = m_audioEncoder->currentData().toString();
    s.record.audioBitrate = m_recordAudioBitrate->value();
    int mask = 0;
    for (int t = 0; t < m_tracks.size(); ++t)
        if (m_tracks.at(t)->isChecked())
            mask |= 1 << t;
    s.record.tracksMask = mask ? mask : 1;
    s.record.remuxToMp4 = m_remux->isChecked();
    s.record.replayBuffer = m_replay->isChecked();
    s.record.replaySeconds = m_replaySeconds->value();

    s.audio.sampleRate = m_rate->currentData().toInt();
    s.audio.channels = m_channels->currentData().toInt();
    s.audio.desktop1 = m_desktop1->currentData().toString();
    s.audio.desktop2 = m_desktop2->currentData().toString();
    s.audio.mic1 = m_mic1->currentData().toString();
    s.audio.mic2 = m_mic2->currentData().toString();
    s.audio.mic3 = m_mic3->currentData().toString();
    s.audio.monitorDevice = m_monitorDev->currentData().toString();
    s.audio.meterDecay = m_decay->currentData().toString();
    s.audio.peakHold = m_peakHold->isChecked();

    s.video.base = parseSize(m_base->currentText(), m_s.video.base);
    s.video.output = parseSize(m_output->currentText(), m_s.video.output);
    s.video.scaleFilter = m_scale->currentData().toString();
    const QStringList fps = m_fps->currentData().toString().split(QLatin1Char('/'));
    if (fps.size() == 2) {
        s.video.fpsNum = qMax(1, fps.at(0).toInt());
        s.video.fpsDen = qMax(1, fps.at(1).toInt());
    }
    s.video.colorFormat = m_colorFormat->currentData().toString();
    s.video.colorSpace = m_colorSpace->currentData().toString();
    s.video.colorRange = m_colorRange->currentData().toString();

    s.hotkeys.clear();
    for (auto it = m_keys.cbegin(); it != m_keys.cend(); ++it) {
        const QString seq = it.value()->keySequence().toString(QKeySequence::PortableText);
        if (!seq.isEmpty())
            s.hotkeys.insert(it.key(), seq);
    }

    s.advanced.autoReconnect = m_reconnect->isChecked();
    s.advanced.retryDelaySec = m_retryDelay->value();
    s.advanced.maxRetries = m_maxRetries->value();
    s.advanced.lowLatencyTcp = m_nodelay->isChecked();
    s.advanced.previewFps = m_previewFps->value();
    s.advanced.screenshotFolder = m_shots->text().trimmed();
    return s;
}

} // namespace mt::studio
