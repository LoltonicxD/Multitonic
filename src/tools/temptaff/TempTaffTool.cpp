#include "tools/temptaff/TempTaffTool.h"
#include "core/AppEvents.h"

#include "core/Theme.h"
#include "core/Platform.h"
#include "core/Ui.h"
#include "tools/temptaff/Charts.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextDocument>
#include <QTimeEdit>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace mt {

using namespace temptaff;

namespace {

const QColor kAccent(0x63, 0x66, 0xF1);

QString localDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("temptaff"));
}

QLabel *bigValue(const QString &text, const QColor &color)
{
    auto *l = new QLabel(text);
    l->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 800; color: %1;").arg(color.name()));
    return l;
}

QWidget *statCard(const QString &title, QLabel *value, const QString &hint = {})
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(2);
    v->addWidget(ui::label(title, "Muted"));
    v->addWidget(value);
    if (!hint.isEmpty())
        v->addWidget(ui::label(hint, "Muted"));
    return card;
}

QString radarHtml(const QList<RadarEntry> &radar, const QString &me)
{
    if (radar.isEmpty())
        return QStringLiteral("<span style='color:%1'>Aucun membre détecté.</span>").arg(theme::textMuted.name());
    QStringList parts;
    for (const RadarEntry &e : radar) {
        const bool on = e.status.contains(QLatin1String("Sur :"));
        const QColor c = on ? theme::success : theme::textMuted;
        parts << QStringLiteral("<span style='color:%1; font-weight:600;'>%2 %3 : %4</span>")
                     .arg(c.name(), e.user == me ? QStringLiteral("👤") : QStringLiteral("👥"),
                          e.user.toHtmlEscaped(), e.status.toHtmlEscaped());
    }
    return parts.join(QStringLiteral("&nbsp;&nbsp;&nbsp;•&nbsp;&nbsp;&nbsp;"));
}

// Met en avant le bouton actif d'un groupe (style « primary » de l'application).
void highlight(const QList<QAbstractButton *> &buttons)
{
    for (QAbstractButton *b : buttons) {
        b->setProperty("primary", b->isChecked());
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
}

} // namespace

QString TempTaffTool::name() const
{
    return QObject::tr("TempTaff — Suivi d'heures");
}

QString TempTaffTool::description() const
{
    return QObject::tr("Suivi d'heures base 35h pour techniciens du spectacle : nuit majorée, récupération, heures "
                       "supp, statistiques, export PDF/CSV et radar crew. Mêmes comptes que le site TempTaff.");
}

ToolPage *TempTaffTool::createPage(QWidget *parent)
{
    return new TempTaffPage(parent);
}

TempTaffPage::TempTaffPage(QWidget *parent, bool showHeader)
    : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    QSettings st;
    m_config = loadFirebaseConfig();

    const bool mobile = platform::isMobile();
    auto *root = new QVBoxLayout(this);
    if (mobile)
        root->setContentsMargins(10, 10, 10, 8);
    else
        root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(mobile ? 10 : 16);
    if (!mobile && showHeader) // téléphone : le nom de l'outil est déjà dans la barre du haut
        root->addLayout(ui::pageHeader(QStringLiteral("temptaff/clock"), kAccent, tr("TempTaff — Suivi d'heures 35h"),
                                       tr("Spectacle vivant : semaines, nuit majorée, récupération, heures supp et "
                                          "radar crew. Synchronisé avec le site TempTaff (mêmes comptes).")));
    m_stack = new QStackedWidget;
    m_stack->addWidget(buildLogin());
    m_stack->addWidget(buildApp());
    root->addWidget(m_stack, 1);

    m_poll = new QTimer(this);
    m_poll->setInterval(30000);
    connect(m_poll, &QTimer::timeout, this, [this] {
        if (m_store && m_store->isLoggedIn() && m_store->mode() == Store::Mode::Cloud && isVisible()) {
            m_store->refresh();
            m_store->refreshRadar();
        }
    });

    const bool local = st.value(QStringLiteral("temptaff/mode")).toString() == QLatin1String("local");
    m_modeLocal->setChecked(local);
    m_modeCloud->setChecked(!local);
    makeStore(local ? Store::Mode::Local : Store::Mode::Cloud);
    const QString saved = st.value(QStringLiteral("temptaff/user")).toString();
    m_loginUser->setText(saved);
    if (!saved.isEmpty() && st.value(QStringLiteral("temptaff/remember"), true).toBool()) {
        m_store->resume(saved);
        enterApp();
    }
}

void TempTaffPage::makeStore(Store::Mode mode)
{
    if (m_store && m_store->mode() == mode && m_store->isLoggedIn())
        return;
    if (m_store)
        m_store->deleteLater();
    m_store = new Store(mode, m_config, localDir(), this);
    connect(m_store, &Store::weeksChanged, this, [this] {
        renderWeek();
        if (m_tabs->currentIndex() == 1)
            renderStats();
        else
            updateSalary();
    });
    connect(m_store, &Store::radarChanged, this, &TempTaffPage::renderRadar);
}

void TempTaffPage::setFirebaseConfig(const FirebaseConfig &config)
{
    m_config = config;
    if (m_store) {
        m_store->deleteLater();
        m_store = nullptr;
    }
    m_stack->setCurrentIndex(0);
    makeStore(m_modeLocal->isChecked() ? Store::Mode::Local : Store::Mode::Cloud);
}

bool TempTaffPage::showingApp() const
{
    return m_stack->currentIndex() == 1;
}

// ---------------------------------------------------------------------------
// Connexion
// ---------------------------------------------------------------------------
QWidget *TempTaffPage::buildLogin()
{
    auto *page = new QWidget;
    auto *outer = new QVBoxLayout(page);
    if (platform::isMobile())
        outer->setContentsMargins(0, 0, 0, 0);
    outer->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    const bool mobile = platform::isMobile();
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    if (mobile)
        card->setMaximumWidth(440); // téléphone : la carte prend la largeur de l'écran
    else
        card->setFixedWidth(440);
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(mobile ? 16 : 26, 22, mobile ? 16 : 26, 22);
    v->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("TempTaff"));
    title->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 800; color: %1;").arg(kAccent.name()));
    v->addWidget(title);
    auto *tagline = ui::label(tr("Plateforme technique et synchronisation cloud — base 35h"), "Muted");
    tagline->setWordWrap(true);
    v->addWidget(tagline);

    m_modeCloud = new QRadioButton(tr("Compte en ligne (base Firebase du site)"));
    m_modeLocal = new QRadioButton(mobile ? tr("Compte sur cet appareil (hors ligne)")
                                          : tr("Compte sur cet ordinateur (hors ligne)"));
    m_modeCloud->setToolTip(tr("Les mêmes identifiants et PIN que sur le site TempTaff. Les données sont partagées."));
    m_modeLocal->setToolTip(tr("Pour travailler sans réseau. Les données restent dans un fichier sur ce PC ; "
                               "l'onglet Données permet de les exporter puis de les importer dans le compte en ligne."));
    auto *modes = new QButtonGroup(page);
    modes->addButton(m_modeCloud);
    modes->addButton(m_modeLocal);
    v->addWidget(m_modeCloud);
    v->addWidget(m_modeLocal);

    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    if (mobile)
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    m_loginUser = new QLineEdit;
    m_loginUser->setPlaceholderText(tr("ex : theandre"));
    m_loginPin = new QLineEdit;
    m_loginPin->setEchoMode(QLineEdit::Password);
    m_loginPin->setMaxLength(8);
    m_loginPin->setPlaceholderText(QStringLiteral("••••"));
    form->addRow(tr("Identifiant"), m_loginUser);
    form->addRow(tr("Code PIN"), m_loginPin);
    v->addLayout(form);
    m_remember = new QCheckBox(mobile ? tr("Rester connecté sur ce téléphone") : tr("Rester connecté sur ce PC"));
    m_remember->setChecked(QSettings().value(QStringLiteral("temptaff/remember"), true).toBool());
    v->addWidget(m_remember);
    m_loginError = ui::label(QString());
    m_loginError->setStyleSheet(QStringLiteral("color: %1;").arg(theme::danger.name()));
    m_loginError->setWordWrap(true);
    m_loginError->hide();
    v->addWidget(m_loginError);
    auto *buttons = new QBoxLayout(mobile ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_loginBtn = ui::button(tr("Connexion"), QString(), true);
    m_registerBtn = ui::button(tr("Créer un compte"));
    buttons->addWidget(m_loginBtn, 1);
    buttons->addWidget(m_registerBtn, 1);
    v->addLayout(buttons);

    if (mobile) {
        delete row->takeAt(0); // pas de marge élastique : la carte occupe toute la largeur
        row->addWidget(card, 1);
    } else {
        row->addWidget(card);
        row->addStretch(1);
    }
    outer->addLayout(row);
    outer->addStretch(2);

    connect(m_loginBtn, &QPushButton::clicked, this, [this] { submitLogin(false); });
    connect(m_registerBtn, &QPushButton::clicked, this, [this] { submitLogin(true); });
    connect(m_loginPin, &QLineEdit::returnPressed, this, [this] { submitLogin(false); });
    return page;
}

void TempTaffPage::fillLogin(const QString &user, const QString &pin, bool local)
{
    m_loginUser->setText(user);
    m_loginPin->setText(pin);
    m_modeLocal->setChecked(local);
    m_modeCloud->setChecked(!local);
}

void TempTaffPage::submitLogin(bool create)
{
    m_loginError->hide();
    const bool local = m_modeLocal->isChecked();
    makeStore(local ? Store::Mode::Local : Store::Mode::Cloud);
    m_loginBtn->setEnabled(false);
    m_registerBtn->setEnabled(false);
    auto done = [this, local](bool ok, const QString &err) {
        m_loginBtn->setEnabled(true);
        m_registerBtn->setEnabled(true);
        if (!ok) {
            m_loginError->setText(err);
            m_loginError->show();
            return;
        }
        QSettings st;
        st.setValue(QStringLiteral("temptaff/mode"), local ? QStringLiteral("local") : QStringLiteral("cloud"));
        st.setValue(QStringLiteral("temptaff/remember"), m_remember->isChecked());
        if (m_remember->isChecked())
            st.setValue(QStringLiteral("temptaff/user"), m_store->user());
        else
            st.remove(QStringLiteral("temptaff/user"));
        m_loginPin->clear();
        enterApp();
    };
    if (create)
        m_store->registerUser(m_loginUser->text(), m_loginPin->text(), done);
    else
        m_store->login(m_loginUser->text(), m_loginPin->text(), done);
}

void TempTaffPage::enterApp()
{
    m_stack->setCurrentIndex(1);
    m_userLabel->setText(m_store->user());
    ui::setPillState(m_modePill, m_store->mode() == Store::Mode::Cloud ? "ok" : "warn",
                     m_store->mode() == Store::Mode::Cloud ? tr("En ligne · Firebase") : (platform::isMobile() ? tr("Hors ligne · cet appareil") : tr("Hors ligne · ce PC")));
    setCurrentWeek(isoWeekKey(QDate::currentDate()));
    m_date->setDate(QDate::currentDate());
    cancelEdit();
    refreshAll();
    if (m_store->mode() == Store::Mode::Cloud)
        m_poll->start();
    else
        m_poll->stop();
}

void TempTaffPage::logout()
{
    m_poll->stop();
    m_store->logout();
    QSettings().remove(QStringLiteral("temptaff/user"));
    m_stack->setCurrentIndex(0);
    m_loginPin->clear();
    m_loginPin->setFocus();
}

void TempTaffPage::refreshAll()
{
    setBusy(true, tr("Synchronisation…"));
    m_store->refresh([this](bool ok, const QString &err) {
        setBusy(false);
        if (!ok) {
            toast(err, true);
            return;
        }
        m_store->publishRadar();
        m_store->refreshRadar();
    });
}

void TempTaffPage::setBusy(bool busy, const QString &message)
{
    m_status->setText(busy ? message : QString());
}

void TempTaffPage::toast(const QString &message, bool error)
{
    m_status->setText(message);
    m_status->setStyleSheet(QStringLiteral("color: %1;").arg((error ? theme::danger : theme::success).name()));
    QTimer::singleShot(error ? 8000 : 3500, m_status, [s = m_status, message] {
        if (s->text() == message)
            s->clear();
    });
}

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------
QWidget *TempTaffPage::buildApp()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto *bar = new QHBoxLayout;
    m_userLabel = new QLabel;
    m_userLabel->setStyleSheet(QStringLiteral("font-size: 13pt; font-weight: 700; color: %1;").arg(kAccent.name()));
    m_modePill = new QLabel;
    m_status = ui::label(QString(), "Muted");
    auto *refresh = ui::button(tr("Actualiser"), QStringLiteral("refresh"));
    auto *out = ui::button(tr("Déconnexion"));
    bar->addWidget(ui::label(QStringLiteral("👤")));
    bar->addWidget(m_userLabel);
    if (platform::isMobile()) {
        // Téléphone : boutons courts, mode et état de synchronisation sur une seconde ligne.
        refresh->setText(QString());
        refresh->setToolTip(tr("Actualiser"));
        bar->addStretch(1);
        bar->addWidget(refresh);
        bar->addWidget(out);
        v->addLayout(bar);
        auto *second = new QHBoxLayout;
        second->addWidget(m_modePill);
        m_status->setWordWrap(true);
        second->addWidget(m_status, 1);
        v->addLayout(second);
    } else {
        bar->addWidget(m_modePill);
        bar->addSpacing(12);
        bar->addWidget(m_status, 1);
        bar->addWidget(refresh);
        bar->addWidget(out);
        v->addLayout(bar);
    }
    connect(refresh, &QPushButton::clicked, this, &TempTaffPage::refreshAll);
    connect(out, &QPushButton::clicked, this, &TempTaffPage::logout);

    m_tabs = new QTabWidget;
    auto wrap = [](QWidget *w) {
        auto *sa = new QScrollArea;
        sa->setWidgetResizable(true);
        sa->setFrameShape(QFrame::NoFrame);
        sa->setWidget(w);
        platform::enableTouchScrolling(sa);
        return sa;
    };
    m_tabs->addTab(wrap(buildWeekTab()), tr("🏠 Ma semaine"));
    m_tabs->addTab(wrap(buildStatsTab()), tr("📈 Statistiques"));
    m_tabs->addTab(wrap(buildDataTab()), tr("💾 Données && site web"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) {
        if (i == 1)
            renderStats();
    });
    v->addWidget(m_tabs, 1);
    return page;
}

QWidget *TempTaffPage::buildWeekTab()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(4, 10, 8, 10);
    v->setSpacing(14);

    auto *radarBox = new QGroupBox(tr("📡 RADAR CREW (AUJOURD'HUI)"));
    auto *rl = new QVBoxLayout(radarBox);
    m_radar = new QLabel;
    m_radar->setWordWrap(true);
    m_radar->setTextFormat(Qt::RichText);
    rl->addWidget(m_radar);
    v->addWidget(radarBox);

    auto *nav = new QHBoxLayout;
    auto *prev = ui::button(QStringLiteral("◀"));
    auto *next = ui::button(QStringLiteral("▶"));
    auto *today = ui::button(tr("Cette semaine"));
    m_weekLabel = ui::label(QString(), "SectionTitle");
    const bool mobile = platform::isMobile();
    if (mobile) {
        // Téléphone : le nom de la semaine au-dessus des boutons.
        m_weekLabel->setAlignment(Qt::AlignCenter);
        m_weekLabel->setWordWrap(true);
        v->addWidget(m_weekLabel);
        nav->addWidget(prev);
        nav->addWidget(today, 1);
        nav->addWidget(next);
    } else {
        nav->addWidget(prev);
        nav->addWidget(m_weekLabel, 1, Qt::AlignCenter);
        nav->addWidget(today);
        nav->addWidget(next);
    }
    v->addLayout(nav);
    connect(prev, &QPushButton::clicked, this, [this] { setCurrentWeek(isoWeekKey(mondayOfWeek(m_week).addDays(-7))); });
    connect(next, &QPushButton::clicked, this, [this] { setCurrentWeek(isoWeekKey(mondayOfWeek(m_week).addDays(7))); });
    connect(today, &QPushButton::clicked, this, [this] { setCurrentWeek(isoWeekKey(QDate::currentDate())); });

    auto *stats = new QGridLayout;
    stats->setSpacing(12);
    m_statCounted = bigValue(QStringLiteral("0h00"), kAccent);
    m_statReal = bigValue(QStringLiteral("0h00"), theme::text);
    m_statNight = bigValue(QStringLiteral("0h00"), theme::warning);
    m_statBalance = bigValue(QStringLiteral("-35h00"), theme::success);
    const int statCols = mobile ? 2 : 4; // téléphone : 2 × 2
    stats->addWidget(statCard(tr("Total comptabilisé"), m_statCounted, tr("Objectif : 35h00")), 0, 0);
    stats->addWidget(statCard(tr("Heures réelles"), m_statReal), 1 / statCols, 1 % statCols);
    stats->addWidget(statCard(tr("Heures de nuit"), m_statNight), 2 / statCols, 2 % statCols);
    stats->addWidget(statCard(tr("Bilan base 35h"), m_statBalance, tr("Solde de la semaine")), 3 / statCols,
                     3 % statCols);
    v->addLayout(stats);

    auto *form = new QGroupBox(tr("AJOUTER UNE ENTRÉE"));
    auto *fv = new QVBoxLayout(form);
    m_formTitle = ui::label(QString(), "Muted");
    m_formTitle->hide();
    fv->addWidget(m_formTitle);
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(6);
    m_date = new QDateEdit(QDate::currentDate());
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
    m_type = new QComboBox;
    m_type->addItem(tr("Travaillé"), kWork);
    m_type->addItem(tr("Récupération"), kRecovery);
    m_night = new QComboBox;
    m_night->addItem(tr("Oui (x2)"), true);
    m_night->addItem(tr("Non (x1)"), false);
    m_start = new QTimeEdit(QTime(9, 0));
    m_start->setDisplayFormat(QStringLiteral("HH:mm"));
    m_end = new QTimeEdit(QTime(17, 0));
    m_end->setDisplayFormat(QStringLiteral("HH:mm"));
    m_break = new QSpinBox;
    m_break->setRange(0, 1440);
    m_break->setSingleStep(5);
    m_break->setValue(60);
    m_break->setSuffix(tr(" min"));
    m_category = new QComboBox;
    for (const QString &c : categories())
        m_category->addItem(QString(c).remove(QStringLiteral("Spectacle ")), c);
    m_role = new QComboBox;
    for (const QString &r : roles())
        m_role->addItem(roleEmoji(r) + QLatin1Char(' ') + r, r);
    m_show = new QLineEdit;
    m_show->setPlaceholderText(tr("ex : Tribute Indochine…"));
    m_patch = new QPlainTextEdit;
    m_patch->setPlaceholderText(tr("Ex : 12x OXO Color Zoom, 6x Briteq Hawk (15ch)…"));
    m_patch->setFixedHeight(56);
    // Téléphone : deux colonnes, remplies dans l'ordre (un champ large prend toute la ligne).
    int mobileCell = 0;
    auto add = [g, mobile, &mobileCell](int r, int c, const QString &label, QWidget *field, int span = 1) {
        if (mobile) {
            const int width = span > 1 ? 2 : 1;
            if (width == 2 && mobileCell % 2)
                ++mobileCell;
            r = mobileCell / 2;
            c = mobileCell % 2;
            span = width;
            mobileCell += width;
        }
        g->addWidget(ui::label(label, "Muted"), r * 2, c, 1, span);
        g->addWidget(field, r * 2 + 1, c, 1, span);
    };
    add(0, 0, tr("Date"), m_date);
    add(0, 1, tr("Type d'entrée"), m_type);
    add(0, 2, mobile ? tr("Nuit (22h-6h)") : tr("Majoration nuit (22h-6h)"), m_night);
    add(0, 3, tr("Début"), m_start);
    add(0, 4, tr("Fin"), m_end);
    add(0, 5, tr("Pause"), m_break);
    add(1, 0, tr("Catégorie"), m_category);
    add(1, 1, tr("Poste technique"), m_role, 2);
    add(1, 3, tr("Nom du spectacle"), m_show, 3);
    add(2, 0, tr("Patch & notes (optionnel)"), m_patch, 6);
    fv->addLayout(g);
    m_preview = ui::label(QString(), "Muted");
    m_preview->setWordWrap(true);
    fv->addWidget(m_preview);
    auto *btns = new QHBoxLayout;
    m_saveBtn = ui::button(tr("Enregistrer cette entrée"), QStringLiteral("save"), true);
    m_cancelEditBtn = ui::button(tr("Annuler la modification"));
    m_cancelEditBtn->hide();
    btns->addWidget(m_saveBtn, 1);
    btns->addWidget(m_cancelEditBtn);
    fv->addLayout(btns);
    v->addWidget(form);

    auto updatePreview = [this] {
        const ShiftCalc c = calculateShift(m_start->time().toString(QStringLiteral("HH:mm")),
                                           m_end->time().toString(QStringLiteral("HH:mm")), m_break->value(),
                                           m_type->currentData().toString(), m_night->currentData().toBool());
        m_preview->setText(tr("Aperçu : %1 comptées · réel %2 · nuit %3")
                               .arg(formatMinutes(c.countedMins), formatMinutes(c.realMins), formatMinutes(c.nightMins)));
    };
    connect(m_type, &QComboBox::currentIndexChanged, this, [this, updatePreview] {
        typeChanged();
        updatePreview();
    });
    connect(m_night, &QComboBox::currentIndexChanged, this, updatePreview);
    connect(m_start, &QTimeEdit::timeChanged, this, updatePreview);
    connect(m_end, &QTimeEdit::timeChanged, this, updatePreview);
    connect(m_break, &QSpinBox::valueChanged, this, updatePreview);
    connect(m_saveBtn, &QPushButton::clicked, this, &TempTaffPage::submitShift);
    connect(m_cancelEditBtn, &QPushButton::clicked, this, &TempTaffPage::cancelEdit);
    updatePreview();

    auto *listBox = new QGroupBox(tr("DÉTAIL DE LA SEMAINE"));
    auto *lv = new QVBoxLayout(listBox);
    m_table = new QTableWidget(0, 9);
    m_table->setHorizontalHeaderLabels({tr("Date"), tr("Horaires"), tr("Catégorie"), tr("Poste"), tr("Spectacle"),
                                        tr("Pause / nuit"), tr("Compté"), tr("Réel"), QString()});
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_table->setMinimumHeight(220);
    lv->addWidget(m_table);
    v->addWidget(listBox);
    v->addStretch(1);
    return w;
}

void TempTaffPage::typeChanged()
{
    const bool recovery = m_type->currentData().toString() == kRecovery;
    if (recovery)
        m_night->setCurrentIndex(1);
    m_night->setEnabled(!recovery);
}

void TempTaffPage::setCurrentWeek(const QString &weekKey)
{
    m_week = weekKey;
    renderWeek();
}

void TempTaffPage::renderWeek()
{
    if (!m_store)
        return;
    m_weekLabel->setText(weekLabel(m_week));
    const QList<Entry> entries = weekEntries(m_store->weeks(), m_week);
    m_table->setRowCount(0);
    for (const Entry &e : entries) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const QDate d = QDate::fromString(e.date, Qt::ISODate);
        auto item = [](const QString &t, const QColor &c = QColor()) {
            auto *it = new QTableWidgetItem(t);
            if (c.isValid())
                it->setForeground(c);
            return it;
        };
        m_table->setItem(row, 0, item(d.isValid() ? QLocale(QLocale::French).toString(d, QStringLiteral("ddd dd/MM")) : e.date));
        m_table->setItem(row, 1, item(QStringLiteral("%1 → %2").arg(e.start, e.end), kAccent));
        m_table->setItem(row, 2, e.isRecovery() ? item(tr("Repos"), theme::success)
                                                : item(e.category, categoryColor(e.category)));
        m_table->setItem(row, 3, item(e.raw.value(QLatin1String("role")).toString().isEmpty()
                                          ? tr("Poste")
                                          : roleEmoji(e.role) + QLatin1Char(' ') + e.role));
        auto *show = item(e.showName.isEmpty() ? QString() : QStringLiteral("🎭 ") + e.showName, theme::warning);
        if (!e.patch.isEmpty()) {
            show->setText(show->text() + QStringLiteral("  📝"));
            show->setToolTip(e.patch);
        }
        m_table->setItem(row, 4, show);
        QString pause = tr("Pause %1 min").arg(e.breakMins);
        if (e.nightMins > 0)
            pause += tr(" · nuit %1 %2").arg(formatMinutes(e.nightMins), e.nightMult ? QStringLiteral("(x2)") : QStringLiteral("(x1)"));
        m_table->setItem(row, 5, item(pause, theme::textMuted));
        auto *counted = item(formatMinutes(e.countedMins), kAccent);
        QFont bf = counted->font();
        bf.setBold(true);
        counted->setFont(bf);
        m_table->setItem(row, 6, counted);
        m_table->setItem(row, 7, item(formatMinutes(e.realMins), theme::textMuted));
        auto *actions = new QWidget;
        auto *ah = new QHBoxLayout(actions);
        ah->setContentsMargins(2, 0, 2, 0);
        auto *edit = ui::iconButton(QStringLiteral("pen"), tr("Modifier"));
        auto *del = ui::iconButton(QStringLiteral("trash"), tr("Supprimer"));
        ah->addWidget(edit);
        ah->addWidget(del);
        m_table->setCellWidget(row, 8, actions);
        const QString wk = e.weekKey, id = e.id;
        connect(edit, &QPushButton::clicked, this, [this, wk, id] { startEdit(wk, id); });
        connect(del, &QPushButton::clicked, this, [this, wk, id] { deleteEntry(wk, id); });
    }
    if (entries.isEmpty()) {
        m_table->insertRow(0);
        auto *empty = new QTableWidgetItem(tr("Aucun service sur %1.").arg(m_week));
        empty->setForeground(theme::textMuted);
        m_table->setItem(0, 0, empty);
        m_table->setSpan(0, 0, 1, 9);
    }
    const WeekTotals t = weekTotals(m_store->weeks(), m_week);
    m_statCounted->setText(formatMinutes(t.countedMins));
    m_statReal->setText(formatMinutes(t.realMins));
    m_statNight->setText(formatMinutes(t.nightMins));
    m_statBalance->setText((t.balanceMins >= 0 ? QStringLiteral("+") : QString()) + formatMinutes(t.balanceMins));
    m_statBalance->setStyleSheet(QStringLiteral("font-size: 20pt; font-weight: 800; color: %1;")
                                     .arg((t.balanceMins >= 0 ? theme::success : theme::warning).name()));
    m_globalBalance = globalBalance(m_store->weeks());
}

void TempTaffPage::renderRadar()
{
    if (!m_store)
        return;
    if (m_store->mode() == Store::Mode::Local) {
        m_radar->setText(tr("<span style='color:%1'>Le radar crew n'est disponible qu'avec un compte en ligne.</span>")
                             .arg(theme::textMuted.name()));
        return;
    }
    m_radar->setText(radarHtml(m_store->radar(), m_store->user()));
}

void TempTaffPage::fillShift(const QDate &date, const QString &type, bool nightMult, const QString &start,
                             const QString &end, int breakMins, const QString &category, const QString &role,
                             const QString &show, const QString &patch)
{
    m_date->setDate(date);
    m_type->setCurrentIndex(qMax(0, m_type->findData(type)));
    m_night->setCurrentIndex(nightMult ? 0 : 1);
    typeChanged();
    m_start->setTime(QTime::fromString(start, QStringLiteral("HH:mm")));
    m_end->setTime(QTime::fromString(end, QStringLiteral("HH:mm")));
    m_break->setValue(breakMins);
    m_category->setCurrentIndex(qMax(0, m_category->findData(category)));
    m_role->setCurrentIndex(qMax(0, m_role->findData(role)));
    m_show->setText(show);
    m_patch->setPlainText(patch);
}

void TempTaffPage::submitShift()
{
    if (!m_store || !m_store->isLoggedIn())
        return;
    const QString id = m_editingId.isEmpty() ? newShiftId() : m_editingId;
    const QJsonObject shift = makeShift(id, m_date->date(), m_type->currentData().toString(),
                                        m_night->currentData().toBool(), m_start->time().toString(QStringLiteral("HH:mm")),
                                        m_end->time().toString(QStringLiteral("HH:mm")), m_break->value(),
                                        m_category->currentData().toString(), m_role->currentData().toString(),
                                        m_show->text().trimmed(), m_patch->toPlainText().trimmed());
    const QString target = isoWeekKey(m_date->date());
    m_saveBtn->setEnabled(false);
    setBusy(true, tr("Enregistrement…"));
    m_store->saveShift(shift, [this, target](bool ok, const QString &err) {
        m_saveBtn->setEnabled(true);
        setBusy(false);
        if (!ok) {
            toast(err, true);
            return;
        }
        toast(m_editingId.isEmpty() ? tr("Entrée enregistrée.") : tr("Entrée modifiée."));
        cancelEdit();
        setCurrentWeek(target);
    });
}

void TempTaffPage::startEdit(const QString &weekKey, const QString &id)
{
    for (const Entry &e : weekEntries(m_store->weeks(), weekKey)) {
        if (e.id != id)
            continue;
        m_editingId = id;
        fillShift(QDate::fromString(e.date, Qt::ISODate), e.type, e.nightMult, e.start, e.end, e.breakMins,
                  e.raw.value(QLatin1String("category")).toString(), e.raw.value(QLatin1String("role")).toString(),
                  e.showName, e.patch);
        m_formTitle->setText(tr("Modification de l'entrée du %1").arg(e.date));
        m_formTitle->show();
        m_saveBtn->setText(tr("Enregistrer les modifications"));
        m_cancelEditBtn->show();
        return;
    }
}

void TempTaffPage::cancelEdit()
{
    m_editingId.clear();
    m_formTitle->hide();
    m_saveBtn->setText(tr("Enregistrer cette entrée"));
    m_cancelEditBtn->hide();
    m_show->clear();
    m_patch->clear();
}

void TempTaffPage::deleteEntry(const QString &weekKey, const QString &id)
{
    if (QMessageBox::question(this, tr("Supprimer"), tr("Supprimer cette entrée ?")) != QMessageBox::Yes)
        return;
    setBusy(true, tr("Suppression…"));
    m_store->deleteShift(weekKey, id, [this](bool ok, const QString &err) {
        setBusy(false);
        if (!ok)
            toast(err, true);
        else
            toast(tr("Entrée supprimée."));
    });
}

// ---------------------------------------------------------------------------
// Statistiques
// ---------------------------------------------------------------------------
QWidget *TempTaffPage::buildStatsTab()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(4, 10, 8, 10);
    v->setSpacing(14);

    auto *solde = new QFrame;
    solde->setObjectName(QStringLiteral("Card"));
    const bool mobile = platform::isMobile();
    const auto rowDirection = mobile ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    auto *sh = new QBoxLayout(rowDirection, solde);
    sh->setContentsMargins(mobile ? 14 : 20, 16, mobile ? 14 : 20, 16);
    auto *left = new QVBoxLayout;
    left->addWidget(ui::label(tr("SOLDE GLOBAL D'HEURES SUPP"), "SectionTitle"));
    left->addWidget(ui::label(tr("Différence exacte entre tes heures cumulées et la base de 35h (par semaine saisie)."),
                              "Muted"));
    auto *valRow = new QHBoxLayout;
    m_globalValue = bigValue(QStringLiteral("0h00"), theme::success);
    m_globalPill = new QLabel;
    valRow->addWidget(m_globalValue);
    valRow->addWidget(m_globalPill);
    valRow->addStretch(1);
    left->addLayout(valRow);
    sh->addLayout(left, 1);
    auto *rateBox = new QFormLayout;
    m_rate = new QDoubleSpinBox;
    m_rate->setRange(0, 1000);
    m_rate->setDecimals(2);
    m_rate->setSingleStep(0.1);
    m_rate->setSuffix(QStringLiteral(" €/h"));
    m_rate->setValue(QSettings().value(QStringLiteral("temptaff/rate"), 0.0).toDouble());
    m_salary = new QLabel(QStringLiteral("0.00 €"));
    m_salary->setStyleSheet(QStringLiteral("font-size: 14pt; font-weight: 700; color: %1;").arg(theme::success.name()));
    rateBox->addRow(tr("Taux horaire net"), m_rate);
    rateBox->addRow(tr("Valeur estimée"), m_salary);
    sh->addLayout(rateBox);
    v->addWidget(solde);
    connect(m_rate, &QDoubleSpinBox::valueChanged, this, [this](double r) {
        QSettings().setValue(QStringLiteral("temptaff/rate"), r);
        updateSalary();
    });

    auto *box = new QGroupBox(tr("ANALYSES && EXPORTS"));
    auto *bv = new QVBoxLayout(box);
    auto *top = new QHBoxLayout;
    m_periodGroup = new QButtonGroup(this);
    m_periodGroup->setExclusive(true);
    const QList<QPair<Period, QString>> periods = {{Period::Week, tr("1 semaine")},
                                                   {Period::Month, tr("1 mois")},
                                                   {Period::Year, tr("1 an")},
                                                   {Period::All, tr("Tout (5 ans)")}};
    for (const auto &p : periods) {
        auto *b = ui::button(p.second);
        b->setCheckable(true);
        b->setChecked(p.first == m_period);
        m_periodGroup->addButton(b, int(p.first));
        top->addWidget(b);
    }
    connect(m_periodGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_period = Period(id);
        highlight(m_periodGroup->buttons());
        renderStats();
    });
    highlight(m_periodGroup->buttons());
    m_periodTotal = new QLabel;
    if (mobile) {
        bv->addLayout(top);
        bv->addWidget(m_periodTotal);
    } else {
        top->addStretch(1);
        top->addWidget(m_periodTotal);
        bv->addLayout(top);
    }
    auto *exports = new QBoxLayout(rowDirection);
    auto *pdf = ui::button(tr("📄 Générer le PDF (heures supp)"));
    auto *csv = ui::button(tr("📥 Exporter en CSV (Excel)"));
    exports->addWidget(pdf);
    exports->addWidget(csv);
    bv->addLayout(exports);
    connect(pdf, &QPushButton::clicked, this, &TempTaffPage::exportPdf);
    connect(csv, &QPushButton::clicked, this, &TempTaffPage::exportCsv);

    auto *charts = new QBoxLayout(rowDirection);
    m_bars = new BarChart;
    charts->addWidget(m_bars, 2);
    auto *pie = new QVBoxLayout;
    pie->addWidget(ui::label(tr("% heures supp par catégorie"), "SectionTitle"));
    m_donut = new DonutChart;
    pie->addWidget(m_donut, 1);
    m_donutLegend = new QLabel;
    m_donutLegend->setTextFormat(Qt::RichText);
    pie->addWidget(m_donutLegend);
    charts->addLayout(pie, 1);
    bv->addLayout(charts);

    auto *rankTop = new QHBoxLayout;
    rankTop->addWidget(ui::label(tr("Podium des spectacles"), "SectionTitle"));
    rankTop->addStretch(1);
    m_rankTotal = ui::button(tr("Par total"));
    m_rankOver = ui::button(tr("Par heures supp"));
    for (QPushButton *b : {m_rankTotal, m_rankOver})
        b->setCheckable(true);
    m_rankTotal->setChecked(true);
    auto *rankGroup = new QButtonGroup(this);
    rankGroup->addButton(m_rankTotal);
    rankGroup->addButton(m_rankOver);
    rankTop->addWidget(m_rankTotal);
    rankTop->addWidget(m_rankOver);
    bv->addLayout(rankTop);
    connect(m_rankTotal, &QPushButton::clicked, this, [this] {
        m_rankByOvertime = false;
        highlight({m_rankTotal, m_rankOver});
        renderStats();
    });
    connect(m_rankOver, &QPushButton::clicked, this, [this] {
        m_rankByOvertime = true;
        highlight({m_rankTotal, m_rankOver});
        renderStats();
    });
    highlight({m_rankTotal, m_rankOver});
    m_ranking = new QTableWidget(0, 5);
    m_ranking->setHorizontalHeaderLabels({QString(), tr("Spectacle"), tr("Services"), tr("Total"), tr("Heures supp")});
    m_ranking->verticalHeader()->hide();
    m_ranking->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_ranking->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_ranking->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_ranking->setMinimumHeight(180);
    bv->addWidget(m_ranking);
    v->addWidget(box);
    v->addStretch(1);
    return w;
}

void TempTaffPage::updateSalary()
{
    m_globalBalance = globalBalance(m_store ? m_store->weeks() : Weeks{});
    m_globalValue->setText(formatMinutes(m_globalBalance));
    const bool pos = m_globalBalance >= 0;
    m_globalValue->setStyleSheet(QStringLiteral("font-size: 24pt; font-weight: 800; color: %1;")
                                     .arg((pos ? theme::success : theme::danger).name()));
    ui::setPillState(m_globalPill, pos ? "ok" : "error", pos ? tr("À récupérer") : tr("Déficit"));
    const double value = std::max(0.0, m_globalBalance / 60.0) * m_rate->value();
    m_salary->setText(QString::number(value, 'f', 2) + QStringLiteral(" €"));
}

void TempTaffPage::renderStats()
{
    if (!m_store)
        return;
    updateSalary();
    const Series s = periodSeries(m_store->weeks(), m_period, QDate::currentDate());
    int total = 0;
    for (const Entry &e : s.entries)
        total += e.countedMins;
    ui::setPillState(m_periodTotal, "ok", tr("Total période : %1").arg(formatMinutes(total)));
    m_bars->setData(s.labels, s.normalHours, s.overtimeHours);
    const auto slices = overtimeByCategory(s.entries);
    m_donut->setData(slices);
    int tOv = 0;
    for (const auto &sl : slices)
        tOv += sl.second;
    QStringList legend;
    for (const auto &sl : slices)
        legend << QStringLiteral("<span style='color:%1'>●</span> %2 — <b>%3 %</b>")
                      .arg(categoryColor(sl.first).name(), sl.first.toHtmlEscaped(),
                           QString::number(100.0 * sl.second / tOv, 'f', 1));
    m_donutLegend->setText(legend.join(QStringLiteral("<br/>")));

    const QList<ShowRank> rank = showRanking(s.entries, m_rankByOvertime);
    m_ranking->setRowCount(0);
    for (int i = 0; i < rank.size(); ++i) {
        const ShowRank &r = rank.at(i);
        m_ranking->insertRow(i);
        const QString medal = i == 0 ? QStringLiteral("🥇") : i == 1 ? QStringLiteral("🥈") : i == 2 ? QStringLiteral("🥉") : QStringLiteral("#%1").arg(i + 1);
        m_ranking->setItem(i, 0, new QTableWidgetItem(medal));
        auto *name = new QTableWidgetItem(r.name);
        name->setForeground(categoryColor(r.category));
        m_ranking->setItem(i, 1, name);
        m_ranking->setItem(i, 2, new QTableWidgetItem(tr("%n service(s)", nullptr, r.count)));
        m_ranking->setItem(i, 3, new QTableWidgetItem(formatMinutes(r.countedMins)));
        auto *ov = new QTableWidgetItem(formatMinutes(r.overtimeMins));
        ov->setForeground(theme::warning);
        m_ranking->setItem(i, 4, ov);
    }
}

void TempTaffPage::exportPdf()
{
    const Series s = periodSeries(m_store->weeks(), m_period, QDate::currentDate());
    if (s.entries.isEmpty()) {
        toast(tr("Aucune donnée pour générer le PDF."), true);
        return;
    }
    const QString file = QFileDialog::getSaveFileName(
        this, tr("Relevé des heures supplémentaires"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("TempTaff_HeuresSupp_%1_%2.pdf").arg(m_store->user(), QDate::currentDate().toString(Qt::ISODate))),
        tr("PDF (*.pdf)"));
    if (file.isEmpty())
        return;
    QPdfWriter pdf(file);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setPageMargins(QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter);
    pdf.setTitle(tr("Relevé des heures supplémentaires — %1").arg(m_store->user()));
    QTextDocument doc;
    doc.setHtml(reportHtml(m_store->user(), periodName(m_period), s.entries));
    doc.setPageSize(pdf.pageLayout().paintRectPixels(pdf.resolution()).size());
    doc.print(&pdf);
    toast(tr("PDF enregistré : %1").arg(QDir::toNativeSeparators(file)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(file));
}

void TempTaffPage::exportCsv()
{
    const Series s = periodSeries(m_store->weeks(), m_period, QDate::currentDate());
    if (s.entries.isEmpty()) {
        toast(tr("Aucune donnée sur cette période."), true);
        return;
    }
    const QString file = QFileDialog::getSaveFileName(
        this, tr("Exporter en CSV"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("TempTaff_Spectacle_%1_%2.csv").arg(m_store->user(), QDate::currentDate().toString(Qt::ISODate))),
        tr("CSV (*.csv)"));
    if (file.isEmpty())
        return;
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(csvExport(s.entries).toUtf8()) < 0 || !f.commit()) {
        toast(tr("Impossible d'écrire %1.").arg(file), true);
        return;
    }
    toast(tr("CSV enregistré."));
}

// ---------------------------------------------------------------------------
// Données & site web
// ---------------------------------------------------------------------------
QWidget *TempTaffPage::buildDataTab()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(4, 10, 8, 10);
    v->setSpacing(14);

    auto *backup = new QGroupBox(tr("SAUVEGARDE LOCALE (JSON)"));
    auto *bv = new QVBoxLayout(backup);
    auto *hint = ui::label(tr("Exporte toutes tes semaines dans un fichier JSON (sans le PIN), ou importe un fichier "
                              "exporté depuis le logiciel ou le site. L'import ajoute les entrées manquantes sans "
                              "créer de doublons : pratique pour passer un compte « hors ligne » vers le compte en "
                              "ligne, ou si le réseau bloque Firebase."),
                           "Muted");
    hint->setWordWrap(true);
    bv->addWidget(hint);
    auto *bh = new QHBoxLayout;
    auto *exp = ui::button(tr("Exporter mes données…"), QStringLiteral("download"));
    auto *imp = ui::button(tr("Importer un fichier…"), QStringLiteral("upload"));
    bh->addWidget(exp);
    bh->addWidget(imp);
    bh->addStretch(1);
    bv->addLayout(bh);
    v->addWidget(backup);
    connect(exp, &QPushButton::clicked, this, &TempTaffPage::exportBackup);
    connect(imp, &QPushButton::clicked, this, &TempTaffPage::importBackup);

    auto *web = new QGroupBox(tr("SITE WEB TEMPTAFF"));
    auto *wv = new QVBoxLayout(web);
    auto *wh = ui::label(tr("Le site web (un seul fichier HTML) utilise la même base Firebase : un compte créé ici "
                            "fonctionne sur le site, et inversement. Tu peux l'ouvrir dans ton navigateur ou "
                            "l'enregistrer pour le mettre en ligne (GitHub Pages, Firebase Hosting…)."),
                         "Muted");
    wh->setWordWrap(true);
    wv->addWidget(wh);
    auto *wb = new QHBoxLayout;
    auto *open = ui::button(tr("Ouvrir le site dans le navigateur"), QStringLiteral("external"));
    auto *save = ui::button(tr("Enregistrer le site (index.html)…"), QStringLiteral("save"));
    wb->addWidget(open);
    wb->addWidget(save);
    wb->addStretch(1);
    wv->addLayout(wb);
    v->addWidget(web);
    connect(open, &QPushButton::clicked, this, &TempTaffPage::openWebVersion);
    connect(save, &QPushButton::clicked, this, &TempTaffPage::saveWebVersion);

    // La base Firebase se règle dans Paramètres → Comptes et clés (un seul endroit pour les clés).
    auto *fb = new QGroupBox(tr("BASE FIREBASE"));
    auto *fv = new QVBoxLayout(fb);
    auto *fbInfo = ui::label(QString(), "Muted");
    fbInfo->setWordWrap(true);
    auto showConfig = [fbInfo](const FirebaseConfig &c) {
        fbInfo->setText(tr("Projet utilisé : <b>%1</b>%2. Le projet et la clé web se modifient dans les Paramètres, "
                           "rubrique « Comptes et clés ».")
                            .arg(c.projectId.toHtmlEscaped(),
                                 c.projectId == FirebaseConfig{}.projectId ? tr(" (base du site TempTaff)") : QString()));
    };
    showConfig(m_config);
    fv->addWidget(fbInfo);
    auto *openSettings = ui::button(tr("Ouvrir les Paramètres"), QStringLiteral("settings"));
    openSettings->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    fv->addWidget(openSettings);
    auto *sec = ui::label(tr("Sécurité : les PIN des comptes créés par le site sont enregistrés tels quels dans "
                             "Firebase. Vérifie les règles Firestore de ton projet (console Firebase) pour que "
                             "personne ne puisse lire la collection « users »."),
                          "Muted");
    sec->setWordWrap(true);
    fv->addWidget(sec);
    v->addWidget(fb);
    connect(openSettings, &QPushButton::clicked, this,
            [] { emit AppEvents::instance()->settingsRequested(QStringLiteral("accounts")); });
    connect(AppEvents::instance(), &AppEvents::temptaffConfigChanged, this, [this, showConfig] {
        const FirebaseConfig c = loadFirebaseConfig();
        showConfig(c);
        if (c.projectId == m_config.projectId && c.apiKey == m_config.apiKey)
            return;
        QSettings().remove(QStringLiteral("temptaff/user"));
        setFirebaseConfig(c);
    });
    v->addStretch(1);
    return w;
}

void TempTaffPage::exportBackup()
{
    const QString file = QFileDialog::getSaveFileName(
        this, tr("Exporter les données TempTaff"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("TempTaff_%1_%2.json").arg(m_store->user(), QDate::currentDate().toString(Qt::ISODate))),
        tr("JSON (*.json)"));
    if (file.isEmpty())
        return;
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)
        || f.write(QJsonDocument(exportJson(m_store->user(), m_store->weeks())).toJson(QJsonDocument::Indented)) < 0
        || !f.commit()) {
        toast(tr("Impossible d'écrire %1.").arg(file), true);
        return;
    }
    toast(tr("Données exportées."));
}

void TempTaffPage::importBackup()
{
    const QString file = QFileDialog::getOpenFileName(this, tr("Importer des données TempTaff"), QString(),
                                                      tr("JSON (*.json)"));
    if (file.isEmpty())
        return;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        toast(f.errorString(), true);
        return;
    }
    Weeks incoming;
    QString err, from;
    if (!parseExport(QJsonDocument::fromJson(f.readAll()).object(), incoming, &from, &err)) {
        toast(err, true);
        return;
    }
    if (!from.isEmpty() && from != m_store->user()
        && QMessageBox::question(this, tr("Importer"),
                                 tr("Ce fichier vient du compte « %1 ». L'importer dans « %2 » ?").arg(from, m_store->user()))
               != QMessageBox::Yes)
        return;
    setBusy(true, tr("Import…"));
    m_store->importWeeks(incoming, [this](bool ok, const QString &e, int added) {
        setBusy(false);
        if (!ok)
            toast(e, true);
        else
            toast(tr("%n entrée(s) importée(s).", nullptr, added));
    });
}

QString TempTaffPage::webPageFile()
{
    return QDir(localDir()).filePath(QStringLiteral("site/index.html"));
}

void TempTaffPage::openWebVersion()
{
    const QString target = webPageFile();
    QDir().mkpath(QFileInfo(target).absolutePath());
    QFile::remove(target);
    if (!QFile::copy(QStringLiteral(":/web/temptaff/index.html"), target)) {
        toast(tr("Impossible de préparer le site."), true);
        return;
    }
    QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    QDesktopServices::openUrl(QUrl::fromLocalFile(target));
}

void TempTaffPage::saveWebVersion()
{
    const QString file = QFileDialog::getSaveFileName(
        this, tr("Enregistrer le site TempTaff"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("index.html")),
        tr("Page web (*.html)"));
    if (file.isEmpty())
        return;
    QFile::remove(file);
    if (!QFile::copy(QStringLiteral(":/web/temptaff/index.html"), file)) {
        toast(tr("Impossible d'écrire %1.").arg(file), true);
        return;
    }
    QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    toast(tr("Site enregistré."));
}

} // namespace mt
