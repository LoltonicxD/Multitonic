#pragma once

#include "core/Tool.h"

namespace mt {

class LibraryTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("library"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("film"); }
    QColor accentColor() const override { return QColor(0x8B, 0x5C, 0xF6); }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
