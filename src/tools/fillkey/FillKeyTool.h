#pragma once

#include "core/Tool.h"
#include "tools/fillkey/FillKey.h"
#include "tools/imaging/ImageBatchPage.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QRadioButton;
class QSlider;

namespace mt {

class FillKeyTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("fillkey"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("imaging/fillkey"); }
    QColor accentColor() const override { return QColor(0xF5, 0x9E, 0x0B); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

// Sépare une image transparente en Fill + Key pour la régie (ou l'inverse).
class FillKeyPage : public ImageBatchPage
{
    Q_OBJECT
public:
    explicit FillKeyPage(QWidget *parent = nullptr);
    fillkey::Settings settings() const;
    bool combineMode() const;

protected:
    Job makeJob() const override;
    QList<PreviewStrip::Item> buildPreview(const QString &path, const QImage &preview,
                                           const QSize &originalSize) const override;
    QString previewInfo(const QString &path, const QSize &originalSize) const override;
    QStringList acceptFiles(const QStringList &paths) const override;
    QString emptyHint() const override;

private:
    QWidget *buildSettings();
    void updateState();
    void save();

    QButtonGroup *m_direction;
    QComboBox *m_fillMode;
    QLabel *m_fillModeHint;
    QCheckBox *m_fillIsPremultiplied;
    QCheckBox *m_invert;
    QSlider *m_low;
    QSlider *m_high;
    QLabel *m_levels;
    QComboBox *m_raster;
    QCheckBox *m_sideBySide;
    QComboBox *m_format;
    QLabel *m_formatHint;
    QWidget *m_splitOptions;
    QWidget *m_combineOptions;
    QLabel *m_alphaWarning;
};

} // namespace mt
