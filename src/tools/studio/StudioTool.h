#pragma once

#include "core/Tool.h"

namespace mt {

// Studio de diffusion : scènes et sources, mode studio (aperçu / programme), mixeur audio,
// enregistrement et diffusion en direct (RTMP / RTMPS / SRT).
class StudioTool : public Tool
{
public:
    StudioTool();
    QString id() const override { return QStringLiteral("studio"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("studio-radio"); }
    QColor accentColor() const override { return QColor(0xF8, 0x71, 0x71); }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
