#include "tools/imaging/ImageBatchPage.h"

#include "core/AppEvents.h"
#include "core/Ui.h"
#include "tools/imaging/ImageIO.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QImageReader>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedLayout>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace mt {

namespace {
constexpr int kPreviewMax = 1400;

void drawChecker(QPainter &p, const QRectF &r)
{
    const int s = 8;
    p.save();
    p.setClipRect(r);
    p.fillRect(r, QColor(0xC8, 0xC8, 0xC8));
    for (int y = int(r.top()); y < r.bottom(); y += s)
        for (int x = int(r.left()) + (((y - int(r.top())) / s) % 2) * s; x < r.right(); x += 2 * s)
            p.fillRect(QRectF(x, y, s, s), QColor(0xF2, 0xF2, 0xF2));
    p.restore();
}
} // namespace

// ---------------------------------------------------------------------------
// PreviewStrip
// ---------------------------------------------------------------------------

PreviewStrip::PreviewStrip(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(280, 200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PreviewStrip::setItems(const QList<Item> &items)
{
    m_items = items;
    update();
}

void PreviewStrip::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    m_items.clear();
    update();
}

void PreviewStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF area = QRectF(rect()).adjusted(8, 8, -8, -8);
    if (m_items.isEmpty()) {
        p.setPen(theme::textMuted);
        p.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
        return;
    }
    const int n = int(m_items.size());
    const qreal gap = 14;
    const qreal captionH = fontMetrics().height() + 8;
    const qreal cellW = (area.width() - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
        const Item &it = m_items.at(i);
        const QRectF cell(area.left() + i * (cellW + gap), area.top(), cellW, area.height() - captionH);
        if (!it.image.isNull()) {
            const QSizeF s = QSizeF(it.image.size()).scaled(cell.size(), Qt::KeepAspectRatio);
            const QRectF target(cell.center().x() - s.width() / 2, cell.center().y() - s.height() / 2,
                                s.width(), s.height());
            if (it.image.hasAlphaChannel())
                drawChecker(p, target);
            p.drawImage(target, it.image);
            p.setPen(QPen(theme::border, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(target);
        }
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        p.setPen(theme::textMuted);
        p.drawText(QRectF(cell.left(), cell.bottom() + 4, cell.width(), captionH - 4),
                   Qt::AlignHCenter | Qt::AlignTop, it.caption);
    }
}

// ---------------------------------------------------------------------------
// ImageBatchPage
// ---------------------------------------------------------------------------

ImageBatchPage::ImageBatchPage(const QString &settingsPrefix, const QString &icon, const QColor &accent,
                               const QString &title, const QString &subtitle, QWidget *parent)
    : ToolPage(parent), m_prefix(settingsPrefix), m_icon(icon), m_accent(accent),
      m_previewTimer(new QTimer(this)), m_previewLoader(new QFutureWatcher<QImage>(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    m_root = new QVBoxLayout(this);
    m_root->setContentsMargins(28, 24, 28, 20);
    m_root->setSpacing(18);
    m_root->addLayout(ui::pageHeader(icon, accent, title, subtitle));

    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(60);
    connect(m_previewTimer, &QTimer::timeout, this, &ImageBatchPage::refreshPreview);
    connect(m_previewLoader, &QFutureWatcher<QImage>::finished, this, [this] {
        const QString path = m_previewLoader->property("path").toString();
        if (path != currentFile()) {
            loadPreviewSource(); // la sélection a changé pendant la lecture
            return;
        }
        m_previewImage = m_previewLoader->result();
        const QStringList wh = m_previewImage.text(QStringLiteral("mt-original")).split('x');
        m_previewOriginal = wh.size() == 2 ? QSize(wh.at(0).toInt(), wh.at(1).toInt()) : m_previewImage.size();
        m_previewPath = path;
        refreshPreview();
    });
}

void ImageBatchPage::finishSetup(QWidget *settingsPanel, const QString &startLabel)
{
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    splitter->addWidget(buildFileList());
    splitter->addWidget(buildPreviewCard());

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(340);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);
    // Listes déroulantes compactes : les longs libellés ne doivent pas élargir le panneau.
    for (QComboBox *c : settingsPanel->findChildren<QComboBox *>()) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(10);
    }
    v->addWidget(settingsPanel);
    v->addWidget(buildDestination());
    v->addStretch();
    scroll->setWidget(w);
    splitter->addWidget(scroll);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    splitter->setSizes({270, 640, 360});
    m_root->addWidget(splitter, 1);

    // Barre d'action.
    auto *bottom = new QHBoxLayout;
    m_summary = ui::label(QString(), "Muted");
    m_progress = new QProgressBar;
    m_progress->setMaximumWidth(260);
    m_progress->setTextVisible(false);
    m_progress->hide();
    auto *open = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    m_stop = ui::button(tr("Arrêter"), QStringLiteral("stop"));
    m_stop->setProperty("danger", true);
    m_stop->hide();
    m_start = ui::button(startLabel, QStringLiteral("play"), true);
    m_start->setMinimumWidth(190);
    bottom->addWidget(m_summary, 1);
    bottom->addWidget(m_progress);
    bottom->addWidget(open);
    bottom->addWidget(m_stop);
    bottom->addWidget(m_start);
    m_root->addLayout(bottom);

    connect(m_start, &QPushButton::clicked, this, &ImageBatchPage::start);
    connect(m_stop, &QPushButton::clicked, this, [this] {
        if (m_cancel)
            m_cancel->store(true);
    });
    connect(open, &QPushButton::clicked, this, [this] {
        QString dir;
        if (!m_outputs.isEmpty())
            dir = QFileInfo(m_outputs.last()).absolutePath();
        else if (!m_sameFolder->isChecked())
            dir = QDir::fromNativeSeparators(m_outputDir->text());
        else if (!currentFile().isEmpty())
            dir = QFileInfo(currentFile()).absolutePath();
        if (dir.isEmpty())
            return;
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    QSettings st;
    m_sameFolder->setChecked(st.value(m_prefix + "/sameFolder", false).toBool());
    QString base = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    m_outputDir->setText(st.value(m_prefix + "/outputDir",
                                  QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral("Multitonic"))))
                             .toString());
    m_outputDir->setEnabled(!m_sameFolder->isChecked());
#ifdef Q_OS_ANDROID
    // Android : les fichiers choisis arrivent sous forme d'adresses « content:// » dont le dossier
    // n'est pas accessible en écriture ; les résultats vont toujours dans le dossier de destination.
    m_sameFolder->setChecked(false);
    m_sameFolder->hide();
    m_outputDir->setEnabled(true);
#endif
    m_loading = false;
    updateSummary();
    refreshPreview();
}

QWidget *ImageBatchPage::buildFileList()
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    card->setMinimumWidth(240);
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("Images"), "SectionTitle"));
    top->addStretch();
    auto *add = ui::iconButton(QStringLiteral("plus"), tr("Ajouter des images"));
    auto *addFolder = ui::iconButton(QStringLiteral("folder"), tr("Ajouter un dossier"));
    auto *remove = ui::iconButton(QStringLiteral("trash"), tr("Retirer la sélection"));
    auto *clear = ui::iconButton(QStringLiteral("x"), tr("Vider la liste"));
    top->addWidget(add);
    top->addWidget(addFolder);
    top->addWidget(remove);
    top->addWidget(clear);
    v->addLayout(top);

    auto *stackHost = new QWidget;
    auto *stack = new QStackedLayout(stackHost);
    m_empty = ui::label(emptyHint(), "Muted");
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_list = new QListWidget;
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setIconSize(QSize(40, 40));
    m_list->setUniformItemSizes(true);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    stack->addWidget(m_empty);
    stack->addWidget(m_list);
    v->addWidget(stackHost, 1);

    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Ajouter des images"),
                                                                QSettings().value(m_prefix + "/lastOpenDir").toString(),
                                                                imageio::openFilter());
        if (!files.isEmpty()) {
            QSettings().setValue(m_prefix + "/lastOpenDir", QFileInfo(files.first()).absolutePath());
            addFiles(files);
        }
    });
    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Ajouter un dossier"),
                                                              QSettings().value(m_prefix + "/lastOpenDir").toString());
        if (!dir.isEmpty())
            addFiles({dir});
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (m_running)
            return;
        qDeleteAll(m_list->selectedItems());
        updateSummary();
        loadPreviewSource();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (m_running)
            return;
        m_list->clear();
        updateSummary();
        loadPreviewSource();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { loadPreviewSource(); });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [](QListWidgetItem *it) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(it->data(Qt::UserRole).toString()));
    });
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *it = m_list->itemAt(pos);
        if (!it)
            return;
        const QString path = it->data(Qt::UserRole).toString();
        const QStringList outs = it->data(Qt::UserRole + 1).toStringList();
        QMenu menu(this);
        menu.addAction(icons::icon("image"), tr("Ouvrir l'original"), this,
                       [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
        for (const QString &o : outs)
            menu.addAction(icons::icon("external"), tr("Ouvrir %1").arg(QFileInfo(o).fileName()), this,
                           [o] { QDesktopServices::openUrl(QUrl::fromLocalFile(o)); });
        if (!outs.isEmpty())
            menu.addAction(icons::icon("photo/layers", theme::accentAlt), tr("Ouvrir le résultat dans l'éditeur photo"),
                           this, [outs] { emit AppEvents::instance()->openToolRequested(QStringLiteral("photo"), outs); });
        menu.exec(m_list->viewport()->mapToGlobal(pos));
    });
    auto *del = new QShortcut(QKeySequence::Delete, m_list);
    connect(del, &QShortcut::activated, remove, &QPushButton::click);
    return card;
}

QWidget *ImageBatchPage::buildPreviewCard()
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(8);
    v->addWidget(ui::label(tr("Aperçu"), "SectionTitle"));
    m_preview = new PreviewStrip;
    m_preview->setPlaceholder(tr("Ajoutez des images pour voir l'aperçu."));
    v->addWidget(m_preview, 1);
    m_previewInfo = ui::label(QString(), "Muted");
    m_previewInfo->setWordWrap(true);
    m_previewInfo->setAlignment(Qt::AlignCenter);
    v->addWidget(m_previewInfo);
    return card;
}

QWidget *ImageBatchPage::buildDestination()
{
    auto *box = new QGroupBox(tr("DESTINATION"));
    auto *dv = new QVBoxLayout(box);
    m_sameFolder = new QCheckBox(tr("À côté de l'image d'origine"));
    auto *row = new QHBoxLayout;
    m_outputDir = new QLineEdit;
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    row->addWidget(m_outputDir, 1);
    row->addWidget(browse);
    dv->addWidget(m_sameFolder);
    dv->addLayout(row);
    auto *note = ui::label(tr("Les originaux ne sont jamais modifiés : un nom libre est choisi si le fichier existe déjà."),
                           "Muted");
    note->setWordWrap(true);
    dv->addWidget(note);

    connect(m_sameFolder, &QCheckBox::toggled, this, [this](bool on) {
        m_outputDir->setEnabled(!on);
        if (!m_loading)
            QSettings().setValue(m_prefix + "/sameFolder", on);
    });
    connect(m_outputDir, &QLineEdit::editingFinished, this, [this] {
        if (!m_loading)
            QSettings().setValue(m_prefix + "/outputDir", m_outputDir->text());
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier de destination"),
                                                              QDir::fromNativeSeparators(m_outputDir->text()));
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            m_sameFolder->setChecked(false);
            QSettings().setValue(m_prefix + "/outputDir", m_outputDir->text());
        }
    });
    return box;
}

QString ImageBatchPage::previewInfo(const QString &, const QSize &originalSize) const
{
    return originalSize.isValid() ? tr("%1 × %2 px").arg(originalSize.width()).arg(originalSize.height()) : QString();
}

QStringList ImageBatchPage::acceptFiles(const QStringList &paths) const
{
    return imageio::collectImages(paths);
}

QString ImageBatchPage::emptyHint() const
{
    return tr("Déposez des images ou des dossiers ici,\nou cliquez sur +");
}

void ImageBatchPage::openFiles(const QStringList &files)
{
    addFiles(files);
}

QStringList ImageBatchPage::files() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        out << m_list->item(i)->data(Qt::UserRole).toString();
    return out;
}

QString ImageBatchPage::currentFile() const
{
    QListWidgetItem *it = m_list->currentItem();
    if (!it && m_list->count() > 0)
        it = m_list->item(0);
    return it ? it->data(Qt::UserRole).toString() : QString();
}

void ImageBatchPage::addFiles(const QStringList &paths)
{
    if (m_running)
        return;
    const QStringList existing = files();
    int added = 0;
    for (const QString &f : acceptFiles(paths)) {
        if (existing.contains(f))
            continue;
        auto *it = new QListWidgetItem(QFileInfo(f).fileName());
        it->setData(Qt::UserRole, f);
        it->setToolTip(QDir::toNativeSeparators(f));
        it->setIcon(icons::icon("image", theme::textMuted));
        m_list->addItem(it);
        ++added;
        // Petite vignette lue en arrière-plan.
        auto *watcher = new QFutureWatcher<QImage>(this);
        QPointer<QListWidget> list = m_list;
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [watcher, list, f] {
            const QImage thumb = watcher->result();
            watcher->deleteLater();
            if (!list || thumb.isNull())
                return;
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->data(Qt::UserRole).toString() == f)
                    list->item(i)->setIcon(QIcon(QPixmap::fromImage(thumb)));
        });
        watcher->setFuture(QtConcurrent::run([f] {
            QImageReader r(f);
            r.setAutoTransform(true);
            const QSize s = r.size();
            if (s.isValid() && (s.width() > 160 || s.height() > 160))
                r.setScaledSize(s.scaled(160, 160, Qt::KeepAspectRatio));
            return r.read();
        }));
    }
    if (added == 0 && !paths.isEmpty())
        emit AppEvents::instance()->statusMessage(tr("Aucune nouvelle image reconnue."));
    if (m_list->currentRow() < 0 && m_list->count() > 0)
        m_list->setCurrentRow(0);
    updateSummary();
}

void ImageBatchPage::loadPreviewSource()
{
    const QString path = currentFile();
    if (path.isEmpty()) {
        m_previewPath.clear();
        m_previewImage = QImage();
        m_previewOriginal = QSize();
        refreshPreview();
        return;
    }
    if (path == m_previewPath) {
        refreshPreview();
        return;
    }
    if (m_previewLoader->isRunning())
        return; // relancé à la fin de la lecture en cours
    m_previewLoader->setProperty("path", path);
    m_preview->setPlaceholder(tr("Lecture de l'image…"));
    m_previewLoader->setFuture(QtConcurrent::run([path] {
        QImage img = imageio::read(path);
        const QSize original = img.size();
        if (img.width() > kPreviewMax || img.height() > kPreviewMax)
            img = img.scaled(kPreviewMax, kPreviewMax, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        // Taille d'origine transmise avec l'image réduite.
        img.setText(QStringLiteral("mt-original"), QStringLiteral("%1x%2").arg(original.width()).arg(original.height()));
        return img;
    }));
}

void ImageBatchPage::requestPreview()
{
    if (!m_loading)
        m_previewTimer->start();
}

void ImageBatchPage::refreshPreview()
{
    if (m_list->count() == 0) {
        m_preview->setPlaceholder(tr("Ajoutez des images pour voir l'aperçu."));
        m_previewInfo->clear();
        return;
    }
    if (m_previewPath.isEmpty() || m_previewPath != currentFile()) {
        loadPreviewSource();
        return;
    }
    if (m_previewImage.isNull()) {
        m_preview->setPlaceholder(tr("Impossible de lire cette image."));
        m_previewInfo->clear();
        return;
    }
    m_preview->setItems(buildPreview(m_previewPath, m_previewImage, m_previewOriginal));
    m_previewInfo->setText(previewInfo(m_previewPath, m_previewOriginal));
}

QString ImageBatchPage::outputDirFor(const QString &input) const
{
    if (m_sameFolder->isChecked())
        return QFileInfo(input).absolutePath();
    const QString dir = QDir::fromNativeSeparators(m_outputDir->text().trimmed());
    return dir.isEmpty() ? QFileInfo(input).absolutePath() : dir;
}

void ImageBatchPage::updateSummary()
{
    const int n = m_list->count();
    static_cast<QStackedLayout *>(m_list->parentWidget()->layout())->setCurrentIndex(n == 0 ? 0 : 1);
    m_summary->setText(n == 0 ? tr("Aucune image") : tr("%n image(s)", nullptr, n));
    m_start->setEnabled(n > 0 && !m_running);
}

void ImageBatchPage::setItemState(int row, const QString &state, const QString &tooltip, const QColor &color)
{
    QListWidgetItem *it = m_list->item(row);
    if (!it)
        return;
    const QString name = QFileInfo(it->data(Qt::UserRole).toString()).fileName();
    it->setText(state.isEmpty() ? name : name + QStringLiteral("\n") + state);
    it->setForeground(color);
    it->setToolTip(tooltip);
}

void ImageBatchPage::start()
{
    if (m_running || m_list->count() == 0)
        return;
    const QStringList inputs = files();
    QStringList dirs;
    for (const QString &f : inputs)
        dirs << outputDirFor(f);
    for (int i = 0; i < m_list->count(); ++i) {
        setItemState(i, tr("En attente"), QDir::toNativeSeparators(inputs.at(i)), theme::textMuted);
        m_list->item(i)->setData(Qt::UserRole + 1, QStringList());
    }
    m_outputs.clear();
    m_running = true;
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_progress->setRange(0, int(inputs.size()));
    m_progress->setValue(0);
    m_progress->show();
    m_stop->show();
    updateSummary();

    const Job job = makeJob();
    const auto cancel = m_cancel;
    QPointer<ImageBatchPage> self(this);
    auto *watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher] {
        watcher->deleteLater();
        finish();
    });
    watcher->setFuture(QtConcurrent::run([job, inputs, dirs, cancel, self] {
        for (int i = 0; i < inputs.size(); ++i) {
            if (cancel->load())
                break;
            QMetaObject::invokeMethod(qApp, [self, i] {
                if (self)
                    self->setItemState(i, tr("En cours…"), QString(), theme::accentAlt);
            });
            QString error;
            QStringList outs;
            try {
                outs = job(inputs.at(i), dirs.at(i), &error);
            } catch (const std::exception &e) {
                error = QString::fromLocal8Bit(e.what());
            } catch (...) {
                error = tr("Erreur inattendue");
            }
            QMetaObject::invokeMethod(qApp, [self, i, outs, error, input = inputs.at(i)] {
                if (!self)
                    return;
                if (outs.isEmpty()) {
                    self->setItemState(i, tr("Échec : %1").arg(error), error, theme::danger);
                } else {
                    QStringList names;
                    for (const QString &o : outs)
                        names << QDir::toNativeSeparators(o);
                    self->setItemState(i, tr("Terminé"), names.join('\n'), theme::success);
                    self->m_list->item(i)->setData(Qt::UserRole + 1, outs);
                    self->m_outputs << outs;
                }
                self->m_progress->setValue(i + 1);
            });
        }
    }));
}

void ImageBatchPage::finish()
{
    const bool canceled = m_cancel && m_cancel->load();
    m_running = false;
    m_progress->hide();
    m_stop->hide();
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->text().endsWith(tr("En attente")))
            setItemState(i, tr("Annulé"), QString(), theme::textMuted);
    updateSummary();
    emit batchFinished(m_outputs);
    emit AppEvents::instance()->statusMessage(
        canceled ? tr("Traitement arrêté : %n fichier(s) écrit(s).", nullptr, int(m_outputs.size()))
                 : tr("Terminé : %n fichier(s) écrit(s).", nullptr, int(m_outputs.size())));
}

void ImageBatchPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void ImageBatchPage::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile())
            paths << url.toLocalFile();
    addFiles(paths);
    event->acceptProposedAction();
}

} // namespace mt
