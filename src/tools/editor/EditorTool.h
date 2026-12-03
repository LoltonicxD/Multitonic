#pragma once

#include "core/Tool.h"

namespace mt {

class EditorTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("editor"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("clapperboard"); }
    QColor accentColor() const override { return QColor(0xF4, 0x72, 0xB6); }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
