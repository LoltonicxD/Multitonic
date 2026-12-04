#pragma once

#include "tools/downloader/ImageScraper.h"

#include <QHash>
#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace mt {

// Onglet « Images » : récupère une image ou toutes les images d'une page web.
class ImagePanel : public QWidget
{
    Q_OBJECT
public:
    explicit ImagePanel(QWidget *parent = nullptr);

private:
    struct Image
    {
        QUrl url;
        QString origin;
        QByteArray data;
        QByteArray mime;
        QSize size;
        bool loaded = false;
        bool failed = false;
        bool decodable = false;
    };

    void analyze();
    void handlePage(QNetworkReply *reply);
    void addCandidates(const QVector<images::Candidate> &list);
    void fetchNext();
    void updateItem(int index);
    void applyFilters();
    void updateSummary();
    void saveSelected();
    QNetworkReply *get(const QUrl &url, const QUrl &referer = {});

    QNetworkAccessManager *m_net;
    QUrl m_pageUrl;
    QVector<Image> m_images;
    QHash<QNetworkReply *, int> m_pending;
    int m_nextFetch = 0;
    int m_generation = 0;

    QLineEdit *m_url;
    QPushButton *m_analyzeButton;
    QLabel *m_status;
    QListWidget *m_grid;
    QWidget *m_emptyHint;
    QSpinBox *m_minSize;
    QComboBox *m_typeFilter;
    QLineEdit *m_outputDir;
    QCheckBox *m_subfolder;
    QComboBox *m_saveFormat;
    QPushButton *m_saveButton;
    QProgressBar *m_progress;
    QLabel *m_summary;
};

} // namespace mt
