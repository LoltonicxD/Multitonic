#pragma once

#include "core/Tool.h"

namespace mt {

class AudioTool : public Tool
{
public:
    AudioTool(); // charge les icônes de l'outil (audio.qrc)
    QString id() const override { return QStringLiteral("audio"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("audio-wave"); }
    QColor accentColor() const override { return QColor(0x2D, 0xD4, 0xBF); }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
