#pragma once

#include "core/Tool.h"

namespace mt {

class ImagePanel;
class VideoPanel;

class DownloaderTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("downloader"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("utilities/globe"); }
    QColor accentColor() const override { return QColor(0xF4, 0x72, 0xB6); }
    ToolPage *createPage(QWidget *parent) override;
};

// Page à deux onglets : vidéos/audio par lien, images d'une page.
class DownloaderPage : public ToolPage
{
    Q_OBJECT
public:
    explicit DownloaderPage(QWidget *parent = nullptr);
    void openFiles(const QStringList &files) override;

private:
    VideoPanel *m_video;
    ImagePanel *m_images;
};

} // namespace mt
