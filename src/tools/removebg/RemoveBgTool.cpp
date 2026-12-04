#include "tools/removebg/RemoveBgTool.h"

#include "core/Download.h"
#include "core/Format.h"
#include "core/Ui.h"
#include "tools/removebg/MaskCanvas.h"
#include "tools/removebg/OnnxRuntime.h"
#include "tools/removebg/RemoveBgEngine.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QImageReader>
#include <QPainter>
#include <QProgressBar>
#include <QPromise>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QtConcurrent/QtConcurrentRun>

namespace mt {

namespace {

constexpr int kPreviewMax = 1600;
const QColor kAccent(0xA7, 0x8B, 0xFA);

QString imageFilter()
{
    return QObject::tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff *.gif *.jfif *.avif *.heic)");
}

QImage readImage(const QString &path, QString *error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull() && error)
        *error = reader.errorString();
    return img;
}

QImage flatten(const QImage &img, const QColor &color)
{
    QImage out(img.size(), QImage::Format_RGB32);
    out.fill(color);
    QPainter p(&out);
    p.drawImage(0, 0, img);
    return out;
}

struct Pipeline
{
    QImage source;
    QImage rawMask;
    QImage edits;
    matting::Refine refine;
    matting::Background background;
    bool decontaminate = false;
    double scale = 1.0;
    bool crop = false;
};

QImage runPipeline(const Pipeline &p, QImage *finalMask = nullptr)
{
    QImage mask = matting::refineMask(p.rawMask, p.refine, p.scale);
    if (!p.edits.isNull())
        mask = matting::applyEdits(mask, p.edits);
    QImage out = matting::composite(p.source, mask, p.background, p.decontaminate);
    if (p.crop) {
        const int margin = std::max(4, std::max(mask.width(), mask.height()) / 40);
        const QRect box = matting::subjectBounds(mask, 16, margin);
        if (box.isValid()) {
            out = out.copy(box);
            mask = mask.copy(box);
        }
    }
    if (finalMask)
        *finalMask = mask;
    return out;
}

QSlider *slider(int min, int max, int value)
{
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(min, max);
    s->setValue(value);
    return s;
}

QToolButton *toolButton(const QString &icon, const QString &text, const QString &tip)
{
    auto *b = new QToolButton;
    b->setIcon(icons::stateful(icon, theme::text, theme::onAccent));
    b->setText(text);
    b->setToolTip(tip);
    b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    b->setCheckable(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setIconSize(QSize(16, 16));
    b->setObjectName(QStringLiteral("NavButton"));
    return b;
}

} // namespace

QString RemoveBgTool::name() const
{
    return QObject::tr("Détourage (Remove BG)");
}

QString RemoveBgTool::description() const
{
    return QObject::tr("Supprimez l'arrière-plan d'une photo en un clic, hors ligne : fond transparent, couleur, "
                       "image ou flou, avec retouche des bords.");
}

ToolPage *RemoveBgTool::createPage(QWidget *parent)
{
    return new RemoveBgPage(parent);
}

RemoveBgPage::RemoveBgPage(QWidget *parent)
    : ToolPage(parent), m_download(new FileDownload(this)), m_renderTimer(new QTimer(this)),
      m_renderWatcher(new QFutureWatcher<QImage>(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(18);
    root->addLayout(ui::pageHeader(QStringLiteral("utilities/eraser"), kAccent, tr("Détourage (Remove BG)"),
                                   tr("Supprimez l'arrière-plan d'une image. Tout se passe sur votre ordinateur : "
                                      "vos photos ne sont envoyées nulle part.")));
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    splitter->addWidget(buildCanvasCard());
    splitter->addWidget(buildSettings());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({860, 340});
    root->addWidget(splitter, 1);

    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(40);
    connect(m_renderTimer, &QTimer::timeout, this, &RemoveBgPage::render);
    connect(m_renderWatcher, &QFutureWatcher<QImage>::finished, this, [this] {
        const int gen = m_renderWatcher->property("generation").toInt();
        if (gen == m_renderGeneration)
            m_canvas->setResult(m_renderWatcher->result());
        else
            render(); // des réglages ont changé pendant le calcul
    });

    connect(m_download, &FileDownload::progress, this, [this](qint64 r, qint64 t) {
        m_progress->setRange(0, t > 0 ? 1000 : 0);
        if (t > 0)
            m_progress->setValue(int(r * 1000 / t));
        m_status->setText(tr("Téléchargement… %1 / %2").arg(fmt::size(r), fmt::size(t)));
    });
    connect(m_download, &FileDownload::failed, this, [this](const QString &msg) {
        setBusy(false);
        m_status->setText(msg);
        refreshEngineState();
    });
    connect(m_download, &FileDownload::finished, this, [this](const QString &path) {
        if (m_download->property("kind").toString() == QLatin1String("runtime")) {
            m_status->setText(tr("Installation du moteur…"));
            auto *watcher = new QFutureWatcher<QString>(this);
            connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
                const QString err = watcher->result();
                watcher->deleteLater();
                setBusy(false);
                if (!err.isEmpty()) {
                    m_status->setText(err);
                    refreshEngineState();
                    return;
                }
                refreshEngineState();
                if (!matting::isInstalled(currentModel()) && m_customModel.isEmpty())
                    downloadModel();
                else
                    runModel();
            });
            watcher->setFuture(QtConcurrent::run([path] {
                QString err;
                onnx::installFromPackage(path, &err);
                return err;
            }));
            return;
        }
        setBusy(false);
        refreshEngineState();
        runModel();
    });

    QSettings st;
    st.beginGroup(QStringLiteral("removebg"));
    // Restauration sans déclencher les réactions (ni sauvegarde partielle, ni dialogue).
    const QSignalBlocker b1(m_model), b2(m_hardness), b3(m_shift), b4(m_feather), b5(m_mainSubject),
        b6(m_decontaminate), b7(m_blur), b8(m_exportFormat), b9(m_crop), b10(m_bgGroup);
    m_customModel = st.value("customModel").toString();
    const QString savedModel = st.value("model", "isnet").toString();
    m_model->setCurrentIndex(qMax(0, m_model->findData(savedModel == QLatin1String("custom") && m_customModel.isEmpty()
                                                           ? QStringLiteral("isnet") : savedModel)));
    m_hardness->setValue(st.value("hardness", 25).toInt());
    m_shift->setValue(st.value("shift", 0).toInt());
    m_feather->setValue(st.value("feather", 0).toInt());
    m_mainSubject->setChecked(st.value("mainSubject", false).toBool());
    m_decontaminate->setChecked(st.value("decontaminate", true).toBool());
    m_bgColor = QColor(st.value("bgColor", "#ffffff").toString());
    if (auto *b = m_bgGroup->button(st.value("bgKind", 0).toInt()); b && st.value("bgKind", 0).toInt() != 2)
        b->setChecked(true);
    m_blur->setValue(st.value("blur", 24).toInt());
    m_exportFormat->setCurrentIndex(qMax(0, m_exportFormat->findData(st.value("format", "png").toString())));
    m_crop->setChecked(st.value("crop", false).toBool());
    st.endGroup();
    const int kind = m_bgGroup->checkedId();
    m_colorRow->setVisible(kind == 1);
    m_pictureRow->setVisible(kind == 2);
    m_blurRow->setVisible(kind == 3);
    refreshEngineState();
}

RemoveBgPage::~RemoveBgPage()
{
    m_renderWatcher->waitForFinished();
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

QWidget *RemoveBgPage::buildCanvasCard()
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);

    auto *bar = new QHBoxLayout;
    bar->setSpacing(6);
    m_openButton = ui::button(tr("Ouvrir une image"), QStringLiteral("image"), true);
    bar->addWidget(m_openButton);
    bar->addSpacing(10);
    m_compare = toolButton(QStringLiteral("compare"), tr("Avant / après"), tr("Comparer avec l'original (faites glisser le curseur)"));
    m_keepBrush = toolButton(QStringLiteral("utilities/brush"), tr("Garder"), tr("Pinceau : rétablir des zones effacées par erreur"));
    m_eraseBrush = toolButton(QStringLiteral("utilities/eraser"), tr("Effacer"), tr("Pinceau : effacer des restes de fond"));
    bar->addWidget(m_compare);
    bar->addWidget(m_keepBrush);
    bar->addWidget(m_eraseBrush);
    m_brushSize = slider(6, 200, 40);
    m_brushSize->setFixedWidth(110);
    m_brushSize->setToolTip(tr("Taille du pinceau"));
    bar->addWidget(m_brushSize);
    m_undoButton = ui::iconButton(QStringLiteral("undo"), tr("Annuler la dernière retouche (Ctrl+Z)"));
    m_undoButton->setShortcut(QKeySequence::Undo);
    m_resetEdits = ui::iconButton(QStringLiteral("refresh"), tr("Effacer toutes les retouches au pinceau"));
    bar->addWidget(m_undoButton);
    bar->addWidget(m_resetEdits);
    bar->addStretch();
    auto *fit = ui::iconButton(QStringLiteral("zoom-out"), tr("Ajuster à la fenêtre (double-clic)"));
    bar->addWidget(fit);
    v->addLayout(bar);

    m_canvas = new MaskCanvas;
    m_canvas->setPlaceholder(tr("Ouvrez ou déposez une image ici.\nMolette : zoom · clic droit : déplacer"));
    v->addWidget(m_canvas, 1);

    auto *bottom = new QHBoxLayout;
    m_status = ui::label(QString(), "Muted");
    m_status->setWordWrap(true);
    m_progress = new QProgressBar;
    m_progress->setFixedWidth(160);
    m_progress->setFixedHeight(8);
    m_progress->setTextVisible(false);
    m_progress->hide();
    bottom->addWidget(m_status, 1);
    bottom->addWidget(m_progress);
    v->addLayout(bottom);

    auto *brushGroup = new QButtonGroup(this);
    brushGroup->setExclusive(false);
    brushGroup->addButton(m_keepBrush);
    brushGroup->addButton(m_eraseBrush);
    connect(m_keepBrush, &QToolButton::toggled, this, [this](bool on) {
        if (on)
            m_eraseBrush->setChecked(false);
        m_canvas->setTool(on ? MaskCanvas::Tool::Keep
                             : (m_eraseBrush->isChecked() ? MaskCanvas::Tool::Erase : MaskCanvas::Tool::None));
    });
    connect(m_eraseBrush, &QToolButton::toggled, this, [this](bool on) {
        if (on)
            m_keepBrush->setChecked(false);
        m_canvas->setTool(on ? MaskCanvas::Tool::Erase
                             : (m_keepBrush->isChecked() ? MaskCanvas::Tool::Keep : MaskCanvas::Tool::None));
    });
    connect(m_compare, &QToolButton::toggled, m_canvas, &MaskCanvas::setCompare);
    connect(m_brushSize, &QSlider::valueChanged, m_canvas, &MaskCanvas::setBrushSize);
    connect(fit, &QPushButton::clicked, m_canvas, &MaskCanvas::fit);
    connect(m_openButton, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Ouvrir une image"),
                                                          QSettings().value("removebg/lastDir").toString(), imageFilter());
        if (!file.isEmpty())
            loadImage(file);
    });
    connect(m_canvas, &MaskCanvas::filesDropped, this, [this](const QStringList &files) { loadImage(files.first()); });
    connect(m_canvas, &MaskCanvas::strokeStarted, this, [this] {
        if (m_edits.isNull())
            return;
        m_undo.push_back(m_edits);
        if (m_undo.size() > 30)
            m_undo.removeFirst();
        m_undoButton->setEnabled(true);
    });
    connect(m_canvas, &MaskCanvas::stroke, this, &RemoveBgPage::paintStroke);
    connect(m_undoButton, &QPushButton::clicked, this, [this] {
        if (m_undo.isEmpty())
            return;
        m_edits = m_undo.takeLast();
        m_undoButton->setEnabled(!m_undo.isEmpty());
        scheduleRender();
    });
    connect(m_resetEdits, &QPushButton::clicked, this, [this] {
        if (m_edits.isNull())
            return;
        m_undo.push_back(m_edits);
        m_edits.fill(Qt::transparent);
        m_undoButton->setEnabled(true);
        scheduleRender();
    });
    m_undoButton->setEnabled(false);
    return card;
}

QWidget *RemoveBgPage::buildSettings()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(320);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);
    auto makeForm = [](QGroupBox *box) {
        auto *f = new QFormLayout(box);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        f->setHorizontalSpacing(12);
        f->setVerticalSpacing(10);
        return f;
    };

    // --- Moteur et modèle ---
    auto *modelBox = new QGroupBox(tr("MODÈLE"));
    auto *mv = new QVBoxLayout(modelBox);
    m_runtimeBox = new QLabel(tr("Le moteur d'intelligence artificielle (ONNX Runtime, Microsoft, licence MIT) "
                                 "n'est pas encore installé. Il est téléchargé une seule fois (≈ 105 Mo)."));
    m_runtimeBox->setObjectName(QStringLiteral("WarningBox"));
    m_runtimeBox->setWordWrap(true);
    m_runtimeButton = ui::button(tr("Installer le moteur"), QStringLiteral("download"), true);
    mv->addWidget(m_runtimeBox);
    mv->addWidget(m_runtimeButton);
    m_model = new QComboBox;
    for (const matting::Model &m : matting::models())
        m_model->addItem(m.label, m.id);
    m_model->addItem(tr("Autre modèle .onnx…"), QStringLiteral("custom"));
    m_modelInfo = ui::label(QString(), "Muted");
    m_modelInfo->setWordWrap(true);
    m_modelButton = ui::button(tr("Télécharger le modèle"), QStringLiteral("download"));
    mv->addWidget(m_model);
    mv->addWidget(m_modelInfo);
    mv->addWidget(m_modelButton);
    v->addWidget(modelBox);

    // --- Bords ---
    auto *edgeBox = new QGroupBox(tr("BORDS"));
    auto *ef = makeForm(edgeBox);
    m_hardness = slider(0, 100, 25);
    m_hardness->setToolTip(tr("Vers la gauche : bords doux (cheveux, fourrure). Vers la droite : bords nets (objets)."));
    m_shift = slider(-20, 20, 0);
    m_shift->setProperty("bipolar", true);
    m_shift->setToolTip(tr("Rétrécit (gauche) ou élargit (droite) la zone gardée, en pixels."));
    m_feather = slider(0, 20, 0);
    m_feather->setToolTip(tr("Adoucit la transition entre le sujet et le fond."));
    m_mainSubject = new QCheckBox(tr("Garder seulement le sujet principal"));
    m_mainSubject->setToolTip(tr("Supprime les petites zones isolées gardées par erreur."));
    m_decontaminate = new QCheckBox(tr("Nettoyer le halo de l'ancien fond"));
    m_decontaminate->setToolTip(tr("Corrige les couleurs des bords semi-transparents (cheveux), qui gardent sinon "
                                   "un reflet de l'ancien arrière-plan."));
    ef->addRow(tr("Netteté"), m_hardness);
    ef->addRow(tr("Contour"), m_shift);
    ef->addRow(tr("Adoucir"), m_feather);
    ef->addRow(m_mainSubject);
    ef->addRow(m_decontaminate);
    v->addWidget(edgeBox);

    // --- Fond ---
    auto *bgBox = new QGroupBox(tr("NOUVEAU FOND"));
    auto *bv = new QVBoxLayout(bgBox);
    auto *kinds = new QHBoxLayout;
    kinds->setSpacing(4);
    m_bgGroup = new QButtonGroup(this);
    const QStringList kindNames = {tr("Aucun"), tr("Couleur"), tr("Image"), tr("Flou")};
    for (int i = 0; i < kindNames.size(); ++i) {
        auto *b = new QToolButton;
        b->setText(kindNames.at(i));
        b->setCheckable(true);
        b->setObjectName(QStringLiteral("NavButton"));
        b->setCursor(Qt::PointingHandCursor);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_bgGroup->addButton(b, i);
        kinds->addWidget(b);
    }
    m_bgGroup->button(0)->setChecked(true);
    bv->addLayout(kinds);

    m_colorRow = new QWidget;
    auto *cr = new QHBoxLayout(m_colorRow);
    cr->setContentsMargins(0, 4, 0, 0);
    cr->setSpacing(6);
    for (const QColor &c : {QColor(Qt::white), QColor(Qt::black), QColor(0xF3, 0xF4, 0xF6), QColor(0x8B, 0x5C, 0xF6),
                            QColor(0x22, 0xD3, 0xEE), QColor(0x34, 0xD3, 0x99), QColor(0xFB, 0xBF, 0x24),
                            QColor(0xF8, 0x71, 0x71)}) {
        auto *sw = new QPushButton;
        sw->setFixedSize(22, 22);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setToolTip(c.name());
        sw->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid rgba(128,128,128,0.6); "
                                         "border-radius: 11px; padding: 0; min-height: 0; }").arg(c.name()));
        connect(sw, &QPushButton::clicked, this, [this, c] {
            m_bgColor = c;
            m_colorButton->setIcon(QIcon());
            scheduleRender();
            saveSettings();
        });
        cr->addWidget(sw);
    }
    m_colorButton = ui::iconButton(QStringLiteral("palette"), tr("Autre couleur…"));
    cr->addWidget(m_colorButton);
    cr->addStretch();
    bv->addWidget(m_colorRow);

    m_pictureRow = new QWidget;
    auto *pr = new QHBoxLayout(m_pictureRow);
    pr->setContentsMargins(0, 4, 0, 0);
    auto *choosePicture = ui::button(tr("Choisir une image…"), QStringLiteral("image"));
    m_pictureName = ui::label(QString(), "Muted");
    m_pictureName->setWordWrap(true);
    pr->addWidget(choosePicture);
    pr->addWidget(m_pictureName, 1);
    bv->addWidget(m_pictureRow);

    m_blurRow = new QWidget;
    auto *brl = new QHBoxLayout(m_blurRow);
    brl->setContentsMargins(0, 4, 0, 0);
    m_blur = slider(6, 80, 24);
    brl->addWidget(ui::label(tr("Intensité"), "Muted"));
    brl->addWidget(m_blur, 1);
    bv->addWidget(m_blurRow);
    v->addWidget(bgBox);

    // --- Export ---
    auto *exportBox = new QGroupBox(tr("ENREGISTRER"));
    auto *xv = new QVBoxLayout(exportBox);
    auto *xf = new QFormLayout;
    xf->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_exportFormat = new QComboBox;
    m_exportFormat->addItem(tr("PNG (transparence)"), QStringLiteral("png"));
    m_exportFormat->addItem(tr("WebP (transparence, léger)"), QStringLiteral("webp"));
    m_exportFormat->addItem(tr("JPG (fond opaque)"), QStringLiteral("jpg"));
    xf->addRow(tr("Format"), m_exportFormat);
    xv->addLayout(xf);
    m_crop = new QCheckBox(tr("Recadrer autour du sujet"));
    xv->addWidget(m_crop);
    auto *buttons = new QHBoxLayout;
    m_saveButton = ui::button(tr("Enregistrer…"), QStringLiteral("save"), true);
    m_copyButton = ui::iconButton(QStringLiteral("copy"), tr("Copier l'image dans le presse-papiers"));
    buttons->addWidget(m_saveButton, 1);
    buttons->addWidget(m_copyButton);
    xv->addLayout(buttons);
    m_batchButton = ui::button(tr("Détourer plusieurs images…"), QStringLiteral("folder"));
    m_batchButton->setToolTip(tr("Applique le modèle et les réglages actuels (sans les retouches au pinceau) "
                                 "à une série d'images."));
    xv->addWidget(m_batchButton);
    v->addWidget(exportBox);
    v->addStretch();
    scroll->setWidget(w);

    // Connexions
    connect(m_runtimeButton, &QPushButton::clicked, this, &RemoveBgPage::installRuntime);
    connect(m_modelButton, &QPushButton::clicked, this, &RemoveBgPage::downloadModel);
    connect(m_model, &QComboBox::currentIndexChanged, this, [this] {
        if (m_model->currentData().toString() == QLatin1String("custom")) {
            const QString file = QFileDialog::getOpenFileName(this, tr("Modèle ONNX de détourage"), m_customModel,
                                                              tr("Modèles ONNX (*.onnx)"));
            if (!file.isEmpty())
                m_customModel = file;
            if (m_customModel.isEmpty()) {
                const QSignalBlocker block(m_model);
                m_model->setCurrentIndex(0);
            }
        }
        saveSettings();
        refreshEngineState();
        runModel();
    });
    for (QSlider *s : {m_hardness, m_shift, m_feather, m_blur})
        connect(s, &QSlider::valueChanged, this, [this] {
            scheduleRender();
            saveSettings();
        });
    for (QCheckBox *c : {m_mainSubject, m_decontaminate})
        connect(c, &QCheckBox::toggled, this, [this] {
            scheduleRender();
            saveSettings();
        });
    connect(m_bgGroup, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *, bool on) {
        if (!on)
            return;
        const int kind = m_bgGroup->checkedId();
        m_colorRow->setVisible(kind == 1);
        m_pictureRow->setVisible(kind == 2);
        m_blurRow->setVisible(kind == 3);
        if (kind == 0 && m_exportFormat->currentData().toString() == QLatin1String("jpg"))
            m_exportFormat->setCurrentIndex(0);
        scheduleRender();
        saveSettings();
    });
    connect(m_colorButton, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_bgColor, this, tr("Couleur du fond"));
        if (!c.isValid())
            return;
        m_bgColor = c;
        scheduleRender();
        saveSettings();
    });
    connect(choosePicture, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Image de fond"),
                                                          QSettings().value("removebg/lastDir").toString(), imageFilter());
        if (file.isEmpty())
            return;
        QString err;
        const QImage img = readImage(file, &err);
        if (img.isNull()) {
            m_pictureName->setText(err);
            return;
        }
        m_bgPicture = img;
        m_pictureName->setText(QFileInfo(file).fileName());
        scheduleRender();
    });
    connect(m_exportFormat, &QComboBox::currentIndexChanged, this, [this] { saveSettings(); });
    connect(m_crop, &QCheckBox::toggled, this, [this] { saveSettings(); });
    connect(m_saveButton, &QPushButton::clicked, this, &RemoveBgPage::exportImage);
    connect(m_copyButton, &QPushButton::clicked, this, &RemoveBgPage::copyImage);
    connect(m_batchButton, &QPushButton::clicked, this, &RemoveBgPage::batchProcess);
    return scroll;
}

void RemoveBgPage::saveSettings() const
{
    QSettings st;
    st.beginGroup(QStringLiteral("removebg"));
    st.setValue("model", m_model->currentData());
    st.setValue("customModel", m_customModel);
    st.setValue("hardness", m_hardness->value());
    st.setValue("shift", m_shift->value());
    st.setValue("feather", m_feather->value());
    st.setValue("mainSubject", m_mainSubject->isChecked());
    st.setValue("decontaminate", m_decontaminate->isChecked());
    st.setValue("bgColor", m_bgColor.name());
    st.setValue("bgKind", m_bgGroup->checkedId());
    st.setValue("blur", m_blur->value());
    st.setValue("format", m_exportFormat->currentData());
    st.setValue("crop", m_crop->isChecked());
}

matting::Model RemoveBgPage::currentModel() const
{
    const QString id = m_model->currentData().toString();
    if (id == QLatin1String("custom")) {
        matting::Model m = matting::models().last(); // normalisation de type U²-Net par défaut
        m.id = id;
        m.label = QFileInfo(m_customModel).fileName();
        m.file = m_customModel;
        m.bytes = 0;
        return m;
    }
    return matting::model(id);
}

QString RemoveBgPage::currentModelFile() const
{
    const matting::Model m = currentModel();
    return m.id == QLatin1String("custom") ? m_customModel : matting::modelPath(m);
}

matting::Refine RemoveBgPage::refineSettings() const
{
    matting::Refine r;
    r.hardness = m_hardness->value();
    r.shift = m_shift->value();
    r.feather = m_feather->value();
    r.mainSubjectOnly = m_mainSubject->isChecked();
    return r;
}

matting::Background RemoveBgPage::background() const
{
    matting::Background bg;
    bg.kind = matting::Background::Kind(qMax(0, m_bgGroup->checkedId()));
    bg.color = m_bgColor;
    bg.picture = m_bgPicture;
    bg.blur = m_blur->value();
    return bg;
}

// ---------------------------------------------------------------------------
// Moteur, modèles
// ---------------------------------------------------------------------------

void RemoveBgPage::refreshEngineState()
{
    const bool runtime = onnx::isAvailable();
    m_runtimeBox->setVisible(!runtime);
    m_runtimeButton->setVisible(!runtime);
    m_runtimeButton->setEnabled(!m_busy);
    const matting::Model m = currentModel();
    const bool custom = m.id == QLatin1String("custom");
    const bool installed = custom ? QFileInfo(m_customModel).isFile() : matting::isInstalled(m);
    QString info = custom ? QDir::toNativeSeparators(m_customModel) : m.description;
    if (!custom)
        info += '\n' + (installed ? tr("✓ Installé") : tr("À télécharger une seule fois (%1).").arg(fmt::size(m.bytes)));
    m_modelInfo->setText(info);
    m_modelButton->setVisible(!installed && !custom);
    m_modelButton->setText(runtime ? tr("Télécharger le modèle") : tr("Installer le moteur et le modèle"));
    m_modelButton->setEnabled(!m_busy);
    const bool ready = runtime && installed;
    const bool hasResult = !m_rawMask.isNull();
    for (QWidget *wdg : {static_cast<QWidget *>(m_saveButton), static_cast<QWidget *>(m_copyButton),
                         static_cast<QWidget *>(m_keepBrush), static_cast<QWidget *>(m_eraseBrush),
                         static_cast<QWidget *>(m_compare)})
        wdg->setEnabled(hasResult && !m_busy);
    m_batchButton->setEnabled(ready && !m_busy);
    if (!m_busy && m_source.isNull())
        m_status->setText(ready ? tr("Prêt. Ouvrez une image pour commencer.")
                                : tr("Installez le moteur et le modèle pour détourer (une seule fois)."));
}

void RemoveBgPage::installRuntime()
{
    if (m_busy)
        return;
    setBusy(true, tr("Téléchargement du moteur ONNX Runtime…"));
    m_download->setProperty("kind", QStringLiteral("runtime"));
    m_download->start(onnx::packageUrl(), QDir(toolsDirectory()).filePath(QStringLiteral("onnxruntime.nupkg")),
                      10 * 1024 * 1024);
}

void RemoveBgPage::downloadModel()
{
    if (m_busy)
        return;
    if (!onnx::isAvailable()) {
        installRuntime(); // le modèle suit automatiquement
        return;
    }
    const matting::Model m = currentModel();
    if (m.id == QLatin1String("custom"))
        return;
    setBusy(true, tr("Téléchargement du modèle %1…").arg(m.label));
    m_download->setProperty("kind", QStringLiteral("model"));
    m_download->start(m.url, matting::modelPath(m), qMin<qint64>(m.bytes, 1024 * 1024));
}

void RemoveBgPage::setBusy(bool busy, const QString &text)
{
    m_busy = busy;
    m_progress->setVisible(busy);
    if (busy) {
        m_progress->setRange(0, 0);
        m_status->setText(text);
    }
    m_openButton->setEnabled(!busy);
    m_model->setEnabled(!busy);
    refreshEngineState();
}

// ---------------------------------------------------------------------------
// Image et détourage
// ---------------------------------------------------------------------------

void RemoveBgPage::openFiles(const QStringList &files)
{
    if (!files.isEmpty())
        loadImage(files.first());
}

bool RemoveBgPage::loadImage(const QString &path)
{
    if (m_busy)
        return false;
    QString err;
    QImage img = readImage(path, &err);
    if (img.isNull()) {
        m_status->setText(tr("Impossible d'ouvrir %1 : %2").arg(QFileInfo(path).fileName(), err));
        return false;
    }
    QSettings().setValue("removebg/lastDir", QFileInfo(path).absolutePath());
    m_path = path;
    m_source = img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    m_previewScale = std::min(1.0, double(kPreviewMax) / std::max(m_source.width(), m_source.height()));
    m_preview = m_previewScale < 1.0 ? m_source.scaled(m_source.size() * m_previewScale, Qt::KeepAspectRatio,
                                                       Qt::SmoothTransformation)
                                     : m_source;
    m_rawMask = QImage();
    m_rawPreview = QImage();
    m_edits = QImage(m_preview.size(), QImage::Format_ARGB32);
    m_edits.fill(Qt::transparent);
    m_undo.clear();
    m_undoButton->setEnabled(false);
    m_canvas->setResult(QImage());
    m_canvas->setOriginal(m_preview);
    m_status->setText(tr("%1 · %2 × %3").arg(QFileInfo(path).fileName()).arg(m_source.width()).arg(m_source.height()));
    refreshEngineState();
    runModel();
    return true;
}

void RemoveBgPage::runModel()
{
    if (m_source.isNull() || m_busy)
        return;
    const matting::Model m = currentModel();
    const QString file = currentModelFile();
    if (!onnx::isAvailable() || !QFileInfo(file).isFile()) {
        m_status->setText(tr("Installez le moteur et le modèle (bouton à droite) pour détourer cette image."));
        return;
    }
    setBusy(true, tr("Détourage en cours (%1)…").arg(m.label));
    auto *watcher = new QFutureWatcher<removebg::Prediction>(this);
    connect(watcher, &QFutureWatcher<removebg::Prediction>::finished, this, [this, watcher] {
        const removebg::Prediction p = watcher->result();
        watcher->deleteLater();
        setBusy(false);
        if (!p.error.isEmpty()) {
            m_status->setText(p.error);
            return;
        }
        m_rawMask = p.mask;
        m_rawPreview = m_previewScale < 1.0 ? p.mask.scaled(m_preview.size(), Qt::IgnoreAspectRatio,
                                                            Qt::SmoothTransformation)
                                            : p.mask;
        m_status->setText(tr("Détouré en %1 s. Retouchez les bords si besoin, puis enregistrez.")
                              .arg(QLocale().toString(p.milliseconds / 1000.0, 'f', 1)));
        refreshEngineState();
        render();
    });
    const QImage source = m_source;
    watcher->setFuture(QtConcurrent::run([source, m, file] { return removebg::predict(source, m, file); }));
}

void RemoveBgPage::scheduleRender()
{
    if (!m_rawPreview.isNull())
        m_renderTimer->start();
}

void RemoveBgPage::render()
{
    if (m_rawPreview.isNull())
        return;
    ++m_renderGeneration;
    if (m_renderWatcher->isRunning())
        return; // relancé à la fin du calcul en cours
    Pipeline p;
    p.source = m_preview;
    p.rawMask = m_rawPreview;
    p.edits = m_edits;
    p.refine = refineSettings();
    p.background = background();
    p.decontaminate = m_decontaminate->isChecked();
    p.scale = m_previewScale;
    m_renderWatcher->setProperty("generation", m_renderGeneration);
    m_renderWatcher->setFuture(QtConcurrent::run([p] { return runPipeline(p); }));
}

void RemoveBgPage::paintStroke(const QPointF &from, const QPointF &to, double radius, bool keep)
{
    if (m_edits.isNull())
        return;
    QPainter painter(&m_edits);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    const QColor c(keep ? 255 : 0, 0, 0, 255);
    painter.setPen(QPen(c, std::max(1.0, radius * 2), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (from == to) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(c);
        painter.drawEllipse(from, radius, radius);
    } else {
        painter.drawLine(from, to);
    }
    painter.end();
    scheduleRender();
}

QImage RemoveBgPage::finalImage() const
{
    Pipeline p;
    p.source = m_source;
    p.rawMask = m_rawMask;
    p.edits = m_edits;
    p.refine = refineSettings();
    p.background = background();
    p.decontaminate = m_decontaminate->isChecked();
    p.scale = 1.0;
    p.crop = m_crop->isChecked();
    return runPipeline(p);
}

void RemoveBgPage::exportImage()
{
    if (m_rawMask.isNull())
        return;
    const QString fmtId = m_exportFormat->currentData().toString();
    const QFileInfo fi(m_path);
    QString dir = QSettings().value("removebg/exportDir", fi.absolutePath()).toString();
    const QString suggested = QDir(dir).filePath(fi.completeBaseName() + tr("-detoure") + '.' + fmtId);
    const QString file = QFileDialog::getSaveFileName(
        this, tr("Enregistrer l'image détourée"), suggested,
        fmtId == QLatin1String("jpg") ? tr("JPEG (*.jpg)") : fmtId == QLatin1String("webp") ? tr("WebP (*.webp)") : tr("PNG (*.png)"));
    if (file.isEmpty())
        return;
    QSettings().setValue("removebg/exportDir", QFileInfo(file).absolutePath());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QImage out = finalImage();
    if (fmtId == QLatin1String("jpg"))
        out = flatten(out, background().kind == matting::Background::Color ? m_bgColor : QColor(Qt::white));
    const bool ok = out.save(file, fmtId.toUpper().toLatin1().constData(), fmtId == QLatin1String("png") ? -1 : 92);
    QApplication::restoreOverrideCursor();
    if (ok) {
        m_status->setText(tr("Enregistré : %1").arg(QDir::toNativeSeparators(file)));
    } else {
        m_status->setText(fmtId == QLatin1String("webp")
                              ? tr("Le format WebP n'est pas disponible sur ce système : choisissez PNG.")
                              : tr("Impossible d'enregistrer %1").arg(QDir::toNativeSeparators(file)));
    }
}

void RemoveBgPage::copyImage()
{
    if (m_rawMask.isNull())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QApplication::clipboard()->setImage(finalImage());
    QApplication::restoreOverrideCursor();
    m_status->setText(tr("Image copiée dans le presse-papiers."));
}

void RemoveBgPage::batchProcess()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Images à détourer"),
                                                            QSettings().value("removebg/lastDir").toString(), imageFilter());
    if (files.isEmpty())
        return;
    const QString outDir = QFileDialog::getExistingDirectory(this, tr("Dossier des images détourées"),
                                                             QFileInfo(files.first()).absolutePath());
    if (outDir.isEmpty())
        return;
    const matting::Model model = currentModel();
    const QString modelFile = currentModelFile();
    const matting::Refine refine = refineSettings();
    const matting::Background bg = background();
    const bool decontaminate = m_decontaminate->isChecked();
    const bool crop = m_crop->isChecked();
    QString fmtId = m_exportFormat->currentData().toString();
    const QColor flatColor = bg.kind == matting::Background::Color ? m_bgColor : QColor(Qt::white);

    setBusy(true, tr("Détourage de %n image(s)…", nullptr, int(files.size())));
    m_progress->setRange(0, int(files.size()));
    auto *watcher = new QFutureWatcher<int>(this);
    connect(watcher, &QFutureWatcher<int>::progressValueChanged, this, [this, n = files.size()](int v) {
        m_progress->setValue(v);
        m_status->setText(tr("Détourage… %1 / %2").arg(v).arg(n));
    });
    connect(watcher, &QFutureWatcher<int>::finished, this, [this, watcher, outDir, n = files.size()] {
        const int ok = watcher->future().resultCount() ? watcher->result() : 0;
        watcher->deleteLater();
        setBusy(false);
        m_status->setText(tr("%1 image(s) sur %2 détourée(s) dans %3").arg(ok).arg(n).arg(QDir::toNativeSeparators(outDir)));
        QDesktopServices::openUrl(QUrl::fromLocalFile(outDir));
    });
    watcher->setFuture(QtConcurrent::run([=](QPromise<int> &promise) {
        promise.setProgressRange(0, int(files.size()));
        int ok = 0, i = 0;
        for (const QString &f : files) {
            promise.setProgressValue(i++);
            QString err;
            const QImage img = readImage(f, &err);
            if (img.isNull())
                continue;
            const removebg::Prediction pred = removebg::predict(img, model, modelFile);
            if (!pred.error.isEmpty())
                continue;
            Pipeline p;
            p.source = img;
            p.rawMask = pred.mask;
            p.refine = refine;
            p.background = bg;
            p.decontaminate = decontaminate;
            p.crop = crop;
            QImage out = runPipeline(p);
            if (fmtId == QLatin1String("jpg"))
                out = flatten(out, flatColor);
            const QString base = QFileInfo(f).completeBaseName() + QObject::tr("-detoure");
            QString target = QDir(outDir).filePath(base + '.' + fmtId);
            for (int k = 2; QFileInfo::exists(target); ++k)
                target = QDir(outDir).filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(k).arg(fmtId));
            if (out.save(target, fmtId.toUpper().toLatin1().constData(), fmtId == QLatin1String("png") ? -1 : 92))
                ++ok;
        }
        promise.setProgressValue(i);
        promise.addResult(ok);
    }));
}

} // namespace mt
