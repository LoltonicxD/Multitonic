#include "tools/downloader/DownloaderTool.h"

#include "core/Ui.h"
#include "tools/downloader/ImagePanel.h"
#include "tools/downloader/VideoPanel.h"

#include <QSettings>
#include <QTabWidget>

namespace mt {

QString DownloaderTool::name() const
{
    return QObject::tr("Téléchargeur web");
}

QString DownloaderTool::description() const
{
    return QObject::tr("Récupérez une vidéo en MP4 ou son audio en MP3 à partir d'un lien (YouTube et autres), "
                       "ou les images d'une page web.");
}

ToolPage *DownloaderTool::createPage(QWidget *parent)
{
    return new DownloaderPage(parent);
}

DownloaderPage::DownloaderPage(QWidget *parent) : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(14);
    root->addLayout(ui::pageHeader(QStringLiteral("utilities/globe"), QColor(0xF4, 0x72, 0xB6), tr("Téléchargeur web"),
                                   tr("Vidéos en MP4, musique en MP3 et images, à partir d'un simple lien.")));
    auto *tabs = new QTabWidget;
    tabs->setDocumentMode(true);
    m_video = new VideoPanel;
    m_images = new ImagePanel;
    tabs->addTab(m_video, icons::icon(QStringLiteral("film"), theme::textMuted), tr("Vidéo et audio"));
    tabs->addTab(m_images, icons::icon(QStringLiteral("image"), theme::textMuted), tr("Images d'une page"));
    tabs->setCurrentIndex(QSettings().value("downloader/tab", 0).toInt());
    connect(tabs, &QTabWidget::currentChanged, this, [](int i) { QSettings().setValue("downloader/tab", i); });
    root->addWidget(tabs, 1);
}

void DownloaderPage::openFiles(const QStringList &files)
{
    // Des liens peuvent être envoyés par un autre outil.
    QStringList urls;
    for (const QString &f : files)
        if (f.startsWith(QLatin1String("http")))
            urls << f;
    if (!urls.isEmpty())
        m_video->addUrls(urls);
}

} // namespace mt
