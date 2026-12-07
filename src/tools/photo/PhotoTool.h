#pragma once

#include "core/Tool.h"

namespace mt {

class PhotoTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("photo"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("photo/photo-editor"); }
    QColor accentColor() const override { return QColor(0x38, 0xBD, 0xF8); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
