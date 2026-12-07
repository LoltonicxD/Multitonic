#pragma once

#include "core/Tool.h"

namespace mt {

// Plan de feu et régie : synoptiques de régie vidéo (caméras, mélangeurs, EVS, grilles, synchro…)
// et plans de feu (projecteurs, perches, circuits, adresses DMX), câblés, légendés et exportables.
class SchemaTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("schema"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("schema/schema"); }
    QColor accentColor() const override { return QColor(0xF5, 0x9E, 0x0B); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

} // namespace mt
