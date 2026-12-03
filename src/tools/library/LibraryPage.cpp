#include "tools/library/LibraryPage.h"

#include "core/AppEvents.h"
#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/library/LibraryFilterModel.h"
#include "tools/library/VideoCardDelegate.h"
#include "tools/library/VideoLibraryModel.h"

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
    auto *header = ui::pageHeader(QStringLiteral("film"), theme::accent, tr("Dépôt de vidéos"),
                                  QString(), &m_subtitle);
    m_busy = ui::label(QString());
    ui::setPillState(m_busy, "warn", tr("Analyse en cours…"));
    m_busy->hide();
    header->addWidget(m_busy, 0, Qt::AlignVCenter);
    auto *importFolder = ui::button(tr("Importer un dossier"), QStringLiteral("folder"));
    auto *importFiles = ui::button(tr("Importer des vidéos"), QStringLiteral("plus"), true);
    header->addWidget(importFolder, 0, Qt::AlignVCenter);
    header->addWidget(importFiles, 0, Qt::AlignVCenter);
    root->addLayout(header);

    // ----- Barre de filtres -----
    auto *filters = new QHBoxLayout;
    filters->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Rechercher un titre, une étiquette, un codec, « 1080i »…"));
    m_search->addAction(icons::icon("search", theme::textMuted), QLineEdit::LeadingPosition);
    m_search->setClearButtonEnabled(true);
    m_scope = new QComboBox;
    m_scope->addItem(icons::icon("film", theme::textMuted), tr("Toutes les vidéos"));
    m_scope->addItem(icons::icon("star", theme::warning, true), tr("Favoris"));
    m_scope->addItem(icons::icon("alert", theme::warning), tr("Fichiers introuvables"));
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
    auto *t2 = ui::label(tr("Glissez-déposez des vidéos ou des dossiers ici,\n"
                            "ou utilisez « Importer des vidéos »."), "Muted");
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
    m_copyToVault = new QCheckBox(tr("Copier les vidéos importées dans le dossier du dépôt"));
    m_copyToVault->setToolTip(tr("Sinon, Multitonic référence les fichiers là où ils se trouvent."));
    footer->addWidget(m_copyToVault);
    footer->addStretch();
    auto *ffmpegHint = ui::label(QString(), "Muted");
    footer->addWidget(ffmpegHint);
    root->addLayout(footer);

    // ----- Connexions -----
    QSettings st;
    m_copyToVault->setChecked(st.value("library/copyToVault", false).toBool());
    m_zoom->setValue(st.value("library/cardWidth", 236).toInt());
    m_sort->setCurrentIndex(st.value("library/sort", 0).toInt());
    m_delegate->setCardWidth(m_zoom->value());
    m_proxy->setSortMode(LibraryFilterModel::SortMode(m_sort->currentIndex()));

    connect(importFiles, &QPushButton::clicked, this, [this] {
        const QString exts = QStringLiteral("*.") + VideoLibraryModel::videoExtensions().join(QStringLiteral(" *."));
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Importer des vidéos"), QSettings().value("library/lastDir").toString(),
            tr("Vidéos (%1);;Tous les fichiers (*)").arg(exts));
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
    connect(m_model, &VideoLibraryModel::importFinished, this, [](int added) {
        emit AppEvents::instance()->statusMessage(
            added > 0 ? QObject::tr("%n vidéo(s) ajoutée(s) au dépôt.", nullptr, added)
                      : QObject::tr("Aucune nouvelle vidéo à importer."));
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
    refreshTagFilter();
    updateCounts();
    updateDetails();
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

    auto *none = ui::label(tr("Sélectionnez une vidéo\npour voir ses détails."), "Muted");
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
    auto *convert = ui::button(tr("Convertir"), QStringLiteral("convert"));
    m_favoriteButton = ui::iconButton(QStringLiteral("star"), tr("Favori"));
    auto *reveal = ui::iconButton(QStringLiteral("folder"), tr("Afficher dans le dossier"));
    auto *remove = ui::iconButton(QStringLiteral("trash"), tr("Retirer du dépôt"));
    actions->addWidget(play, 1);
    actions->addWidget(convert, 1);
    actions->addWidget(m_favoriteButton);
    actions->addWidget(reveal);
    actions->addWidget(remove);
    v->addLayout(actions);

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
    const QStringList videos = VideoLibraryModel::collectVideos(paths);
    if (videos.isEmpty()) {
        emit AppEvents::instance()->statusMessage(tr("Aucun fichier vidéo reconnu."));
        return;
    }
    m_model->importFiles(videos, m_copyToVault->isChecked());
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
    QString text = tr("%n vidéo(s)", nullptr, total);
    if (total > 0)
        text += QStringLiteral(" · %1 · %2").arg(fmt::duration(duration), fmt::size(size));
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
    add(tr("Durée"), fmt::duration(i.duration));
    if (i.hasVideo) {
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
    add(tr("Conteneur"), i.containerLabel());
    add(tr("Débit"), fmt::bitrate(i.bitrate));
    add(tr("Taille"), fmt::size(i.size));
    add(tr("Ajoutée le"), QLocale().toString(v.addedAt, QLocale::ShortFormat));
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
    box.setText(tr("Retirer %n vidéo(s) du dépôt ?", nullptr, int(rows.size())));
    box.setInformativeText(anyInVault
                               ? tr("Certaines vidéos ont été copiées dans le dossier du dépôt. "
                                    "Voulez-vous aussi supprimer ces copies du disque ?")
                               : tr("Les fichiers d'origine ne sont pas supprimés."));
    QPushButton *removeOnly = box.addButton(tr("Retirer"), QMessageBox::AcceptRole);
    QPushButton *removeAndDelete = anyInVault
        ? box.addButton(tr("Retirer et supprimer les copies"), QMessageBox::DestructiveRole)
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
    menu.addSeparator();
    menu.addAction(icons::icon("trash", theme::danger), tr("Retirer du dépôt"), this,
                   &LibraryPage::removeSelected);
    menu.exec(m_view->viewport()->mapToGlobal(pos));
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
