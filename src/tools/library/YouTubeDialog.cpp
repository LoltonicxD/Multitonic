#include "tools/library/YouTubeDialog.h"

#include "core/Format.h"
#include "core/Ui.h"
#include "tools/library/YouTube.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDesktopServices>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QUrl>

namespace mt {

// ---------------------------------------------------------------------------
// YouTubeAccountWidget
// ---------------------------------------------------------------------------

YouTubeAccountWidget::YouTubeAccountWidget(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    auto *top = new QHBoxLayout;
    m_status = ui::label(QString());
    top->addWidget(m_status);
    top->addStretch();
    m_connect = ui::button(tr("Se connecter à YouTube"), QStringLiteral("imaging/youtube"), true);
    m_disconnect = ui::button(tr("Se déconnecter"));
    top->addWidget(m_disconnect);
    top->addWidget(m_connect);
    v->addLayout(top);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(14);
    m_clientId = new QLineEdit;
    m_clientId->setPlaceholderText(QStringLiteral("123456789-abc….apps.googleusercontent.com"));
    m_secret = new QLineEdit;
    m_secret->setEchoMode(QLineEdit::Password);
    m_secret->setPlaceholderText(QStringLiteral("GOCSPX-…"));
    form->addRow(tr("ID client OAuth"), m_clientId);
    form->addRow(tr("Secret client"), m_secret);
    v->addLayout(form);

    m_help = new QLabel(
        tr("<b>Créer vos identifiants (une seule fois, gratuit) :</b><ol style='margin-left:-20px'>"
           "<li>Sur <a href='https://console.cloud.google.com/'>console.cloud.google.com</a>, créez un projet.</li>"
           "<li>« API et services » → « Bibliothèque » : activez <b>YouTube Data API v3</b>.</li>"
           "<li>« Écran de consentement OAuth » : type <b>Externe</b>, puis ajoutez votre adresse Google dans "
           "<b>Utilisateurs test</b>.</li>"
           "<li>« Identifiants » → « Créer des identifiants » → <b>ID client OAuth</b>, type "
           "<b>Application de bureau</b>.</li>"
           "<li>Copiez l'ID client et le secret client ici, puis cliquez sur « Se connecter ».</li></ol>"
           "Tant que le projet n'a pas passé l'audit de Google, YouTube garde les vidéos envoyées par l'API en "
           "<b>privé</b> : vous pourrez les rendre publiques depuis YouTube Studio. En mode test, la connexion "
           "expire au bout de 7 jours."));
    m_help->setObjectName(QStringLiteral("Muted"));
    m_help->setWordWrap(true);
    m_help->setOpenExternalLinks(true);
    m_help->setTextFormat(Qt::RichText);
    v->addWidget(m_help);

    auto *account = youtube::Account::instance();
    m_clientId->setText(account->clientId());
    m_secret->setText(account->clientSecret());
    auto saveCredentials = [this, account] {
        if (m_clientId->text().trimmed() != account->clientId() || m_secret->text().trimmed() != account->clientSecret())
            account->setCredentials(m_clientId->text(), m_secret->text());
    };
    connect(m_clientId, &QLineEdit::editingFinished, this, saveCredentials);
    connect(m_secret, &QLineEdit::editingFinished, this, saveCredentials);
    connect(m_connect, &QPushButton::clicked, this, [account, saveCredentials] {
        saveCredentials();
        if (account->isBusy())
            account->cancelSignIn();
        else
            account->signIn();
    });
    connect(m_disconnect, &QPushButton::clicked, account, &youtube::Account::signOut);
    connect(account, &youtube::Account::stateChanged, this, &YouTubeAccountWidget::refresh);
    connect(account, &youtube::Account::signInFailed, this, [this](const QString &msg) {
        QMessageBox::warning(this, tr("Connexion YouTube"), msg);
    });
    refresh();
}

void YouTubeAccountWidget::refresh()
{
    auto *account = youtube::Account::instance();
    const bool busy = account->isBusy();
    const bool signedIn = account->isSignedIn();
    if (busy)
        ui::setPillState(m_status, "warn", tr("Terminez la connexion dans votre navigateur…"));
    else if (signedIn)
        ui::setPillState(m_status, "ok",
                         account->channelTitle().isEmpty() ? tr("Connecté à YouTube")
                                                           : tr("Connecté : %1").arg(account->channelTitle()));
    else if (account->hasCredentials())
        ui::setPillState(m_status, "warn", tr("Non connecté"));
    else
        ui::setPillState(m_status, "error", tr("Identifiants Google à renseigner"));
    m_connect->setText(busy ? tr("Annuler") : signedIn ? tr("Changer de compte") : tr("Se connecter à YouTube"));
    m_disconnect->setVisible(signedIn && !busy);
    m_help->setVisible(!signedIn);
}

// ---------------------------------------------------------------------------
// YouTubeDialog
// ---------------------------------------------------------------------------

YouTubeDialog::YouTubeDialog(const QString &videoPath, const QString &title, const QString &thumbnail, QWidget *parent)
    : QDialog(parent), m_path(videoPath), m_uploader(new youtube::Uploader(this))
{
    setWindowTitle(tr("Publier sur YouTube"));
    setMinimumSize(620, 640);
    resize(680, 780);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);
    root->addLayout(ui::pageHeader(QStringLiteral("imaging/youtube"), QColor(0xFF, 0x33, 0x33), tr("Publier sur YouTube"),
                                   tr("%1 · %2").arg(QFileInfo(videoPath).fileName(), fmt::size(QFileInfo(videoPath).size()))));

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(0, 0, 8, 0);

    auto *accountBox = new QGroupBox(tr("COMPTE"));
    auto *av = new QVBoxLayout(accountBox);
    m_account = new YouTubeAccountWidget;
    av->addWidget(m_account);
    v->addWidget(accountBox);

    auto *infoBox = new QGroupBox(tr("VIDÉO"));
    auto *f = new QFormLayout(infoBox);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setHorizontalSpacing(14);
    f->setVerticalSpacing(10);
    auto *titleRow = new QHBoxLayout;
    m_title = new QLineEdit(title.left(100));
    m_titleCount = ui::label(QString(), "Muted");
    titleRow->addWidget(m_title, 1);
    titleRow->addWidget(m_titleCount);
    m_description = new QPlainTextEdit;
    m_description->setPlaceholderText(tr("Présentez votre vidéo…"));
    m_description->setMinimumHeight(110);
    m_tags = new QLineEdit;
    m_tags->setPlaceholderText(tr("concert, live, 2026…"));
    m_category = new QComboBox;
    for (const auto &c : youtube::categories())
        m_category->addItem(c.second, c.first);
    f->addRow(tr("Titre"), titleRow);
    f->addRow(tr("Description"), m_description);
    f->addRow(tr("Mots-clés"), m_tags);
    f->addRow(tr("Catégorie"), m_category);
    v->addWidget(infoBox);

    auto *pubBox = new QGroupBox(tr("PUBLICATION"));
    auto *pf = new QFormLayout(pubBox);
    pf->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    pf->setHorizontalSpacing(14);
    pf->setVerticalSpacing(10);
    m_privacy = new QComboBox;
    m_privacy->addItem(tr("Privée"), QStringLiteral("private"));
    m_privacy->addItem(tr("Non répertoriée (accessible avec le lien)"), QStringLiteral("unlisted"));
    m_privacy->addItem(tr("Publique"), QStringLiteral("public"));
    m_schedule = new QCheckBox(tr("Programmer la mise en ligne publique"));
    m_publishAt = new QDateTimeEdit(QDateTime::currentDateTime().addDays(1));
    m_publishAt->setCalendarPopup(true);
    m_publishAt->setDisplayFormat(QStringLiteral("dd/MM/yyyy HH:mm"));
    auto *kids = new QHBoxLayout;
    m_kidsNo = new QRadioButton(tr("Non, elle n'est pas conçue pour les enfants"));
    m_kidsYes = new QRadioButton(tr("Oui"));
    auto *kidsGroup = new QButtonGroup(this);
    kidsGroup->addButton(m_kidsNo);
    kidsGroup->addButton(m_kidsYes);
    m_kidsNo->setChecked(true);
    kids->addWidget(m_kidsNo);
    kids->addWidget(m_kidsYes);
    kids->addStretch();
    auto *thumbRow = new QHBoxLayout;
    m_thumbnail = new QLineEdit(thumbnail);
    m_thumbnail->setPlaceholderText(tr("Facultatif — JPEG ou PNG, 1280 × 720, moins de 2 Mo"));
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir une image"));
    thumbRow->addWidget(m_thumbnail, 1);
    thumbRow->addWidget(browse);
    m_thumbPreview = new QLabel;
    m_thumbPreview->setFixedHeight(90);
    pf->addRow(tr("Visibilité"), m_privacy);
    pf->addRow(QString(), m_schedule);
    pf->addRow(tr("Date"), m_publishAt);
    pf->addRow(tr("Pour enfants ?"), kids);
    pf->addRow(tr("Miniature"), thumbRow);
    pf->addRow(QString(), m_thumbPreview);
    v->addWidget(pubBox);
    v->addStretch();
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->hide();
    m_statusLabel = ui::label(QString(), "Muted");
    m_statusLabel->setWordWrap(true);
    m_result = new QLabel;
    m_result->setOpenExternalLinks(true);
    m_result->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_result->hide();
    root->addWidget(m_progress);
    root->addWidget(m_statusLabel);
    root->addWidget(m_result);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    m_close = ui::button(tr("Fermer"));
    m_publish = ui::button(tr("Publier"), QStringLiteral("upload"), true);
    m_publish->setMinimumWidth(150);
    buttons->addWidget(m_close);
    buttons->addWidget(m_publish);
    root->addLayout(buttons);

    QSettings st;
    m_privacy->setCurrentIndex(qMax(0, m_privacy->findData(st.value("youtube/privacy", "private").toString())));
    m_category->setCurrentIndex(qMax(0, m_category->findData(st.value("youtube/category", "22").toString())));
    // Valeurs par défaut saisies dans Paramètres → Comptes et clés.
    m_description->setPlainText(st.value("youtube/defaultDescription").toString());
    m_tags->setText(st.value("youtube/defaultTags").toString());

    connect(m_title, &QLineEdit::textChanged, this, &YouTubeDialog::updateState);
    connect(m_schedule, &QCheckBox::toggled, this, &YouTubeDialog::updateState);
    connect(m_thumbnail, &QLineEdit::textChanged, this, &YouTubeDialog::updateState);
    connect(youtube::Account::instance(), &youtube::Account::stateChanged, this, &YouTubeDialog::updateState);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Miniature"), QFileInfo(m_path).absolutePath(),
                                                       tr("Images (*.jpg *.jpeg *.png)"));
        if (!f.isEmpty())
            m_thumbnail->setText(QDir::toNativeSeparators(f));
    });
    connect(m_close, &QPushButton::clicked, this, &YouTubeDialog::reject);
    connect(m_publish, &QPushButton::clicked, this, &YouTubeDialog::publish);
    connect(m_uploader, &youtube::Uploader::status, m_statusLabel, &QLabel::setText);
    connect(m_uploader, &youtube::Uploader::progress, this, [this](qint64 sent, qint64 total) {
        m_progress->setValue(total > 0 ? int(sent * 1000 / total) : 0);
        m_statusLabel->setText(tr("Envoi… %1 / %2").arg(fmt::size(sent), fmt::size(total)));
    });
    connect(m_uploader, &youtube::Uploader::failed, this, [this](const QString &msg) {
        m_progress->hide();
        m_statusLabel->setText(QStringLiteral("<span style='color:%1'>%2</span>").arg(theme::danger.name(), msg.toHtmlEscaped()));
        updateState();
    });
    connect(m_uploader, &youtube::Uploader::finished, this, [this](const QString &id, const QString &warning) {
        m_progress->setValue(1000);
        const QString url = youtube::watchUrl(id);
        m_statusLabel->setText(warning.isEmpty() ? tr("Vidéo publiée. YouTube la traite encore quelques minutes.")
                                                 : warning);
        m_result->setText(tr("<a href='%1'>%1</a> · <a href='https://studio.youtube.com/video/%2/edit'>Ouvrir dans "
                             "YouTube Studio</a>").arg(url, id));
        m_result->show();
        m_publish->hide();
        m_close->setText(tr("Terminé"));
        emit published(id);
        updateState();
    });
    updateState();
}

void YouTubeDialog::updateState()
{
    const int n = int(m_title->text().trimmed().size());
    m_titleCount->setText(QStringLiteral("%1/100").arg(n));
    m_titleCount->setStyleSheet(n > 100 ? QStringLiteral("color: %1;").arg(theme::danger.name()) : QString());
    m_publishAt->setEnabled(m_schedule->isChecked());
    m_privacy->setEnabled(!m_schedule->isChecked());
    const QString thumb = QDir::fromNativeSeparators(m_thumbnail->text().trimmed());
    QPixmap pm;
    if (!thumb.isEmpty() && pm.load(thumb))
        m_thumbPreview->setPixmap(pm.scaledToHeight(90, Qt::SmoothTransformation));
    else
        m_thumbPreview->clear();
    m_thumbPreview->setVisible(!m_thumbPreview->pixmap().isNull());
    const bool running = m_uploader->isRunning();
    m_publish->setEnabled(!running && youtube::Account::instance()->isSignedIn() && n > 0 && n <= 100);
    m_publish->setText(running ? tr("Envoi…") : tr("Publier"));
    m_close->setText(running ? tr("Annuler l'envoi") : m_result->isVisible() ? tr("Terminé") : tr("Fermer"));
}

void YouTubeDialog::publish()
{
    youtube::Metadata m;
    m.title = m_title->text();
    m.description = m_description->toPlainText();
    m.tags = m_tags->text().split(',', Qt::SkipEmptyParts);
    m.categoryId = m_category->currentData().toString();
    m.privacy = m_privacy->currentData().toString();
    m.madeForKids = m_kidsYes->isChecked();
    if (m_schedule->isChecked())
        m.publishAt = m_publishAt->dateTime();
    m.thumbnail = QDir::fromNativeSeparators(m_thumbnail->text().trimmed());
    const QString invalid = youtube::validate(m);
    if (!invalid.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("<span style='color:%1'>%2</span>").arg(theme::danger.name(), invalid.toHtmlEscaped()));
        return;
    }
    QSettings st;
    st.setValue("youtube/privacy", m.privacy);
    st.setValue("youtube/category", m.categoryId);
    m_result->hide();
    m_progress->setValue(0);
    m_progress->show();
    m_uploader->start(m_path, m);
    updateState();
}

void YouTubeDialog::reject()
{
    if (m_uploader->isRunning()) {
        if (QMessageBox::question(this, tr("Annuler l'envoi"), tr("Arrêter l'envoi de la vidéo vers YouTube ?"))
            != QMessageBox::Yes)
            return;
        m_uploader->cancel();
        return;
    }
    QDialog::reject();
}

// ---------------------------------------------------------------------------
// Proposition de publication après un import
// ---------------------------------------------------------------------------

bool askYouTubeOnImport()
{
    return QSettings().value("library/askYouTubeOnImport", true).toBool();
}

void setAskYouTubeOnImport(bool ask)
{
    QSettings().setValue("library/askYouTubeOnImport", ask);
}

YouTubeImportPrompt::YouTubeImportPrompt(const QStringList &videos, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Publier sur YouTube ?"));
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);
    root->addLayout(ui::pageHeader(QStringLiteral("imaging/youtube"), QColor(0xFF, 0x33, 0x33),
                                   tr("Publier sur YouTube ?"),
                                   tr("%n vidéo(s) ajoutée(s) au dépôt. Cochez celles à mettre en ligne.", nullptr,
                                      int(videos.size()))));
    m_list = new QListWidget;
    for (const QString &path : videos) {
        auto *it = new QListWidgetItem(QFileInfo(path).fileName());
        it->setToolTip(QDir::toNativeSeparators(path));
        it->setData(Qt::UserRole, path);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
        m_list->addItem(it);
    }
    m_list->setMaximumHeight(qBound(60, int(videos.size()) * 30 + 10, 260));
    root->addWidget(m_list);
    auto *note = ui::label(tr("Pour chaque vidéo cochée, vous pourrez saisir le titre, la description et la "
                              "visibilité avant l'envoi. Les images et les sons ne peuvent pas être publiés "
                              "sur YouTube tels quels."),
                           "Muted");
    note->setWordWrap(true);
    root->addWidget(note);
    m_dontAsk = new QCheckBox(tr("Ne plus me le demander après un import"));
    m_dontAsk->setToolTip(tr("Réactivable en bas du dépôt de médias."));
    root->addWidget(m_dontAsk);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *no = ui::button(tr("Non, garder dans le dépôt"));
    m_publish = ui::button(tr("Oui, publier"), QStringLiteral("imaging/youtube"), true);
    buttons->addWidget(no);
    buttons->addWidget(m_publish);
    root->addLayout(buttons);
    connect(no, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_publish, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemChanged, this, [this] { m_publish->setEnabled(!selectedVideos().isEmpty()); });
    m_publish->setDefault(true);
}

QStringList YouTubeImportPrompt::selectedVideos() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked)
            out << m_list->item(i)->data(Qt::UserRole).toString();
    return out;
}

bool YouTubeImportPrompt::dontAskAgain() const
{
    return m_dontAsk->isChecked();
}

YouTubeCredentialsDialog::YouTubeCredentialsDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Clés de l'API YouTube"));
    setMinimumWidth(600);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);
    root->addLayout(ui::pageHeader(QStringLiteral("imaging/youtube"), QColor(0xFF, 0x33, 0x33),
                                   tr("Connecter votre chaîne YouTube"),
                                   tr("Demandé une seule fois : Multitonic retient ces identifiants sur cet ordinateur.")));
    auto *account = new YouTubeAccountWidget;
    root->addWidget(account);
    auto *note = ui::label(tr("YouTube n'accepte pas d'envoi de vidéo avec une simple clé d'API : il faut l'ID et le "
                              "secret client OAuth de votre projet Google, puis autoriser Multitonic dans le navigateur. "
                              "Le secret et l'autorisation sont enregistrés chiffrés (Windows DPAPI), liés à votre "
                              "session Windows."),
                           "Muted");
    note->setWordWrap(true);
    root->addWidget(note);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *later = ui::button(tr("Plus tard"));
    auto *next = ui::button(tr("Continuer"), QString(), true);
    buttons->addWidget(later);
    buttons->addWidget(next);
    root->addLayout(buttons);
    auto *yt = youtube::Account::instance();
    auto refresh = [next, yt] { next->setEnabled(yt->isSignedIn() && !yt->isBusy()); };
    connect(yt, &youtube::Account::stateChanged, this, refresh);
    connect(yt, &youtube::Account::signedIn, this, &QDialog::accept);
    connect(later, &QPushButton::clicked, this, &QDialog::reject);
    connect(next, &QPushButton::clicked, this, &QDialog::accept);
    refresh();
}

} // namespace mt
