#pragma once

#include "core/Tool.h"

namespace mt {

// Remplace, sur téléphone, un outil qui a besoin d'un ordinateur (FFmpeg, yt-dlp…).
class DesktopOnlyPage : public ToolPage
{
    Q_OBJECT
public:
    explicit DesktopOnlyPage(const Tool &tool, QWidget *parent = nullptr);

    // Pourquoi l'outil demande un ordinateur, d'après son identifiant.
    static QString reasonFor(const QString &toolId);

signals:
    void backRequested();
};

} // namespace mt
