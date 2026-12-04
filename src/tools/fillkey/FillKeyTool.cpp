#include "tools/fillkey/FillKeyTool.h"

#include "core/AppEvents.h"
#include "core/Ui.h"
#include "tools/imaging/ImageIO.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonDocument>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSlider>

#include <algorithm>

namespace mt {

QString FillKeyTool::name() const
{
    return QObject::tr("Fill et Key");
}

QString FillKeyTool::description() const
{
    return QObject::tr("Transformez une image transparente en deux images Fill (couleurs) et Key (transparence) "
                       "pour la régie vidéo, ou recombinez-les.");
}

ToolPage *FillKeyTool::createPage(QWidget *parent)
{
    return new FillKeyPage(parent);
}

FillKeyPage::FillKeyPage(QWidget *parent)
    : ImageBatchPage(QStringLiteral("fillkey"), QStringLiteral("imaging/fillkey"), QColor(0xF5, 0x9E, 0x0B),
                     tr("Fill et Key"),
                     tr("Préparez vos habillages pour le mélangeur ou le serveur de titrage : chaque image transparente "
                        "donne un Fill (les couleurs) et un Key (la transparence en noir et blanc)."),
                     parent)
{
    QWidget *panel = buildSettings();

    const fillkey::Settings s = fillkey::Settings::fromJson(
        QJsonDocument::fromJson(QSettings().value("fillkey/settings").toByteArray()).object());
    m_direction->button(QSettings().value("fillkey/combine", false).toBool() ? 1 : 0)->setChecked(true);
    m_fillMode->setCurrentIndex(s.fillMode == fillkey::FillMode::Straight ? 1 : 0);
    m_fillIsPremultiplied->setChecked(s.fillIsPremultiplied);
    m_invert->setChecked(s.invertKey);
    m_low->setValue(s.keyLow);
    m_high->setValue(s.keyHigh);
    int raster = 0;
    for (int i = 0; i < m_raster->count(); ++i)
        if (m_raster->itemData(i).toSize() == s.raster)
            raster = i;
    m_raster->setCurrentIndex(raster);
    m_sideBySide->setChecked(s.sideBySide);
    m_format->setCurrentIndex(qMax(0, m_format->findData(s.format)));
    updateState();

    finishSetup(panel, tr("Créer Fill et Key"));
}

QWidget *FillKeyPage::buildSettings()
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

    auto *dirBox = new QGroupBox(tr("SENS"));
    auto *dv = new QVBoxLayout(dirBox);
    m_direction = new QButtonGroup(this);
    auto *split = new QRadioButton(tr("Image transparente → Fill + Key"));
    auto *combine = new QRadioButton(tr("Fill + Key → image transparente"));
    combine->setToolTip(tr("Ajoutez les images « fill » : le key de chacune est retrouvé par son nom "
                           "(titre_fill.png ↔ titre_key.png, logo.png ↔ logo_alpha.png…)."));
    m_direction->addButton(split, 0);
    m_direction->addButton(combine, 1);
    dv->addWidget(split);
    dv->addWidget(combine);
    v->addWidget(dirBox);

    // ----- Image → Fill + Key -----
    m_splitOptions = new QWidget;
    auto *sv = new QVBoxLayout(m_splitOptions);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(4);

    auto *fillBox = new QGroupBox(tr("FILL"));
    auto *ff = makeForm(fillBox);
    m_fillMode = new QComboBox;
    m_fillMode->addItem(tr("Prémultiplié (sur noir)"));
    m_fillMode->addItem(tr("Non prémultiplié (couleurs droites)"));
    m_fillModeHint = ui::label(QString(), "Muted");
    m_fillModeHint->setWordWrap(true);
    ff->addRow(tr("Couleurs"), m_fillMode);
    ff->addRow(m_fillModeHint);
    sv->addWidget(fillBox);

    auto *keyBox = new QGroupBox(tr("KEY"));
    auto *kf = makeForm(keyBox);
    m_low = new QSlider(Qt::Horizontal);
    m_low->setRange(0, 254);
    m_high = new QSlider(Qt::Horizontal);
    m_high->setRange(1, 255);
    m_high->setValue(255);
    m_levels = ui::label(QString(), "Muted");
    m_invert = new QCheckBox(tr("Inverser le key (blanc = transparent)"));
    kf->addRow(tr("Noir sous"), m_low);
    kf->addRow(tr("Blanc dès"), m_high);
    kf->addRow(m_levels);
    kf->addRow(m_invert);
    sv->addWidget(keyBox);

    auto *rasterBox = new QGroupBox(tr("CADRE"));
    auto *rf = makeForm(rasterBox);
    m_raster = new QComboBox;
    for (const fillkey::Raster &r : fillkey::rasters())
        m_raster->addItem(r.label, r.size);
    m_raster->setToolTip(tr("L'image est centrée dans le cadre, réduite si elle dépasse, jamais agrandie."));
    m_sideBySide = new QCheckBox(tr("Créer aussi une image Fill | Key côte à côte"));
    rf->addRow(tr("Taille"), m_raster);
    rf->addRow(m_sideBySide);
    sv->addWidget(rasterBox);

    m_alphaWarning = ui::label(QString(), "Muted");
    m_alphaWarning->setWordWrap(true);
    m_alphaWarning->setStyleSheet(QStringLiteral("color: %1;").arg(theme::warning.name()));
    m_alphaWarning->hide();
    sv->addWidget(m_alphaWarning);
    auto *toRemoveBg = ui::button(tr("Détourer d'abord ces images…"), QStringLiteral("utilities/eraser"));
    toRemoveBg->setToolTip(tr("Pour une photo sans transparence : supprimez le fond dans l'outil Détourage, "
                              "enregistrez en PNG puis revenez ici."));
    sv->addWidget(toRemoveBg);
    v->addWidget(m_splitOptions);

    // ----- Fill + Key → image -----
    m_combineOptions = new QGroupBox(tr("FILL ET KEY FOURNIS"));
    auto *cv = new QVBoxLayout(m_combineOptions);
    m_fillIsPremultiplied = new QCheckBox(tr("Le fill est prémultiplié (fond noir)"));
    m_fillIsPremultiplied->setToolTip(tr("Cochez si les bords du fill sont assombris : les couleurs seront "
                                         "redressées pour éviter un liseré noir."));
    cv->addWidget(m_fillIsPremultiplied);
    auto *pairHint = ui::label(tr("Ajoutez seulement les fichiers fill : le key est cherché dans le même dossier "
                                  "(nom_fill → nom_key, nom → nom_key / nom_alpha / nom_mask)."),
                               "Muted");
    pairHint->setWordWrap(true);
    cv->addWidget(pairHint);
    v->addWidget(m_combineOptions);

    auto *fmtBox = new QGroupBox(tr("FORMAT"));
    auto *mf = makeForm(fmtBox);
    m_format = new QComboBox;
    const QList<QPair<QString, QString>> formats = {
        {QStringLiteral("png"), tr("PNG (sans perte)")},
        {QStringLiteral("tga"), tr("TGA (Targa, serveurs de titrage)")},
        {QStringLiteral("tiff"), tr("TIFF (sans perte)")},
        {QStringLiteral("bmp"), tr("BMP")},
        {QStringLiteral("jpg"), tr("JPEG (avec perte)")},
    };
    for (const auto &f : formats)
        if (imageio::canWrite(f.first))
            m_format->addItem(f.second, f.first);
    m_formatHint = ui::label(QString(), "Muted");
    m_formatHint->setWordWrap(true);
    mf->addRow(tr("Fichiers"), m_format);
    mf->addRow(m_formatHint);
    v->addWidget(fmtBox);

    connect(m_direction, &QButtonGroup::idToggled, this, [this](int, bool on) {
        if (!on)
            return;
        updateState();
        save();
    });
    for (QComboBox *c : {m_fillMode, m_raster, m_format})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            updateState();
            save();
        });
    for (QCheckBox *c : {m_invert, m_sideBySide, m_fillIsPremultiplied})
        connect(c, &QCheckBox::toggled, this, [this] {
            updateState();
            save();
        });
    connect(m_low, &QSlider::valueChanged, this, [this](int v) {
        if (m_high->value() <= v)
            m_high->setValue(v + 1);
        updateState();
        save();
    });
    connect(m_high, &QSlider::valueChanged, this, [this](int v) {
        if (m_low->value() >= v)
            m_low->setValue(v - 1);
        updateState();
        save();
    });
    connect(toRemoveBg, &QPushButton::clicked, this, [this] {
        emit AppEvents::instance()->openToolRequested(QStringLiteral("removebg"), files().mid(0, 1));
    });
    return host;
}

bool FillKeyPage::combineMode() const
{
    return m_direction->checkedId() == 1;
}

fillkey::Settings FillKeyPage::settings() const
{
    fillkey::Settings s;
    s.fillMode = m_fillMode->currentIndex() == 1 ? fillkey::FillMode::Straight : fillkey::FillMode::Premultiplied;
    s.invertKey = m_invert->isChecked();
    s.keyLow = m_low->value();
    s.keyHigh = m_high->value();
    s.raster = m_raster->currentData().toSize();
    s.sideBySide = m_sideBySide->isChecked();
    s.format = m_format->currentData().toString();
    s.fillIsPremultiplied = m_fillIsPremultiplied->isChecked();
    return s;
}

void FillKeyPage::save()
{
    if (m_loading)
        return;
    QSettings st;
    st.setValue("fillkey/settings", QJsonDocument(settings().toJson()).toJson(QJsonDocument::Compact));
    st.setValue("fillkey/combine", combineMode());
}

void FillKeyPage::updateState()
{
    const bool combine = combineMode();
    m_splitOptions->setVisible(!combine);
    m_combineOptions->setVisible(combine);
    m_fillModeHint->setText(m_fillMode->currentIndex() == 0
                                ? tr("Le standard des mélangeurs (ATEM, Ross, Grass Valley…) en mode « prémultiplié » : "
                                     "les bords semi-transparents sont fondus vers le noir.")
                                : tr("À choisir si votre mélangeur attend un key « linéaire » non prémultiplié : "
                                     "les couleurs restent pleines jusqu'au bord."));
    m_levels->setText(m_low->value() == 0 && m_high->value() == 255
                          ? tr("Key fidèle à la transparence d'origine.")
                          : tr("Transparence sous %1 → noir, au-dessus de %2 → blanc.")
                                .arg(m_low->value())
                                .arg(m_high->value()));
    const QString fmt = m_format->currentData().toString();
    if (combine)
        m_formatHint->setText(imageio::formatHasAlpha(fmt)
                                  ? tr("Image unique avec transparence.")
                                  : tr("⚠ Ce format ne garde pas la transparence : choisissez PNG, TGA ou TIFF."));
    else
        m_formatHint->setText(fmt == QLatin1String("jpg")
                                  ? tr("⚠ Le JPEG ajoute des artefacts au key : préférez PNG ou TGA.")
                                  : tr("Deux fichiers par image : nom_fill et nom_key."));
    requestPreview();
}

QStringList FillKeyPage::acceptFiles(const QStringList &paths) const
{
    QStringList out = imageio::collectImages(paths);
    // En mode recombinaison, les keys sont retrouvés automatiquement : on ne liste que les fills.
    if (combineMode())
        out.erase(std::remove_if(out.begin(), out.end(), [](const QString &p) { return fillkey::looksLikeKey(p); }),
                  out.end());
    return out;
}

QString FillKeyPage::emptyHint() const
{
    return tr("Déposez ici vos PNG transparents\n(ou vos fichiers fill pour les recombiner)");
}

ImageBatchPage::Job FillKeyPage::makeJob() const
{
    const fillkey::Settings s = settings();
    const bool combine = combineMode();
    return [s, combine](const QString &input, const QString &outDir, QString *error) -> QStringList {
        const QImage img = imageio::read(input, error);
        if (img.isNull())
            return {};
        QString base = QFileInfo(input).completeBaseName();
        const QString ext = imageio::extensionFor(s.format);
        if (combine) {
            const QString keyPath = fillkey::findKeyFor(input);
            if (keyPath.isEmpty()) {
                *error = QObject::tr("key introuvable à côté du fill");
                return {};
            }
            const QImage key = imageio::read(keyPath, error);
            if (key.isNull())
                return {};
            base.replace(QRegularExpression(QStringLiteral("[ _-]?fill$"), QRegularExpression::CaseInsensitiveOption),
                         QString());
            const QString out = imageio::uniquePath(outDir, base + QStringLiteral("_alpha"), ext);
            if (!imageio::write(fillkey::combine(img, key, s), out, s.format, 95, Qt::black, error))
                return {};
            return {out};
        }
        const fillkey::Pair pair = fillkey::split(img, s);
        QStringList outs;
        const QString fillOut = imageio::uniquePath(outDir, base + QStringLiteral("_fill"), ext);
        if (!imageio::write(pair.fill, fillOut, s.format, 95, Qt::black, error))
            return {};
        outs << fillOut;
        const QString keyOut = imageio::uniquePath(outDir, base + QStringLiteral("_key"), ext);
        if (!imageio::write(pair.key, keyOut, s.format, 95, Qt::black, error))
            return {};
        outs << keyOut;
        if (s.sideBySide) {
            const QString both = imageio::uniquePath(outDir, base + QStringLiteral("_fill-key"), ext);
            if (imageio::write(fillkey::sideBySide(pair), both, s.format, 95, Qt::black, error))
                outs << both;
        }
        return outs;
    };
}

QList<PreviewStrip::Item> FillKeyPage::buildPreview(const QString &path, const QImage &preview,
                                                    const QSize &originalSize) const
{
    fillkey::Settings s = settings();
    if (combineMode()) {
        const QString keyPath = fillkey::findKeyFor(path);
        if (keyPath.isEmpty())
            return {{tr("Fill"), preview}, {tr("Key introuvable"), QImage()}};
        QImage key = imageio::read(keyPath);
        if (!key.isNull())
            key = key.scaled(preview.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return {{tr("Fill"), preview},
                {tr("Key : %1").arg(QFileInfo(keyPath).fileName()), key},
                {tr("Résultat"), fillkey::combine(preview, key, s)}};
    }
    // Le cadre est appliqué à l'échelle de l'aperçu.
    if (s.raster.isValid() && originalSize.isValid() && originalSize.width() > 0) {
        const double f = double(preview.width()) / originalSize.width();
        s.raster = QSize(qMax(1, int(s.raster.width() * f)), qMax(1, int(s.raster.height() * f)));
    }
    const fillkey::Pair pair = fillkey::split(preview, s);
    const bool transparent = fillkey::hasTransparency(preview);
    m_alphaWarning->setVisible(!transparent);
    m_alphaWarning->setText(tr("⚠ Cette image n'a pas de transparence : son key sera entièrement blanc."));
    return {{tr("Source"), preview}, {tr("Fill"), pair.fill}, {tr("Key"), pair.key}};
}

QString FillKeyPage::previewInfo(const QString &path, const QSize &originalSize) const
{
    QString info = ImageBatchPage::previewInfo(path, originalSize);
    const QSize raster = m_raster->currentData().toSize();
    if (!combineMode() && raster.isValid())
        info += tr(" → cadre %1 × %2").arg(raster.width()).arg(raster.height());
    return info;
}

} // namespace mt
