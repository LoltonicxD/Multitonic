#pragma once

#include "core/Tool.h"

#include <functional>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSlider;
class QStackedWidget;

namespace mt {

class LibraryFilterModel;
class VideoCardDelegate;
class VideoLibraryModel;

class LibraryPage : public ToolPage
{
    Q_OBJECT
public:
    explicit LibraryPage(QWidget *parent = nullptr);
    void openFiles(const QStringList &files) override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildDetails();
    void importPaths(const QStringList &paths);
    void updateDetails();
    void updateCounts();
    void refreshTagFilter();
    QList<int> selectedSourceRows() const;
    int currentSourceRow() const;
    void playSelected();
    void revealSelected();
    void convertSelected();
    void toggleFavorite();
    void removeSelected();
    void showContextMenu(const QPoint &pos);
    void publishSelected();
    // Fenêtre de publication pour une vidéo du dépôt ; « closed » est appelé à sa fermeture.
    void openPublishDialog(int row, const std::function<void()> &closed = {});
    // Après un import : propose de publier les nouvelles vidéos sur YouTube.
    void offerYouTubePublish(const QStringList &paths);
    void publishNext();
    void relinkMissing();
    void locateSelected();
    void chooseVaultDirectory();
    bool ensureVaultChosen();
    void updateVaultBar();

    VideoLibraryModel *m_model;
    LibraryFilterModel *m_proxy;
    VideoCardDelegate *m_delegate;

    QLabel *m_subtitle;
    QLabel *m_busy;
    QLineEdit *m_search;
    QComboBox *m_scope;
    QComboBox *m_tagFilter;
    QComboBox *m_sort;
    QSlider *m_zoom;
    QCheckBox *m_copyToVault;
    QCheckBox *m_askYouTube;
    QStringList m_publishQueue; // chemins des vidéos à publier l'une après l'autre
    QStackedWidget *m_stack;
    QListView *m_view;
    QLabel *m_vaultLabel;
    QPushButton *m_vaultButton;
    QPushButton *m_youtubeButton;
    QPushButton *m_playButton;

    // Panneau de détails
    QStackedWidget *m_detailsStack;
    QLabel *m_preview;
    QLineEdit *m_title;
    QLineEdit *m_tags;
    QFormLayout *m_infoForm;
    QPushButton *m_favoriteButton;
};

} // namespace mt
