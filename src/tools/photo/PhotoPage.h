#pragma once

#include "core/Tool.h"
#include "tools/photo/Document.h"
#include "tools/photo/Editor.h"

#include <QHash>
#include <QPointer>
#include <QVector>

class QAction;
class QLabel;
class QMenu;
class QMenuBar;
class QPushButton;
class QStackedWidget;
class QTabBar;
class QTabWidget;
class QToolButton;

namespace mt::photo {

class CanvasView;
class ColorWell;
class HistoryPanel;
class LayersPanel;
class PropertiesPanel;
class ToolOptionsBar;

// Page de l'éditeur photo : menus, boîte à outils, canevas, onglets de documents et panneaux.
class PhotoPage : public ToolPage
{
    Q_OBJECT
public:
    explicit PhotoPage(QWidget *parent = nullptr);
    ~PhotoPage() override;

    void openFiles(const QStringList &files) override;

    // Ouvre un document dans un nouvel onglet et le rend actif.
    Editor *addDocument(const Document &doc, const QString &path = {}, const QString &title = {});
    Editor *current() const;
    int documentCount() const { return m_editors.size(); }
    Workspace *workspace() const { return m_ws; }
    CanvasView *canvas() const { return m_canvas; }

    // Ferme tous les documents (avec confirmation s'ils sont modifiés). Faux si annulé.
    bool closeAll();

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    Workspace *m_ws;
    QVector<Editor *> m_editors;
    QTabBar *m_tabs;
    QStackedWidget *m_center;
    CanvasView *m_canvas;
    ToolOptionsBar *m_options;
    ColorWell *m_colors;
    LayersPanel *m_layers;
    PropertiesPanel *m_props;
    HistoryPanel *m_history;
    QTabWidget *m_sideTabs;
    QMenuBar *m_menu;
    QLabel *m_subtitle = nullptr;
    QLabel *m_zoomLabel, *m_posLabel, *m_sizeLabel, *m_msgLabel;
    QPushButton *m_undoButton, *m_redoButton, *m_saveButton, *m_exportButton;
    QHash<int, QToolButton *> m_toolButtons;
    QVector<QAction *> m_docActions; // actifs seulement avec un document
    QAction *m_undoAction = nullptr, *m_redoAction = nullptr;
    QAction *m_gridAction = nullptr, *m_pixelGridAction = nullptr;
    QMenu *m_recentMenu = nullptr;

    QWidget *buildToolbox();
    QWidget *buildWelcome();
    void buildMenus();
    QAction *addAct(QMenu *menu, const QString &text, const QKeySequence &key, std::function<void()> fn,
                    bool needsDoc = true);
    void connectEditor(Editor *e);
    void setCurrentIndex(int index);
    void updateUi();
    void updateTitles();
    void showMessage(const QString &text);

    void newDocument();
    void openDialog();
    bool openPath(const QString &path, bool asLayer = false);
    void placeFiles(const QStringList &files);
    bool save(Editor *e, bool saveAs);
    void exportImage(Editor *e);
    bool closeDocument(int index);
    bool confirmClose(Editor *e);
    void addRecent(const QString &path);
    void rebuildRecent();

    void runAdjustment(const QString &key);
    void runFilter(const QString &key);
    void lastFilter();
    void resizeImage(bool canvasMode);
    void openStyle(const QString &id, int effect = -1);
    void cycleTool(const QString &letter);
    void changeBrushSize(int direction);

    QString m_lastFilter;
};

} // namespace mt::photo
