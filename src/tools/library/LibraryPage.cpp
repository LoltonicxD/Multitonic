#include "tools/library/LibraryPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/library/LibraryFilterModel.h"
#include "tools/library/MediaVault.h"
#include "tools/library/YouTubeDialog.h"
#include "tools/library/VideoCardDelegate.h"
#include "tools/library/VideoLibraryModel.h"
#include "tools/library/YouTube.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QUrl>

namespace mt {

namespace {

QPixmap roundedPreview(const QPixmap &src, const QSize &size)
{
    const qreal dpr = qApp->devicePixelRatio();
    QPixmap out(size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath path;
    path.addRoundedRect(QRectF(QPointF(0, 0), QSizeF(size)), 12, 12);
    p.setClipPath(path);
    if (src.isNull()) {
        QLinearGradient g(0, 0, size.width(), size.height());
        g.setColorAt(0, QColor(0x2A, 0x1F, 0x4D));
        g.setColorAt(1, QColor(0x10, 0x34, 0x46));
        p.fillRect(QRect(QPoint(0, 0), size), g);
        const QPixmap icon = icons::pixmap("film", QColor(255, 255, 255, 140), 40);
        p.drawPixmap((size.width() - 40) / 2, (size.height() - 40) / 2, icon);
    } else {
        p.fillRect(QRect(QPoint(0, 0), size), Qt::black);
        const QSizeF s = QSizeF(src.size()).scaled(QSizeF(size), Qt::KeepAspectRatioByExpanding);
        p.drawPixmap(QRectF((size.width() - s.width()) / 2, (size.height() - s.height()) / 2,
                            s.width(), s.height()), src, QRectF(src.rect()));
    }
    return out;
}

void revealInFileManager(const QString &path)
{
#if defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-R"), path});
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}

} // namespace

LibraryPage::LibraryPage(QWidget *parent)
    : ToolPage(parent),
      m_model(new VideoLibraryModel({}, this)),
      m_proxy(new LibraryFilterModel(this)),
      m_delegate(new VideoCardDelegate(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    m_proxy->setSourceModel(m_model);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(16);

    // ----- En-tête -----
    auto *header = ui::pageHeader(QStringLiteral("film"), theme::accent, tr("Dépôt de médias"),
                                  QString(), &m_subtitle);
    m_busy = ui::label(QString());
    ui::setPillState(m_busy, "warn", tr("Analyse en cours…"));
    m_busy->hide();
    header->addWidget(m_busy, 0, Qt::AlignVCenter);
    auto *importFolder = ui::button(tr("Importer un dossier"), QStringLiteral("folder"));
    auto *importFiles = ui::button(tr("Importer des médias"), QStringLiteral("plus"), true);
    header->addWidget(importFolder, 0, Qt::AlignVCenter);
    header->addWidget(importFiles, 0, Qt::AlignVCenter);
    root->addLayout(header);

    // ----- Dossier du dépôt -----
    auto *vaultBar = new QFrame;
    vaultBar->setObjectName(QStringLiteral("Card"));
    auto *vb = new QHBoxLayout(vaultBar);
    vb->setContentsMargins(14, 8, 10, 8);
    vb->setSpacing(10);
    auto *vaultIcon = new QLabel;
    vaultIcon->setPixmap(icons::pixmap("folder", theme::accent, 18));
    m_vaultLabel = ui::label(QString());
    m_vaultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_vaultLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_vaultButton = ui::button(tr("Changer…"));
    auto *vaultOpen = ui::iconButton(QStringLiteral("external"), tr("Ouvrir le dossier du dépôt"));
    auto *vaultSync = ui::iconButton(QStringLiteral("imaging/refresh-folder"),
                                     tr("Actualiser : ajoute les fichiers déposés dans le dossier"));
    vb->addWidget(vaultIcon);
    vb->addWidget(m_vaultLabel, 1);
    vb->addWidget(vaultSync);
    vb->addWidget(vaultOpen);
    vb->addWidget(m_vaultButton);
    root->addWidget(vaultBar);

    // ----- Barre de filtres -----
    auto *filters = new QHBoxLayout;
    filters->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Rechercher un titre, une étiquette, un codec, « 1080i », « image »…"));
    m_search->addAction(icons::icon("search", theme::textMuted), QLineEdit::LeadingPosition);
    m_search->setClearButtonEnabled(true);
    m_scope = new QComboBox;
    m_scope->addItem(icons::icon("film", theme::textMuted), tr("Tous les médias"));
    m_scope->addItem(icons::icon("star", theme::warning, true), tr("Favoris"));
    m_scope->addItem(icons::icon("alert", theme::warning), tr("Fichiers introuvables"));
    m_scope->addItem(icons::icon("film", theme::textMuted), tr("Vidéos"));
    m_scope->addItem(icons::icon("image", theme::textMuted), tr("Images"));
    m_scope->addItem(icons::icon("music", theme::textMuted), tr("Audio"));
    m_scope->addItem(icons::icon("imaging/youtube", QColor(0xFF, 0x44, 0x44)), tr("Publiés sur YouTube"));
    m_tagFilter = new QComboBox;
    m_tagFilter->setMinimumContentsLength(12);
    m_sort = new QComboBox;
    m_sort->addItem(tr("Plus récentes"));
    m_sort->addItem(tr("Plus anciennes"));
    m_sort->addItem(tr("Titre (A → Z)"));
    m_sort->addItem(tr("Durée"));
    m_sort->addItem(tr("Taille"));
    m_zoom = new QSlider(Qt::Horizontal);
    m_zoom->setRange(170, 360);
    m_zoom->setFixedWidth(110);
    m_zoom->setToolTip(tr("Taille des miniatures"));
    filters->addWidget(m_search, 1);
    filters->addWidget(m_scope);
    filters->addWidget(m_tagFilter);
    filters->addWidget(m_sort);
    filters->addSpacing(6);
    filters->addWidget(m_zoom);
    root->addLayout(filters);

    // ----- Contenu : grille + détails -----
    m_stack = new QStackedWidget;

    auto *empty = new QFrame;
    empty->setObjectName(QStringLiteral("ComingSoonCard"));
    auto *ev = new QVBoxLayout(empty);
    ev->addStretch();
    auto *logo = new QLabel;
    logo->setPixmap(icons::pixmap("upload", theme::accent, 56));
    logo->setAlignment(Qt::AlignCenter);
    ev->addWidget(logo);
    auto *t1 = ui::label(tr("Votre dépôt est vide"), "SectionTitle");
    t1->setAlignment(Qt::AlignCenter);
    ev->addWidget(t1);
    auto *t2 = ui::label(tr("Glissez-déposez des vidéos, images, sons ou dossiers ici,\n"
                            "ou utilisez « Importer des médias ». Ils sont enregistrés dans le dossier du dépôt\n"
                            "et réapparaissent à chaque ouverture de Multitonic."), "Muted");
    t2->setAlignment(Qt::AlignCenter);
    ev->addWidget(t2);
    ev->addStretch();
    m_stack->addWidget(empty);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    m_view = new QListView;
    m_view->setModel(m_proxy);
    m_view->setItemDelegate(m_delegate);
    m_view->setViewMode(QListView::IconMode);
    m_view->setResizeMode(QListView::Adjust);
    m_view->setMovement(QListView::Static);
    m_view->setUniformItemSizes(true);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setMouseTracking(true);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setSpacing(0);
    splitter->addWidget(m_view);
    splitter->addWidget(buildDetails());
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({800, 330});
    m_stack->addWidget(splitter);
    root->addWidget(m_stack, 1);

    // ----- Pied -----
    auto *footer = new QHBoxLayout;
    m_copyToVault = new QCheckBox(tr("Enregistrer une copie des médias importés dans le dossier du dépôt"));
    m_copyToVault->setToolTip(tr("Recommandé : vos médias restent disponibles même si l'original est déplacé ou "
                                 "supprimé (clé USB, téléchargements…). Sinon, Multitonic référence les fichiers "
                                 "là où ils se trouvent."));
    footer->addWidget(m_copyToVault);
    m_askYouTube = new QCheckBox(tr("Proposer la publication sur YouTube après un import"));
    m_askYouTube->setToolTip(tr("Après chaque import de vidéos, Multitonic vous demande si vous voulez les "
                                "mettre en ligne sur votre chaîne YouTube."));
    footer->addSpacing(16);
    footer->addWidget(m_askYouTube);
    footer->addStretch();
    auto *ffmpegHint = ui::label(QString(), "Muted");
    footer->addWidget(ffmpegHint);
    root->addLayout(footer);

    // ----- Connexions -----
    QSettings st;
    m_copyToVault->setChecked(st.value("library/copyToVault", true).toBool());
    m_askYouTube->setChecked(askYouTubeOnImport());
    m_zoom->setValue(st.value("library/cardWidth", 236).toInt());
    m_sort->setCurrentIndex(st.value("library/sort", 0).toInt());
    m_delegate->setCardWidth(m_zoom->value());
    m_proxy->setSortMode(LibraryFilterModel::SortMode(m_sort->currentIndex()));

    connect(importFiles, &QPushButton::clicked, this, [this] {
        auto exts = [](const QStringList &list) { return QStringLiteral("*.") + list.join(QStringLiteral(" *.")); };
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Importer des médias"), QSettings().value("library/lastDir").toString(),
            tr("Médias (%1);;Vidéos (%2);;Images (%3);;Audio (%4);;Tous les fichiers (*)")
                .arg(exts(vault::mediaExtensions()), exts(vault::videoExtensions()), exts(vault::imageExtensions()),
                     exts(vault::audioExtensions())));
        if (!files.isEmpty()) {
            QSettings().setValue("library/lastDir", QFileInfo(files.first()).absolutePath());
            importPaths(files);
        }
    });
    connect(importFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Importer un dossier"),
                                                              QSettings().value("library/lastDir").toString());
        if (!dir.isEmpty())
            importPaths({dir});
    });
    connect(m_copyToVault, &QCheckBox::toggled, this,
            [](bool on) { QSettings().setValue("library/copyToVault", on); });
    connect(m_askYouTube, &QCheckBox::toggled, this, [](bool on) { setAskYouTubeOnImport(on); });
    // Différé : la question s'affiche une fois l'import entièrement terminé.
    connect(m_model, &VideoLibraryModel::mediaImported, this, &LibraryPage::offerYouTubePublish, Qt::QueuedConnection);
    connect(m_search, &QLineEdit::textChanged, m_proxy, &LibraryFilterModel::setSearchText);
    connect(m_scope, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_proxy->setScope(LibraryFilterModel::Scope(i));
        updateCounts();
    });
    connect(m_tagFilter, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_proxy->setTag(i <= 0 ? QString() : m_tagFilter->itemText(i));
        updateCounts();
    });
    connect(m_sort, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_proxy->setSortMode(LibraryFilterModel::SortMode(i));
        QSettings().setValue("library/sort", i);
    });
    connect(m_zoom, &QSlider::valueChanged, this, [this](int w) {
        m_delegate->setCardWidth(w);
        QSettings().setValue("library/cardWidth", w);
        m_view->doItemsLayout();
    });
    connect(m_model, &VideoLibraryModel::busyChanged, m_busy, &QWidget::setVisible);
    connect(m_model, &VideoLibraryModel::importFinished, this, [this](int added) {
        emit AppEvents::instance()->statusMessage(
            added > 0 ? QObject::tr("%n média(s) ajouté(s) au dépôt.", nullptr, added)
                      : QObject::tr("Aucun nouveau média à importer."));
        refreshTagFilter();
    });
    connect(m_model, &VideoLibraryModel::vaultSynced, this, [this](int added) {
        if (added > 0)
            emit AppEvents::instance()->statusMessage(
                tr("%n nouveau(x) fichier(s) trouvé(s) dans le dossier du dépôt.", nullptr, added));
        updateCounts();
    });
    connect(m_vaultButton, &QPushButton::clicked, this, &LibraryPage::chooseVaultDirectory);
    connect(vaultSync, &QPushButton::clicked, m_model, &VideoLibraryModel::syncVault);
    connect(vaultOpen, &QPushButton::clicked, this, [this] {
        const QString dir = m_model->vaultDirectory();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    connect(AppEvents::instance(), &AppEvents::vaultDirectoryChanged, this, [this] {
        m_model->setVaultDirectory(m_model->vaultDirectory());
        updateVaultBar();
    });
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, &LibraryPage::updateCounts);
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, this, &LibraryPage::updateCounts);
    connect(m_proxy, &QAbstractItemModel::modelReset, this, &LibraryPage::updateCounts);
    connect(m_proxy, &QAbstractItemModel::layoutChanged, this, &LibraryPage::updateCounts);
    connect(m_model, &QAbstractItemModel::dataChanged, this, [this] {
        updateCounts();
        updateDetails();
    });
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &LibraryPage::updateDetails);
    connect(m_view, &QListView::doubleClicked, this, &LibraryPage::playSelected);
    connect(m_view, &QWidget::customContextMenuRequested, this, &LibraryPage::showContextMenu);

    auto *del = new QShortcut(QKeySequence::Delete, m_view);
    connect(del, &QShortcut::activated, this, &LibraryPage::removeSelected);
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, m_search, qOverload<>(&QWidget::setFocus));

    auto updateFfmpegHint = [ffmpegHint] {
        ffmpegHint->setText(ffmpeg::isAvailable()
                                ? QString()
                                : tr("⚠ FFmpeg introuvable : pas de miniatures ni de métadonnées."));
    };
    updateFfmpegHint();
    connect(AppEvents::instance(), &AppEvents::ffmpegConfigurationChanged, this, [this, updateFfmpegHint] {
        updateFfmpegHint();
        m_model->refreshMetadata();
    });

    m_model->load();
    // Le dossier du dépôt est relu à chaque démarrage puis surveillé.
    if (vault::directoryChosen() || QFileInfo(m_model->vaultDirectory()).isDir()) {
        m_model->setWatchVault(true);
        m_model->syncVault();
    }
    refreshTagFilter();
    updateCounts();
    updateDetails();
    updateVaultBar();
}

void LibraryPage::updateVaultBar()
{
    const QString dir = QDir::toNativeSeparators(m_model->vaultDirectory());
    if (vault::directoryChosen()) {
        m_vaultLabel->setText(tr("Dossier du dépôt : <b>%1</b>").arg(dir.toHtmlEscaped()));
        m_vaultButton->setText(tr("Changer…"));
        m_vaultButton->setProperty("primary", false);
    } else {
        m_vaultLabel->setText(tr("Choisissez le dossier où le dépôt enregistre vos médias (proposé : %1)")
                                  .arg(dir.toHtmlEscaped()));
        m_vaultButton->setText(tr("Choisir le dossier…"));
        m_vaultButton->setProperty("primary", true);
    }
    m_vaultButton->style()->unpolish(m_vaultButton);
    m_vaultButton->style()->polish(m_vaultButton);
}

void LibraryPage::chooseVaultDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier du dépôt de médias"),
                                                          m_model->vaultDirectory());
    if (dir.isEmpty())
        return;
    m_model->setVaultDirectory(dir);
    m_model->setWatchVault(true);
    emit AppEvents::instance()->vaultDirectoryChanged();
    updateVaultBar();
}

bool LibraryPage::ensureVaultChosen()
{
    if (vault::directoryChosen())
        return true;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(tr("Dossier du dépôt"));
    box.setText(tr("Où enregistrer vos médias ?"));
    box.setInformativeText(tr("Multitonic copie les médias importés dans ce dossier et les y retrouve à chaque "
                              "démarrage.\n\nProposé : %1")
                               .arg(QDir::toNativeSeparators(m_model->vaultDirectory())));
    QPushButton *keep = box.addButton(tr("Utiliser ce dossier"), QMessageBox::AcceptRole);
    QPushButton *other = box.addButton(tr("Choisir un autre dossier…"), QMessageBox::ActionRole);
    box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() == keep) {
        m_model->setVaultDirectory(m_model->vaultDirectory());
    } else if (box.clickedButton() == other) {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier du dépôt de médias"),
                                                              m_model->vaultDirectory());
        if (dir.isEmpty())
            return false;
        m_model->setVaultDirectory(dir);
    } else {
        return false;
    }
    QDir().mkpath(m_model->vaultDirectory());
    m_model->setWatchVault(true);
    emit AppEvents::instance()->vaultDirectoryChanged();
    updateVaultBar();
    return true;
}

QWidget *LibraryPage::buildDetails()
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    card->setMinimumWidth(340);
    card->setMaximumWidth(420);
    auto *outer = new QVBoxLayout(card);
    outer->setContentsMargins(0, 0, 0, 0);
    m_detailsStack = new QStackedWidget;
    m_detailsStack->setStyleSheet(QStringLiteral("QStackedWidget { background: transparent; }"));
    outer->addWidget(m_detailsStack);

    auto *none = ui::label(tr("Sélectionnez un média\npour voir ses détails."), "Muted");
    none->setAlignment(Qt::AlignCenter);
    m_detailsStack->addWidget(none);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(12);

    m_preview = new QLabel;
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setCursor(Qt::PointingHandCursor);
    m_preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_preview->setToolTip(tr("Lire la vidéo"));
    m_preview->installEventFilter(this);
    v->addWidget(m_preview);

    m_title = new QLineEdit;
    m_title->setStyleSheet(QStringLiteral("font-size: 13pt; font-weight: 700; background: transparent; border-color: transparent;"));
    m_title->setToolTip(tr("Cliquez pour renommer"));
    v->addWidget(m_title);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    auto *play = ui::button(tr("Lire"), QStringLiteral("play"), true);
    m_playButton = play;
    auto *convert = ui::button(tr("Convertir"), QStringLiteral("convert"));
    m_youtubeButton = ui::button(tr("Publier sur YouTube"), QStringLiteral("imaging/youtube"));
    m_favoriteButton = ui::iconButton(QStringLiteral("star"), tr("Favori"));
    auto *reveal = ui::iconButton(QStringLiteral("folder"), tr("Afficher dans le dossier"));
    auto *remove = ui::iconButton(QStringLiteral("trash"), tr("Retirer du dépôt"));
    actions->addWidget(play, 1);
    actions->addWidget(convert, 1);
    actions->addWidget(m_favoriteButton);
    actions->addWidget(reveal);
    actions->addWidget(remove);
    v->addLayout(actions);
    v->addWidget(m_youtubeButton);

    v->addWidget(ui::label(tr("ÉTIQUETTES"), "SidebarSection"));
    m_tags = new QLineEdit;
    m_tags->setPlaceholderText(tr("vacances, famille, 2024…"));
    m_tags->addAction(icons::icon("tag", theme::textMuted), QLineEdit::LeadingPosition);
    v->addWidget(m_tags);

    v->addWidget(ui::label(tr("INFORMATIONS"), "SidebarSection"));
    m_infoForm = new QFormLayout;
    m_infoForm->setHorizontalSpacing(16);
    m_infoForm->setVerticalSpacing(7);
    m_infoForm->setLabelAlignment(Qt::AlignLeft);
    v->addLayout(m_infoForm);
    v->addStretch();
    scroll->setWidget(content);
    m_detailsStack->addWidget(scroll);

    connect(play, &QPushButton::clicked, this, &LibraryPage::playSelected);
    connect(convert, &QPushButton::clicked, this, &LibraryPage::convertSelected);
    connect(m_youtubeButton, &QPushButton::clicked, this, &LibraryPage::publishSelected);
    connect(m_favoriteButton, &QPushButton::clicked, this, &LibraryPage::toggleFavorite);
    connect(reveal, &QPushButton::clicked, this, &LibraryPage::revealSelected);
    connect(remove, &QPushButton::clicked, this, &LibraryPage::removeSelected);
    connect(m_title, &QLineEdit::editingFinished, this, [this] {
        const int row = currentSourceRow();
        if (row >= 0 && m_title->text() != m_model->item(row).title)
            m_model->setTitle(row, m_title->text());
    });
    connect(m_tags, &QLineEdit::editingFinished, this, [this] {
        const int row = currentSourceRow();
        if (row < 0)
            return;
        const QStringList tags = m_tags->text().split(',', Qt::SkipEmptyParts);
        if (tags != m_model->item(row).tags) {
            m_model->setTags(row, tags);
            refreshTagFilter();
        }
    });
    return card;
}

void LibraryPage::openFiles(const QStringList &files)
{
    importPaths(files);
}

void LibraryPage::importPaths(const QStringList &paths)
{
    const QStringList media = VideoLibraryModel::collectMedia(paths);
    if (media.isEmpty()) {
        emit AppEvents::instance()->statusMessage(tr("Aucun fichier vidéo, image ou audio reconnu."));
        return;
    }
    if (m_copyToVault->isChecked() && !ensureVaultChosen())
        return;
    m_model->importFiles(media, m_copyToVault->isChecked());
}

QList<int> LibraryPage::selectedSourceRows() const
{
    QList<int> rows;
    for (const QModelIndex &idx : m_view->selectionModel()->selectedIndexes())
        rows << m_proxy->mapToSource(idx).row();
    return rows;
}

int LibraryPage::currentSourceRow() const
{
    const QModelIndexList sel = m_view->selectionModel()->selectedIndexes();
    if (sel.isEmpty())
        return -1;
    return m_proxy->mapToSource(sel.first()).row();
}

void LibraryPage::updateCounts()
{
    const int total = m_model->rowCount();
    const int shown = m_proxy->rowCount();
    double duration = 0;
    qint64 size = 0;
    for (int i = 0; i < total; ++i) {
        duration += m_model->item(i).info.duration;
        size += m_model->item(i).info.size;
    }
    QString text = tr("%n média(s)", nullptr, total);
    if (total > 0)
        text += duration > 0 ? QStringLiteral(" · %1 · %2").arg(fmt::duration(duration), fmt::size(size))
                             : QStringLiteral(" · %1").arg(fmt::size(size));
    if (shown != total)
        text += tr(" · %1 affichée(s)").arg(shown);
    m_subtitle->setText(text);
    m_stack->setCurrentIndex(total == 0 ? 0 : 1);
}

void LibraryPage::refreshTagFilter()
{
    const QString current = m_tagFilter->currentIndex() > 0 ? m_tagFilter->currentText() : QString();
    const QSignalBlocker block(m_tagFilter);
    m_tagFilter->clear();
    m_tagFilter->addItem(icons::icon("tag", theme::textMuted), tr("Toutes les étiquettes"));
    for (const QString &t : m_model->allTags())
        m_tagFilter->addItem(icons::icon("tag", theme::accentAlt), t);
    const int i = m_tagFilter->findText(current);
    m_tagFilter->setCurrentIndex(i > 0 ? i : 0);
    if (i <= 0)
        m_proxy->setTag({});
    m_tagFilter->setVisible(m_tagFilter->count() > 1);
}

void LibraryPage::updateDetails()
{
    const int row = currentSourceRow();
    if (row < 0) {
        m_detailsStack->setCurrentIndex(0);
        return;
    }
    m_detailsStack->setCurrentIndex(1);
    const VideoItem &v = m_model->item(row);
    const QModelIndex idx = m_model->index(row);

    const int w = qMax(200, m_detailsStack->width() - 48);
    m_preview->setPixmap(roundedPreview(idx.data(VideoLibraryModel::ThumbnailRole).value<QPixmap>(),
                                        QSize(w, w * 9 / 16)));
    m_preview->setFixedHeight(w * 9 / 16);
    if (!m_title->hasFocus())
        m_title->setText(v.title);
    if (!m_tags->hasFocus())
        m_tags->setText(v.tags.join(QStringLiteral(", ")));
    m_favoriteButton->setIcon(v.favorite ? icons::icon("star", theme::warning, true)
                                         : icons::icon("star", theme::text));
    m_favoriteButton->setToolTip(v.favorite ? tr("Retirer des favoris") : tr("Ajouter aux favoris"));
    const bool isVideo = v.kind() == int(vault::Kind::Video);
    const bool isImage = v.kind() == int(vault::Kind::Image);
    m_youtubeButton->setVisible(isVideo);
    m_youtubeButton->setEnabled(!v.missing);
    m_youtubeButton->setText(v.youtubeId.isEmpty() ? tr("Publier sur YouTube") : tr("Publier à nouveau sur YouTube"));
    m_playButton->setText(isImage ? tr("Ouvrir") : tr("Lire"));

    while (m_infoForm->rowCount() > 0)
        m_infoForm->removeRow(0);
    auto add = [this](const QString &label, const QString &value, const QColor &color = theme::text) {
        auto *l = ui::label(label, "Muted");
        // Espaces insécables de largeur nulle : les longs chemins peuvent passer à la ligne.
        QString shown = value.isEmpty() ? QStringLiteral("—") : value;
        for (const QChar sep : {QChar('/'), QChar('\\'), QChar('_')})
            shown.replace(sep, QString(sep) + QChar(0x200B));
        auto *val = new QLabel(shown);
        val->setWordWrap(true);
        val->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        val->setTextInteractionFlags(Qt::TextSelectableByMouse);
        val->setStyleSheet(QStringLiteral("color: %1;").arg(color.name()));
        m_infoForm->addRow(l, val);
    };
    const MediaInfo &i = v.info;
    if (v.missing)
        add(tr("État"), tr("Fichier introuvable"), theme::warning);
    if (!isImage)
        add(tr("Durée"), fmt::duration(i.duration));
    if (i.hasVideo && !isImage) {
        add(tr("Résolution"), QStringLiteral("%1 × %2  (%3)").arg(i.width).arg(i.height).arg(i.scanLabel()));
        add(tr("Balayage"), i.isInterlaced() ? tr("Entrelacé (%1)").arg(i.fieldOrder == "tt" || i.fieldOrder == "tb"
                                                                         ? tr("trame haute d'abord")
                                                                         : tr("trame basse d'abord"))
                                             : tr("Progressif"));
        add(tr("Cadence"), i.fps > 0 ? tr("%1 images/s").arg(fmt::rate(i.fps)) : QString());
        add(tr("Codec vidéo"), prettyCodecName(i.videoCodec)
                                   + (i.videoProfile.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(i.videoProfile)));
        add(tr("Pixels"), i.pixelFormat);
    }
    if (i.hasAudio)
        add(tr("Audio"), QStringLiteral("%1 · %2 Hz · %3 canaux")
                             .arg(prettyCodecName(i.audioCodec)).arg(i.sampleRate).arg(i.channels));
    if (!isImage) {
        add(tr("Conteneur"), i.containerLabel());
        add(tr("Débit"), fmt::bitrate(i.bitrate));
    }
    add(tr("Taille"), fmt::size(i.size));
    if (isImage && v.imageSize.isValid())
        add(tr("Dimensions"), QStringLiteral("%1 × %2 px").arg(v.imageSize.width()).arg(v.imageSize.height()));
    add(tr("Ajouté le"), QLocale().toString(v.addedAt, QLocale::ShortFormat));
    if (!v.youtubeId.isEmpty()) {
        auto *l = ui::label(tr("YouTube"), "Muted");
        auto *link = new QLabel(QStringLiteral("<a href='%1'>%1</a>").arg(QStringLiteral("https://youtu.be/") + v.youtubeId)
                                + (v.youtubeAt.isValid() ? QStringLiteral("<br><span style='color:%1'>%2</span>")
                                                               .arg(theme::textMuted.name(),
                                                                    QLocale().toString(v.youtubeAt, QLocale::ShortFormat))
                                                         : QString()));
        link->setOpenExternalLinks(true);
        link->setWordWrap(true);
        m_infoForm->addRow(l, link);
    }
    add(tr("Emplacement"), QDir::toNativeSeparators(v.path), theme::textMuted);
}

void LibraryPage::playSelected()
{
    const int row = currentSourceRow();
    if (row >= 0)
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_model->item(row).path));
}

void LibraryPage::revealSelected()
{
    const int row = currentSourceRow();
    if (row >= 0)
        revealInFileManager(m_model->item(row).path);
}

void LibraryPage::convertSelected()
{
    QStringList files;
    for (int r : selectedSourceRows())
        if (!m_model->item(r).missing)
            files << m_model->item(r).path;
    if (!files.isEmpty())
        emit AppEvents::instance()->openToolRequested(QStringLiteral("converter"), files);
}

void LibraryPage::toggleFavorite()
{
    const QList<int> rows = selectedSourceRows();
    if (rows.isEmpty())
        return;
    const bool fav = !m_model->item(rows.first()).favorite;
    for (int r : rows)
        m_model->setFavorite(r, fav);
}

void LibraryPage::removeSelected()
{
    const QList<int> rows = selectedSourceRows();
    if (rows.isEmpty())
        return;
    bool anyInVault = false;
    for (int r : rows)
        anyInVault |= m_model->isInVault(m_model->item(r).path);

    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(tr("Retirer du dépôt"));
    box.setText(tr("Retirer %n média(s) du dépôt ?", nullptr, int(rows.size())));
    box.setInformativeText(anyInVault
                               ? tr("Certains médias sont enregistrés dans le dossier du dépôt. "
                                    "Voulez-vous aussi supprimer ces fichiers du disque ?")
                               : tr("Les fichiers d'origine ne sont pas supprimés."));
    QPushButton *removeOnly = box.addButton(tr("Retirer"), QMessageBox::AcceptRole);
    QPushButton *removeAndDelete = anyInVault
        ? box.addButton(tr("Retirer et supprimer les fichiers"), QMessageBox::DestructiveRole)
        : nullptr;
    box.addButton(tr("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(removeOnly);
    box.exec();
    if (box.clickedButton() == removeOnly)
        m_model->removeRows(rows, false);
    else if (removeAndDelete && box.clickedButton() == removeAndDelete)
        m_model->removeRows(rows, true);
    else
        return;
    refreshTagFilter();
    updateDetails();
}

void LibraryPage::showContextMenu(const QPoint &pos)
{
    const QModelIndex idx = m_view->indexAt(pos);
    if (!idx.isValid())
        return;
    if (!m_view->selectionModel()->isSelected(idx))
        m_view->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect);
    const int n = int(selectedSourceRows().size());
    QMenu menu(this);
    menu.addAction(icons::icon("play"), tr("Lire"), this, &LibraryPage::playSelected);
    menu.addAction(icons::icon("folder"), tr("Afficher dans le dossier"), this, &LibraryPage::revealSelected);
    menu.addSeparator();
    menu.addAction(icons::icon("convert", theme::accentAlt),
                   n > 1 ? tr("Convertir %1 vidéos…").arg(n) : tr("Convertir…"), this,
                   &LibraryPage::convertSelected);
    menu.addAction(icons::icon("clapperboard", QColor(0xF4, 0x72, 0xB6)),
                   n > 1 ? tr("Monter ces %1 vidéos").arg(n) : tr("Monter dans l'éditeur"), this, [this] {
                       QStringList files;
                       for (int r : selectedSourceRows())
                           if (!m_model->item(r).missing)
                               files << m_model->item(r).path;
                       if (!files.isEmpty())
                           emit AppEvents::instance()->openToolRequested(QStringLiteral("editor"), files);
                   });
    menu.addAction(icons::icon("star", theme::warning), tr("Favori"), this, &LibraryPage::toggleFavorite);
    const int row = currentSourceRow();
    if (row >= 0 && n == 1) {
        const VideoItem &v = m_model->item(row);
        if (v.kind() == int(vault::Kind::Video) && !v.missing)
            menu.addAction(icons::icon("imaging/youtube", QColor(0xFF, 0x44, 0x44)), tr("Publier sur YouTube…"), this,
                           &LibraryPage::publishSelected);
        if (v.kind() == int(vault::Kind::Image) && !v.missing) {
            menu.addAction(icons::icon("imaging/fillkey", QColor(0xF5, 0x9E, 0x0B)), tr("Créer Fill et Key"), this, [v] {
                emit AppEvents::instance()->openToolRequested(QStringLiteral("fillkey"), {v.path});
            });
            menu.addAction(icons::icon("imaging/resize", QColor(0x38, 0xBD, 0xF8)), tr("Redimensionner"), this, [v] {
                emit AppEvents::instance()->openToolRequested(QStringLiteral("resizer"), {v.path});
            });
        }
        if (v.missing)
            menu.addAction(icons::icon("search", theme::warning), tr("Localiser le fichier…"), this,
                           &LibraryPage::locateSelected);
    }
    if (m_model->missingCount() > 0) {
        menu.addSeparator();
        menu.addAction(icons::icon("search", theme::warning), tr("Retrouver les fichiers introuvables…"), this,
                       &LibraryPage::relinkMissing);
        menu.addAction(icons::icon("x", theme::warning),
                       tr("Retirer les %n fichier(s) introuvable(s)", nullptr, m_model->missingCount()), this, [this] {
                           const int removed = m_model->removeMissing();
                           emit AppEvents::instance()->statusMessage(
                               tr("%n fichier(s) introuvable(s) retiré(s) du dépôt.", nullptr, removed));
                           refreshTagFilter();
                           updateDetails();
                       });
    }
    menu.addSeparator();
    menu.addAction(icons::icon("trash", theme::danger), tr("Retirer du dépôt"), this,
                   &LibraryPage::removeSelected);
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

void LibraryPage::publishSelected()
{
    openPublishDialog(currentSourceRow());
}

void LibraryPage::openPublishDialog(int row, const std::function<void()> &closed)
{
    if (row < 0 || row >= m_model->rowCount()) {
        if (closed)
            closed();
        return;
    }
    const VideoItem v = m_model->item(row);
    if (v.missing || v.kind() != int(vault::Kind::Video)) {
        if (closed)
            closed();
        return;
    }
    auto *dialog = new YouTubeDialog(v.path, v.title, QString(), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const QString id = v.id;
    connect(dialog, &YouTubeDialog::published, this, [this, id](const QString &videoId) {
        const int r = m_model->rowOf(id);
        if (r >= 0)
            m_model->setPublished(r, videoId);
        emit AppEvents::instance()->statusMessage(tr("Vidéo publiée sur YouTube : https://youtu.be/%1").arg(videoId));
    });
    if (closed)
        connect(dialog, &QDialog::finished, this, [closed](int) { closed(); });
    dialog->open();
}

void LibraryPage::offerYouTubePublish(const QStringList &paths)
{
    if (!askYouTubeOnImport())
        return;
    QStringList videos;
    for (const QString &p : paths)
        if (vault::kindOf(p) == vault::Kind::Video)
            videos << p;
    if (videos.isEmpty())
        return;
    YouTubeImportPrompt prompt(videos, this);
    const bool yes = prompt.exec() == QDialog::Accepted;
    if (prompt.dontAskAgain()) {
        setAskYouTubeOnImport(false);
        m_askYouTube->setChecked(false);
    }
    if (!yes)
        return;
    const QStringList chosen = prompt.selectedVideos();
    if (chosen.isEmpty())
        return;
    // Clés de l'API : demandées une seule fois, tant que le compte n'est pas connecté.
    if (!youtube::Account::instance()->isSignedIn()) {
        YouTubeCredentialsDialog creds(this);
        if (creds.exec() != QDialog::Accepted) {
            emit AppEvents::instance()->statusMessage(
                tr("Publication YouTube annulée : vous pourrez publier plus tard depuis le dépôt."));
            return;
        }
    }
    // Si des publications sont déjà en file, les nouvelles vidéos passent à la suite.
    const bool idle = m_publishQueue.isEmpty();
    m_publishQueue << chosen;
    if (idle)
        publishNext();
}

void LibraryPage::publishNext()
{
    while (!m_publishQueue.isEmpty()) {
        const QString path = m_publishQueue.first();
        int row = -1;
        for (int r = 0; r < m_model->rowCount(); ++r)
            if (QFileInfo(m_model->item(r).path) == QFileInfo(path)) {
                row = r;
                break;
            }
        if (row < 0) {
            m_publishQueue.removeFirst();
            continue;
        }
        openPublishDialog(row, [this] {
            if (!m_publishQueue.isEmpty())
                m_publishQueue.removeFirst();
            // Laisse la fenêtre précédente se fermer avant d'ouvrir la suivante.
            QMetaObject::invokeMethod(this, &LibraryPage::publishNext, Qt::QueuedConnection);
        });
        return;
    }
}

void LibraryPage::relinkMissing()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Où chercher les fichiers introuvables ?"),
                                                          QSettings().value("library/lastDir").toString());
    if (dir.isEmpty())
        return;
    const int before = m_model->missingCount();
    const int found = m_model->relinkMissing(dir);
    emit AppEvents::instance()->statusMessage(
        tr("%1 fichier(s) retrouvé(s) sur %2.").arg(found).arg(before));
    updateDetails();
}

void LibraryPage::locateSelected()
{
    const int row = currentSourceRow();
    if (row < 0)
        return;
    const VideoItem v = m_model->item(row);
    const QString f = QFileDialog::getOpenFileName(this, tr("Localiser « %1 »").arg(QFileInfo(v.path).fileName()),
                                                   QSettings().value("library/lastDir").toString());
    if (f.isEmpty())
        return;
    if (!m_model->relink(row, f))
        QMessageBox::warning(this, tr("Localiser le fichier"), tr("Ce fichier est déjà dans le dépôt."));
    updateDetails();
}

bool LibraryPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_preview && event->type() == QEvent::MouseButtonRelease)
        playSelected();
    return ToolPage::eventFilter(watched, event);
}

void LibraryPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void LibraryPage::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile())
            paths << url.toLocalFile();
    importPaths(paths);
    event->acceptProposedAction();
}

} // namespace mt
