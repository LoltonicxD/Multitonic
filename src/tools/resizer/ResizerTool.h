#pragma once

#include "core/Tool.h"
#include "tools/imaging/ImageBatchPage.h"
#include "tools/resizer/Resize.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;

namespace mt {

class ResizerTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("resizer"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("imaging/resize"); }
    QColor accentColor() const override { return QColor(0x38, 0xBD, 0xF8); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

// Redimensionnement d'images par lots.
class ResizerPage : public ImageBatchPage
{
    Q_OBJECT
public:
    explicit ResizerPage(QWidget *parent = nullptr);
    resize::Spec spec() const;
    QString outputFormat() const; // "" = identique à la source

protected:
    Job makeJob() const override;
    QList<PreviewStrip::Item> buildPreview(const QString &path, const QImage &preview,
                                           const QSize &originalSize) const override;
    QString previewInfo(const QString &path, const QSize &originalSize) const override;

private:
    QWidget *buildSettings();
    void updateState();
    void save();
    void applyPreset(int index);

    QComboBox *m_preset;
    QComboBox *m_mode;
    QDoubleSpinBox *m_percent;
    QSpinBox *m_width;
    QSpinBox *m_height;
    QLabel *m_widthLabel;
    QLabel *m_heightLabel;
    QLabel *m_percentLabel;
    QComboBox *m_fit;
    QLabel *m_fitLabel;
    QPushButton *m_padColor;
    QLabel *m_padLabel;
    QColor m_pad = Qt::black;
    QCheckBox *m_noUpscale;
    QComboBox *m_quality;
    QComboBox *m_format;
    QSlider *m_jpegQuality;
    QLabel *m_jpegQualityLabel;
    QLineEdit *m_pattern;
    QLabel *m_patternHint;
};

} // namespace mt
