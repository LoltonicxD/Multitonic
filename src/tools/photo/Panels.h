#pragma once

#include <QPointer>
#include <QTreeWidget>
#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace mt::photo {

class Editor;
class SliderField;
struct Layer;

// Arbre des calques (affichage de haut en bas, glisser-déposer, vignettes).
class LayerTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit LayerTree(QWidget *parent = nullptr);
    void setEditor(Editor *e) { m_editor = e; }
    Editor *editor() const { return m_editor; }

signals:
    void styleRequested(const QString &id);
    void propertiesRequested();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;

private:
    QPointer<Editor> m_editor;
    QMenu *buildMenu(const QString &id);
};

// Panneau « Calques » : mode de fusion, opacité, verrous, arbre et actions.
class LayersPanel : public QWidget
{
    Q_OBJECT
public:
    explicit LayersPanel(QWidget *parent = nullptr);
    void setEditor(Editor *editor);
    LayerTree *tree() const { return m_tree; }

signals:
    void styleRequested(const QString &id);
    void propertiesRequested();

private:
    QPointer<Editor> m_editor;
    QComboBox *m_blend;
    SliderField *m_opacity;
    SliderField *m_fill;
    QToolButton *m_lockAlpha, *m_lockPos, *m_lockAll;
    LayerTree *m_tree;
    bool m_block = false;
    void rebuild();
    void syncControls();
    void addItems(const QVector<Layer> &list, QTreeWidgetItem *parent);
};

// Panneau « Propriétés » : réglages du calque actif (texte, forme, remplissage, réglage…).
class PropertiesPanel : public QWidget
{
    Q_OBJECT
public:
    explicit PropertiesPanel(QWidget *parent = nullptr);
    void setEditor(Editor *editor);
    void focusText();

signals:
    void styleRequested(const QString &id);

private:
    QPointer<Editor> m_editor;
    QScrollArea *m_scroll;
    QString m_layerId;
    int m_selfEdit = 0;
    QPointer<QWidget> m_textEdit;
    void rebuild();
    QWidget *buildText(const Layer &l);
    QWidget *buildShape(const Layer &l);
    QWidget *buildFill(const Layer &l);
    QWidget *buildAdjustment(const Layer &l);
    QWidget *buildPixel(const Layer &l);
    void addCommon(QVBoxLayout *v, const Layer &l);
};

// Panneau « Historique ».
class HistoryPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HistoryPanel(QWidget *parent = nullptr);
    void setEditor(Editor *editor);

private:
    QPointer<Editor> m_editor;
    QListWidget *m_list;
    bool m_block = false;
    void rebuild();
};

} // namespace mt::photo
