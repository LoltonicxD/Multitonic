#include "tools/downloader/ImagePanel.h"

#include "core/Format.h"
#include "core/Ui.h"

#include <QBuffer>
#include <QCheckBox>
#include <QFileInfo>
#include <QStyle>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QImage>
#include <QImageReader>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QProgressBar>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QSvgRenderer>

namespace mt {

namespace {

constexpr int kMaxCandidates = 500;
constexpr int kParallel = 6;
constexpr qint64 kMaxImageBytes = 60ll * 1024 * 1024;
const QSize kThumb(150, 112);

QByteArray browserAgent()
{
    return QByteArrayLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
                             "Chrome/131.0 Safari/537.36");
}

QString defaultOutputDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral("Multitonic")));
}

QImage decode(const QByteArray &data, const QString &ext, QSize *fullSize)
{
    if (ext == QLatin1String("svg")) {
        QSvgRenderer svg(data);
        if (!svg.isValid())
            return {};
        QSize s = svg.defaultSize();
        if (s.isEmpty())
            s = QSize(512, 512);
        *fullSize = s;
        QImage img(s.scaled(1024, 1024, Qt::KeepAspectRatio), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        svg.render(&p);
        return img;
    }
    QImage img;
    if (!img.loadFromData(data))
        return {};
    *fullSize = img.size();
    return img;
}

QIcon thumbnailIcon(const QImage &img)
{
    QPixmap canvas(kThumb);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    // Damier discret pour les images transparentes.
    const int cell = 8;
    for (int y = 0; y < kThumb.height(); y += cell)
        for (int x = 0; x < kThumb.width(); x += cell)
            p.fillRect(x, y, cell, cell, ((x + y) / cell) % 2 ? QColor(0x2a, 0x2f, 0x3e) : QColor(0x20, 0x24, 0x30));
    const QImage scaled = img.scaled(kThumb, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p.drawImage((kThumb.width() - scaled.width()) / 2, (kThumb.height() - scaled.height()) / 2, scaled);
    return QIcon(canvas);
}

} // namespace

ImagePanel::ImagePanel(QWidget *parent) : QWidget(parent), m_net(new QNetworkAccessManager(this))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 8, 0, 0);
    root->setSpacing(12);

    // --- Adresse ---
    auto *top = new QFrame;
    top->setObjectName(QStringLiteral("Card"));
    auto *tv = new QVBoxLayout(top);
    tv->setContentsMargins(16, 14, 16, 14);
    tv->setSpacing(10);
    auto *row = new QHBoxLayout;
    m_url = new QLineEdit;
    m_url->setPlaceholderText(tr("Adresse d'une page web ou d'une image (https://…)"));
    m_url->setClearButtonEnabled(true);
    m_analyzeButton = ui::button(tr("Chercher les images"), QStringLiteral("search"), true);
    row->addWidget(m_url, 1);
    row->addWidget(m_analyzeButton);
    tv->addLayout(row);
    m_status = ui::label(tr("Les images sont lues directement dans le code de la page. Sur les sites qui "
                            "chargent leurs images par script (réseaux sociaux…), certaines peuvent manquer."),
                         "Muted");
    m_status->setWordWrap(true);
    tv->addWidget(m_status);
    root->addWidget(top);

    // --- Grille ---
    auto *gridCard = new QFrame;
    gridCard->setObjectName(QStringLiteral("Card"));
    auto *gv = new QVBoxLayout(gridCard);
    gv->setContentsMargins(16, 14, 16, 14);
    gv->setSpacing(10);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::label(tr("Images trouvées"), "SectionTitle"));
    filters->addStretch();
    filters->addWidget(ui::label(tr("Taille min."), "Muted"));
    m_minSize = new QSpinBox;
    m_minSize->setRange(0, 4000);
    m_minSize->setSingleStep(50);
    m_minSize->setSuffix(QStringLiteral(" px"));
    m_minSize->setToolTip(tr("Masque les petites images (icônes, boutons) dont le plus grand côté est inférieur."));
    filters->addWidget(m_minSize);
    m_typeFilter = new QComboBox;
    m_typeFilter->addItem(tr("Tous les types"), QString());
    for (const char *t : {"jpg", "png", "webp", "gif", "svg", "avif"})
        m_typeFilter->addItem(QString::fromLatin1(t).toUpper(), QString::fromLatin1(t));
    filters->addWidget(m_typeFilter);
    auto *all = ui::button(tr("Tout cocher"), QStringLiteral("check"));
    auto *none = ui::iconButton(QStringLiteral("x"), tr("Tout décocher"));
    filters->addWidget(all);
    filters->addWidget(none);
    gv->addLayout(filters);

    m_grid = new QListWidget;
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setIconSize(kThumb);
    m_grid->setGridSize(QSize(kThumb.width() + 26, kThumb.height() + 52));
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setUniformItemSizes(true);
    m_grid->setWordWrap(true);
    m_grid->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_emptyHint = new QWidget;
    auto *eh = new QVBoxLayout(m_emptyHint);
    eh->addStretch();
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(QStringLiteral("image"), theme::textMuted, 40));
    icon->setAlignment(Qt::AlignCenter);
    eh->addWidget(icon);
    auto *hint = ui::label(tr("Collez l'adresse d'une page puis cliquez sur « Chercher les images ».\n"
                              "Vous choisirez ensuite celles à enregistrer."), "Muted");
    hint->setAlignment(Qt::AlignCenter);
    eh->addWidget(hint);
    eh->addStretch();
    gv->addWidget(m_emptyHint, 1);
    gv->addWidget(m_grid, 1);
    m_grid->hide();
    root->addWidget(gridCard, 1);

    // --- Enregistrement ---
    auto *bottom = new QFrame;
    bottom->setObjectName(QStringLiteral("Card"));
    auto *bv = new QHBoxLayout(bottom);
    bv->setContentsMargins(16, 12, 16, 12);
    bv->setSpacing(10);
    m_outputDir = new QLineEdit;
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    m_subfolder = new QCheckBox(tr("Sous-dossier par site"));
    m_saveFormat = new QComboBox;
    m_saveFormat->addItem(tr("Format d'origine"), QString());
    m_saveFormat->addItem(tr("Convertir en PNG"), QStringLiteral("png"));
    m_saveFormat->addItem(tr("Convertir en JPG"), QStringLiteral("jpg"));
    m_progress = new QProgressBar;
    m_progress->setFixedWidth(120);
    m_progress->setFixedHeight(8);
    m_progress->setTextVisible(false);
    m_progress->hide();
    m_summary = ui::label(QString(), "Muted");
    m_saveButton = ui::button(tr("Enregistrer"), QStringLiteral("download"), true);
    m_saveButton->setMinimumWidth(170);
    auto *open = ui::iconButton(QStringLiteral("external"), tr("Ouvrir le dossier"));
    bv->addWidget(ui::label(tr("Dossier"), "Muted"));
    bv->addWidget(m_outputDir, 1);
    bv->addWidget(browse);
    bv->addWidget(open);
    bv->addWidget(m_subfolder);
    bv->addWidget(m_saveFormat);
    bv->addWidget(m_progress);
    bv->addWidget(m_summary);
    bv->addWidget(m_saveButton);
    root->addWidget(bottom);

    QSettings st;
    m_outputDir->setText(st.value("imagegrab/outputDir", defaultOutputDir()).toString());
    m_subfolder->setChecked(st.value("imagegrab/subfolder", true).toBool());
    m_minSize->setValue(st.value("imagegrab/minSize", 100).toInt());

    connect(m_url, &QLineEdit::returnPressed, this, &ImagePanel::analyze);
    connect(m_analyzeButton, &QPushButton::clicked, this, &ImagePanel::analyze);
    connect(m_minSize, &QSpinBox::valueChanged, this, [this](int v) {
        QSettings().setValue("imagegrab/minSize", v);
        applyFilters();
    });
    connect(m_typeFilter, &QComboBox::currentIndexChanged, this, &ImagePanel::applyFilters);
    connect(all, &QPushButton::clicked, this, [this] {
        for (int i = 0; i < m_grid->count(); ++i)
            if (!m_grid->item(i)->isHidden() && (m_grid->item(i)->flags() & Qt::ItemIsUserCheckable))
                m_grid->item(i)->setCheckState(Qt::Checked);
    });
    connect(none, &QPushButton::clicked, this, [this] {
        for (int i = 0; i < m_grid->count(); ++i)
            m_grid->item(i)->setCheckState(Qt::Unchecked);
    });
    connect(m_grid, &QListWidget::itemChanged, this, [this] { updateSummary(); });
    connect(m_grid, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) {
        const int idx = it->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_images.size())
            QDesktopServices::openUrl(m_images.at(idx).url);
    });
    connect(m_subfolder, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("imagegrab/subfolder", on); });
    connect(m_outputDir, &QLineEdit::editingFinished, this,
            [this] { QSettings().setValue("imagegrab/outputDir", m_outputDir->text()); });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier des images"), m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            QSettings().setValue("imagegrab/outputDir", m_outputDir->text());
        }
    });
    connect(open, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_outputDir->text());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir->text()));
    });
    connect(m_saveButton, &QPushButton::clicked, this, &ImagePanel::saveSelected);
    updateSummary();
}

QNetworkReply *ImagePanel::get(const QUrl &url, const QUrl &referer)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, browserAgent());
    req.setRawHeader("Accept", "text/html,application/xhtml+xml,image/avif,image/webp,image/*,*/*;q=0.8");
    req.setRawHeader("Accept-Language", "fr-FR,fr;q=0.9,en;q=0.8");
    if (referer.isValid())
        req.setRawHeader("Referer", referer.toString(QUrl::FullyEncoded).toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    return m_net->get(req);
}

void ImagePanel::analyze()
{
    QString text = m_url->text().trimmed();
    if (text.isEmpty()) {
        m_url->setFocus();
        return;
    }
    if (!text.contains(QLatin1String("://")))
        text.prepend(QStringLiteral("https://"));
    const QUrl url(text);
    if (!url.isValid() || url.host().isEmpty()) {
        ui::setPillState(m_status, "error", tr("Adresse invalide."));
        return;
    }
    ++m_generation;
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it)
        it.key()->abort();
    m_pending.clear();
    m_images.clear();
    m_grid->clear();
    m_nextFetch = 0;
    m_pageUrl = url;
    m_status->setObjectName(QStringLiteral("Muted"));
    m_status->setProperty("state", QVariant());
    m_status->style()->unpolish(m_status);
    m_status->style()->polish(m_status);
    m_status->setText(tr("Lecture de %1…").arg(url.host()));
    m_analyzeButton->setEnabled(false);
    QNetworkReply *reply = get(url);
    const int gen = m_generation;
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        m_analyzeButton->setEnabled(true);
        handlePage(reply);
    });
}

void ImagePanel::handlePage(QNetworkReply *reply)
{
    if (reply->error() != QNetworkReply::NoError) {
        m_status->setText(tr("Impossible de lire la page : %1").arg(reply->errorString()));
        return;
    }
    const QByteArray data = reply->readAll();
    const QByteArray mime = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().toLower();
    const QUrl finalUrl = reply->url();
    const QString ext = images::detectExtension(data, mime);
    if (mime.startsWith("image/") || (!ext.isEmpty() && !mime.contains("html"))) {
        // Lien direct vers une image.
        Image img;
        img.url = finalUrl;
        img.origin = tr("lien direct");
        m_images.push_back(img);
        m_grid->clear();
        auto *item = new QListWidgetItem(tr("Chargement…"));
        item->setData(Qt::UserRole, 0);
        m_grid->addItem(item);
        m_images[0].data = data;
        m_images[0].mime = mime;
        m_images[0].loaded = true;
        updateItem(0);
        m_grid->item(0)->setCheckState(Qt::Checked);
        m_status->setText(tr("Image trouvée."));
        m_grid->show();
        m_emptyHint->hide();
        updateSummary();
        return;
    }
    // Décodage du HTML (UTF-8 par défaut, ou charset annoncé).
    QString html;
    QByteArray charset = "utf-8";
    const int cs = mime.indexOf("charset=");
    if (cs >= 0)
        charset = mime.mid(cs + 8).trimmed();
    QStringDecoder decoder(charset.constData());
    html = decoder.isValid() ? decoder.decode(data) : QString::fromUtf8(data);
    QVector<images::Candidate> list = images::extractImageUrls(html, finalUrl);
    if (list.size() > kMaxCandidates)
        list.resize(kMaxCandidates);
    if (list.isEmpty()) {
        m_status->setText(tr("Aucune image trouvée dans le code de cette page."));
        m_grid->hide();
        m_emptyHint->show();
        return;
    }
    m_status->setText(tr("%n image(s) repérée(s) sur %1, chargement des aperçus…", nullptr, int(list.size()))
                          .arg(finalUrl.host()));
    addCandidates(list);
}

void ImagePanel::addCandidates(const QVector<images::Candidate> &list)
{
    m_grid->show();
    m_emptyHint->hide();
    for (const images::Candidate &c : list) {
        Image img;
        img.url = c.url;
        img.origin = c.origin;
        m_images.push_back(img);
        auto *item = new QListWidgetItem(tr("Chargement…"));
        item->setData(Qt::UserRole, int(m_images.size()) - 1);
        item->setToolTip(c.url.toString());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_grid->addItem(item);
    }
    for (int i = 0; i < kParallel; ++i)
        fetchNext();
}

void ImagePanel::fetchNext()
{
    if (m_nextFetch >= m_images.size())
        return;
    const int index = m_nextFetch++;
    QNetworkReply *reply = get(m_images.at(index).url, m_pageUrl);
    m_pending.insert(reply, index);
    const int gen = m_generation;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxImageBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, index] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        m_pending.remove(reply);
        Image &img = m_images[index];
        img.loaded = true;
        if (reply->error() != QNetworkReply::NoError) {
            img.failed = true;
        } else {
            img.data = reply->readAll();
            img.mime = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
            if (images::detectExtension(img.data, img.mime).isEmpty() || img.mime.toLower().contains("html"))
                img.failed = true;
        }
        updateItem(index);
        fetchNext();
        int loaded = 0;
        for (const Image &i : m_images)
            loaded += i.loaded;
        if (loaded == m_images.size()) {
            int ok = 0;
            for (const Image &i : m_images)
                ok += !i.failed;
            m_status->setText(tr("%n image(s) disponible(s) sur %1.", nullptr, ok).arg(m_pageUrl.host()));
        }
    });
}

void ImagePanel::updateItem(int index)
{
    QListWidgetItem *item = nullptr;
    for (int i = 0; i < m_grid->count(); ++i)
        if (m_grid->item(i)->data(Qt::UserRole).toInt() == index) {
            item = m_grid->item(i);
            break;
        }
    if (!item)
        return;
    const QSignalBlocker block(m_grid);
    Image &img = m_images[index];
    if (img.failed) {
        item->setIcon(icons::icon(QStringLiteral("alert"), theme::textMuted));
        item->setText(tr("Indisponible"));
        item->setFlags(Qt::ItemIsEnabled);
        item->setData(Qt::CheckStateRole, QVariant());
        applyFilters();
        return;
    }
    const QString ext = images::detectExtension(img.data, img.mime);
    QSize full;
    const QImage decoded = decode(img.data, ext, &full);
    img.decodable = !decoded.isNull();
    img.size = full;
    item->setIcon(img.decodable ? thumbnailIcon(decoded) : icons::icon(QStringLiteral("image"), theme::textMuted));
    QStringList parts;
    if (full.isValid())
        parts << QStringLiteral("%1×%2").arg(full.width()).arg(full.height());
    parts << ext.toUpper();
    item->setText(parts.join(QStringLiteral(" · ")) + '\n' + fmt::size(img.data.size()));
    item->setToolTip(QStringLiteral("%1\n%2").arg(img.url.toString(), img.origin));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    if (item->data(Qt::CheckStateRole).isNull())
        item->setCheckState(Qt::Unchecked);
    applyFilters();
}

void ImagePanel::applyFilters()
{
    const int minSize = m_minSize->value();
    const QString type = m_typeFilter->currentData().toString();
    for (int i = 0; i < m_grid->count(); ++i) {
        QListWidgetItem *item = m_grid->item(i);
        const Image &img = m_images.at(item->data(Qt::UserRole).toInt());
        bool visible = true;
        if (img.loaded) {
            if (img.failed)
                visible = false;
            if (img.size.isValid() && qMax(img.size.width(), img.size.height()) < minSize)
                visible = false;
            if (!type.isEmpty() && images::detectExtension(img.data, img.mime) != type)
                visible = false;
        }
        item->setHidden(!visible);
    }
    updateSummary();
}

void ImagePanel::updateSummary()
{
    int checked = 0, visible = 0;
    for (int i = 0; i < m_grid->count(); ++i) {
        const QListWidgetItem *item = m_grid->item(i);
        if (item->isHidden())
            continue;
        ++visible;
        checked += item->checkState() == Qt::Checked;
    }
    m_summary->setText(tr("%1 / %2 cochée(s)").arg(checked).arg(visible));
    m_saveButton->setEnabled(checked > 0);
}

void ImagePanel::saveSelected()
{
    QString dir = QDir::fromNativeSeparators(m_outputDir->text().trimmed());
    if (dir.isEmpty())
        dir = QDir::fromNativeSeparators(defaultOutputDir());
    if (m_subfolder->isChecked() && !m_pageUrl.host().isEmpty()) {
        QString host = m_pageUrl.host();
        if (host.startsWith(QLatin1String("www.")))
            host = host.mid(4);
        dir = QDir(dir).filePath(host);
    }
    if (!QDir().mkpath(dir)) {
        m_summary->setText(tr("Dossier inaccessible."));
        return;
    }
    const QString convert = m_saveFormat->currentData().toString();
    QStringList written;
    int failed = 0;
    QVector<int> todo;
    for (int i = 0; i < m_grid->count(); ++i) {
        const QListWidgetItem *item = m_grid->item(i);
        if (!item->isHidden() && item->checkState() == Qt::Checked)
            todo << item->data(Qt::UserRole).toInt();
    }
    m_progress->setRange(0, int(todo.size()));
    m_progress->setValue(0);
    m_progress->show();
    for (int idx : todo) {
        const Image &img = m_images.at(idx);
        QString name = images::fileNameFor(img.url, img.mime, img.data);
        QByteArray bytes = img.data;
        if (!convert.isEmpty() && img.decodable) {
            QSize full;
            QImage q = decode(img.data, images::detectExtension(img.data, img.mime), &full);
            if (convert == QLatin1String("jpg")) {
                QImage flat(q.size(), QImage::Format_RGB32);
                flat.fill(Qt::white);
                QPainter p(&flat);
                p.drawImage(0, 0, q);
                p.end();
                q = flat;
            }
            QByteArray out;
            QBuffer buffer(&out);
            buffer.open(QIODevice::WriteOnly);
            if (q.save(&buffer, convert == QLatin1String("jpg") ? "JPG" : "PNG", convert == QLatin1String("jpg") ? 92 : -1)) {
                bytes = out;
                name = QFileInfo(name).completeBaseName() + '.' + convert;
            }
        }
        name = images::uniqueName(dir, name, written);
        QFile f(QDir(dir).filePath(name));
        if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size())
            written << name;
        else
            ++failed;
        m_progress->setValue(m_progress->value() + 1);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    m_progress->hide();
    m_summary->setText(failed ? tr("%1 enregistrée(s), %2 en échec").arg(written.size()).arg(failed)
                              : tr("%n image(s) enregistrée(s)", nullptr, int(written.size())));
    if (!written.isEmpty())
        m_status->setText(tr("Enregistrées dans %1").arg(QDir::toNativeSeparators(dir)));
}

} // namespace mt
