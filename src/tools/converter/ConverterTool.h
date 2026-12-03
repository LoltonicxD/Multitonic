#pragma once

#include "core/Tool.h"

namespace mt {

class ConverterTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("converter"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("convert"); }
    QColor accentColor() const override { return QColor(0x22, 0xD3, 0xEE); }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
