#include "tools/resizer/ResizerTool.h"

#include "core/Format.h"
#include "core/Ui.h"
#include "tools/imaging/ImageIO.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPainter>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>

namespace mt {

namespace {
QString sourceFormat(const QString &path)
{
    QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("jpeg") || ext == QLatin1String("jfif"))
        ext = QStringLiteral("jpg");
    if (ext == QLatin1String("tif"))
        ext = QStringLiteral("tiff");
    return imageio::canWrite(ext) ? ext : QStringLiteral("png");
}
} // namespace

QString ResizerTool::name() const
{
    return QObject::tr("Redimensionneur d'images");
}

QString ResizerTool::description() const
{
    return QObject::tr("Redimensionnez des images par lots : pourcentage, dimensions, formats HD, 4K ou réseaux "
                       "sociaux, en JPG, PNG ou WebP.");
}

ToolPage *ResizerTool::createPage(QWidget *parent)
{
    return new ResizerPage(parent);
}

ResizerPage::ResizerPage(QWidget *parent)
    : ImageBatchPage(QStringLiteral("resizer"), QStringLiteral("imaging/resize"), QColor(0x38, 0xBD, 0xF8),
                     tr("Redimensionneur d'images"),
                     tr("Redimensionnez une ou des centaines d'images d'un coup, avec un rééchantillonnage de "
                        "haute qualité. Les originaux ne sont jamais modifiés."),
                     parent)
{
    QWidget *panel = buildSettings();

    QSettings st;
    const resize::Spec s = resize::Spec::fromJson(
        QJsonDocument::fromJson(st.value("resizer/spec").toByteArray()).object());
    m_mode->setCurrentIndex(int(s.mode));
    m_percent->setValue(s.percent);
    m_width->setValue(s.size.width());
    m_height->setValue(s.size.height());
    m_fit->setCurrentIndex(int(s.fit));
    m_pad = s.padColor;
    m_noUpscale->setChecked(s.noUpscale);
    m_quality->setCurrentIndex(int(s.quality));
    m_format->setCurrentIndex(qMax(0, m_format->findData(st.value("resizer/format", QString()).toString())));
    m_jpegQuality->setValue(st.value("resizer/quality", 88).toInt());
    m_pattern->setText(st.value("resizer/pattern", QStringLiteral("{nom}_{l}x{h}")).toString());
    updateState();

    finishSetup(panel, tr("Redimensionner"));
}

QWidget *ResizerPage::buildSettings()
{
    auto *host = new QWidget;
    auto *v = new QVBoxLayout(host);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    auto makeForm = [](QWidget *box) {
        auto *f = new QFormLayout(box);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        f->setHorizontalSpacing(14);
        f->setVerticalSpacing(10);
        return f;
    };

    auto *sizeBox = new QGroupBox(tr("TAILLE"));
    auto *sf = makeForm(sizeBox);
    m_preset = new QComboBox;
    m_preset->addItem(tr("Personnalisé"));
    QString group;
    for (const resize::Preset &p : resize::presets()) {
        if (p.group != group) {
            group = p.group;
            m_preset->insertSeparator(m_preset->count());
        }
        m_preset->addItem(QStringLiteral("%1 — %2 × %3").arg(p.label).arg(p.size.width()).arg(p.size.height()), p.id);
    }
    m_mode = new QComboBox;
    m_mode->addItem(tr("Pourcentage"));
    m_mode->addItem(tr("Largeur × hauteur"));
    m_mode->addItem(tr("Largeur fixe"));
    m_mode->addItem(tr("Hauteur fixe"));
    m_mode->addItem(tr("Plus grand côté"));
    m_percent = new QDoubleSpinBox;
    m_percent->setRange(1, 1000);
    m_percent->setDecimals(0);
    m_percent->setSuffix(QStringLiteral(" %"));
    m_width = new QSpinBox;
    m_width->setRange(1, 30000);
    m_width->setSuffix(QStringLiteral(" px"));
    m_height = new QSpinBox;
    m_height->setRange(1, 30000);
    m_height->setSuffix(QStringLiteral(" px"));
    m_percentLabel = new QLabel(tr("Échelle"));
    m_widthLabel = new QLabel(tr("Largeur"));
    m_heightLabel = new QLabel(tr("Hauteur"));
    m_fit = new QComboBox;
    m_fit->addItem(tr("Ajuster (garder les proportions)"));
    m_fit->addItem(tr("Remplir et recadrer au centre"));
    m_fit->addItem(tr("Étirer (déformer)"));
    m_fit->addItem(tr("Ajuster avec des bandes"));
    m_fitLabel = new QLabel(tr("Ratio"));
    m_padColor = new QPushButton;
    m_padColor->setCursor(Qt::PointingHandCursor);
    m_padLabel = new QLabel(tr("Bandes"));
    m_noUpscale = new QCheckBox(tr("Ne jamais agrandir les petites images"));
    sf->addRow(tr("Préréglage"), m_preset);
    sf->addRow(tr("Mode"), m_mode);
    sf->addRow(m_percentLabel, m_percent);
    sf->addRow(m_widthLabel, m_width);
    sf->addRow(m_heightLabel, m_height);
    sf->addRow(m_fitLabel, m_fit);
    sf->addRow(m_padLabel, m_padColor);
    sf->addRow(m_noUpscale);
    v->addWidget(sizeBox);

    auto *qualBox = new QGroupBox(tr("QUALITÉ"));
    auto *qf = makeForm(qualBox);
    m_quality = new QComboBox;
    m_quality->addItem(tr("Rapide (pixels bruts)"));
    m_quality->addItem(tr("Bonne (bilinéaire)"));
    m_quality->addItem(tr("Maximale (Lanczos 3)"));
    m_quality->setToolTip(tr("Lanczos donne l'image la plus nette, surtout pour les réductions."));
    qf->addRow(tr("Rééchantillonnage"), m_quality);
    v->addWidget(qualBox);

    auto *outBox = new QGroupBox(tr("FICHIERS DE SORTIE"));
    auto *of = makeForm(outBox);
    m_format = new QComboBox;
    m_format->addItem(tr("Identique à l'original"), QString());
    const QList<QPair<QString, QString>> formats = {
        {QStringLiteral("jpg"), QStringLiteral("JPEG")}, {QStringLiteral("png"), QStringLiteral("PNG")},
        {QStringLiteral("webp"), QStringLiteral("WebP")}, {QStringLiteral("tiff"), QStringLiteral("TIFF")},
        {QStringLiteral("bmp"), QStringLiteral("BMP")}};
    for (const auto &f : formats)
        if (imageio::canWrite(f.first))
            m_format->addItem(f.second, f.first);
    m_jpegQuality = new QSlider(Qt::Horizontal);
    m_jpegQuality->setRange(40, 100);
    m_jpegQualityLabel = new QLabel;
    m_pattern = new QLineEdit;
    m_pattern->setToolTip(tr("{nom} = nom d'origine, {l} = largeur, {h} = hauteur, {pct} = pourcentage"));
    m_patternHint = ui::label(QString(), "Muted");
    m_patternHint->setWordWrap(true);
    of->addRow(tr("Format"), m_format);
    of->addRow(m_jpegQualityLabel, m_jpegQuality);
    of->addRow(tr("Nom"), m_pattern);
    of->addRow(m_patternHint);
    v->addWidget(outBox);

    connect(m_preset, &QComboBox::activated, this, &ResizerPage::applyPreset);
    for (QComboBox *c : {m_mode, m_fit, m_quality, m_format})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            updateState();
            save();
        });
    connect(m_percent, &QDoubleSpinBox::valueChanged, this, [this] {
        updateState();
        save();
    });
    for (QSpinBox *s : {m_width, m_height})
        connect(s, &QSpinBox::valueChanged, this, [this] {
            if (!m_loading)
                m_preset->setCurrentIndex(0);
            updateState();
            save();
        });
    connect(m_noUpscale, &QCheckBox::toggled, this, [this] {
        updateState();
        save();
    });
    connect(m_jpegQuality, &QSlider::valueChanged, this, [this] {
        updateState();
        save();
    });
    connect(m_pattern, &QLineEdit::textChanged, this, [this] {
        updateState();
        save();
    });
    connect(m_padColor, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_pad, this, tr("Couleur des bandes"), QColorDialog::ShowAlphaChannel);
        if (c.isValid()) {
            m_pad = c;
            updateState();
            save();
        }
    });
    return host;
}

void ResizerPage::applyPreset(int index)
{
    const QString id = m_preset->itemData(index).toString();
    for (const resize::Preset &p : resize::presets()) {
        if (p.id != id)
            continue;
        const bool wasLoading = m_loading;
        m_loading = true; // évite de repasser le préréglage à « Personnalisé »
        m_width->setValue(p.size.width());
        m_height->setValue(p.size.height());
        m_loading = wasLoading;
        // Les formats « web » limitent le plus grand côté ; les autres visent un cadre exact.
        if (id.startsWith(QLatin1String("web")) || id == QLatin1String("mail") || id == QLatin1String("thumb")) {
            m_mode->setCurrentIndex(int(resize::Mode::LongEdge));
        } else {
            m_mode->setCurrentIndex(int(resize::Mode::Exact));
            if (m_fit->currentIndex() == int(resize::Fit::Contain) || m_fit->currentIndex() == int(resize::Fit::Stretch))
                m_fit->setCurrentIndex(int(resize::Fit::Cover));
        }
        m_preset->setCurrentIndex(index);
        updateState();
        save();
        return;
    }
}

resize::Spec ResizerPage::spec() const
{
    resize::Spec s;
    s.mode = resize::Mode(m_mode->currentIndex());
    s.percent = m_percent->value();
    s.size = QSize(m_width->value(), m_height->value());
    s.fit = resize::Fit(m_fit->currentIndex());
    s.padColor = m_pad;
    s.noUpscale = m_noUpscale->isChecked();
    s.quality = resize::Quality(m_quality->currentIndex());
    return s;
}

QString ResizerPage::outputFormat() const
{
    return m_format->currentData().toString();
}

void ResizerPage::save()
{
    if (m_loading)
        return;
    QSettings st;
    st.setValue("resizer/spec", QJsonDocument(spec().toJson()).toJson(QJsonDocument::Compact));
    st.setValue("resizer/format", outputFormat());
    st.setValue("resizer/quality", m_jpegQuality->value());
    st.setValue("resizer/pattern", m_pattern->text());
}

void ResizerPage::updateState()
{
    const auto mode = resize::Mode(m_mode->currentIndex());
    const bool exact = mode == resize::Mode::Exact;
    m_percent->setVisible(mode == resize::Mode::Percent);
    m_percentLabel->setVisible(mode == resize::Mode::Percent);
    const bool showW = exact || mode == resize::Mode::Width || mode == resize::Mode::LongEdge;
    m_width->setVisible(showW);
    m_widthLabel->setVisible(showW);
    m_widthLabel->setText(mode == resize::Mode::LongEdge ? tr("Côté max.") : tr("Largeur"));
    m_height->setVisible(exact || mode == resize::Mode::Height);
    m_heightLabel->setVisible(exact || mode == resize::Mode::Height);
    m_fit->setVisible(exact);
    m_fitLabel->setVisible(exact);
    const bool pad = exact && m_fit->currentIndex() == int(resize::Fit::Pad);
    m_padColor->setVisible(pad);
    m_padLabel->setVisible(pad);
    QPixmap swatch(28, 14);
    swatch.fill(Qt::transparent);
    {
        QPainter p(&swatch);
        p.fillRect(swatch.rect(), Qt::white);
        p.fillRect(QRect(0, 0, 14, 7), Qt::lightGray);
        p.fillRect(QRect(14, 7, 14, 7), Qt::lightGray);
        p.fillRect(swatch.rect(), m_pad);
    }
    m_padColor->setIcon(QIcon(swatch));
    m_padColor->setText(m_pad.alpha() == 0 ? tr("Transparent") : m_pad.name().toUpper());

    const QString fmt = outputFormat();
    const bool lossy = fmt.isEmpty() || fmt == QLatin1String("jpg") || fmt == QLatin1String("webp");
    m_jpegQuality->setVisible(lossy);
    m_jpegQualityLabel->setVisible(lossy);
    m_jpegQualityLabel->setText(tr("Qualité %1").arg(m_jpegQuality->value()));
    const QString example = resize::outputName(m_pattern->text(), tr("photo"), QSize(1920, 1080), m_percent->value());
    m_patternHint->setText(tr("Exemple : %1.%2 — {nom}, {l}, {h}, {pct} sont remplacés.")
                               .arg(example, fmt.isEmpty() ? QStringLiteral("jpg") : imageio::extensionFor(fmt)));
    requestPreview();
}

ImageBatchPage::Job ResizerPage::makeJob() const
{
    const resize::Spec s = spec();
    const QString format = outputFormat();
    const int quality = m_jpegQuality->value();
    const QString pattern = m_pattern->text();
    return [s, format, quality, pattern](const QString &input, const QString &outDir, QString *error) -> QStringList {
        const QImage img = imageio::read(input, error);
        if (img.isNull())
            return {};
        const QImage out = resize::apply(img, s);
        if (out.isNull()) {
            *error = QObject::tr("dimensions invalides");
            return {};
        }
        const QString fmt = format.isEmpty() ? sourceFormat(input) : format;
        const QString name = resize::outputName(pattern, QFileInfo(input).completeBaseName(), out.size(), s.percent);
        const QString path = imageio::uniquePath(outDir, name, imageio::extensionFor(fmt));
        // Bandes transparentes en JPEG : on aplatit sur blanc.
        if (!imageio::write(out, path, fmt, quality, Qt::white, error))
            return {};
        return {path};
    };
}

QList<PreviewStrip::Item> ResizerPage::buildPreview(const QString &, const QImage &preview,
                                                    const QSize &originalSize) const
{
    const resize::Spec s = spec();
    const resize::Geometry g = resize::compute(originalSize, s);
    if (!g.valid())
        return {{tr("Original"), preview}};
    // Résultat simulé à l'échelle de l'aperçu, en conservant les proportions finales.
    const double f = originalSize.width() > 0 ? double(preview.width()) / originalSize.width() : 1.0;
    resize::Spec ps = s;
    ps.mode = resize::Mode::Exact;
    ps.noUpscale = false;
    ps.quality = resize::Quality::Smooth;
    QImage result;
    if (s.mode == resize::Mode::Exact && s.fit != resize::Fit::Contain) {
        ps.size = QSize(qMax(1, int(g.canvas.width() * f)), qMax(1, int(g.canvas.height() * f)));
        if (s.fit == resize::Fit::Cover && g.crop.size() != g.scaled) {
            ps.fit = resize::Fit::Cover;
        }
        result = resize::apply(preview, ps);
    } else {
        result = preview;
    }
    return {{tr("Original — %1 × %2").arg(originalSize.width()).arg(originalSize.height()), preview},
            {tr("Résultat — %1 × %2").arg(g.canvas.width()).arg(g.canvas.height()), result}};
}

QString ResizerPage::previewInfo(const QString &path, const QSize &originalSize) const
{
    const resize::Geometry g = resize::compute(originalSize, spec());
    if (!g.valid())
        return {};
    QString info = tr("%1 × %2 px → %3 × %4 px").arg(originalSize.width()).arg(originalSize.height())
                       .arg(g.canvas.width()).arg(g.canvas.height());
    if (g.scaled.width() > originalSize.width())
        info += tr(" · agrandissement");
    const QString fmt = outputFormat().isEmpty() ? sourceFormat(path) : outputFormat();
    info += QStringLiteral(" · ") + fmt.toUpper();
    return info;
}

} // namespace mt
