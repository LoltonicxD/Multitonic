#pragma once

#include "tools/schema/Library.h"

#include <QPointer>
#include <QTreeWidget>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace mt::schema {

class Scene;

// Arbre de la bibliothèque : on glisse un modèle sur le canevas (ou double-clic).
class LibraryTree : public QTreeWidget
{
    Q_OBJECT
public:
    using QTreeWidget::QTreeWidget;

protected:
    QMimeData *mimeData(const QList<QTreeWidgetItem *> &items) const override;
    QStringList mimeTypes() const override;
};

class LibraryPanel : public QWidget
{
    Q_OBJECT
public:
    explicit LibraryPanel(QWidget *parent = nullptr);
    void setMode(Mode mode);
    int visibleCount() const;
    void setFilterText(const QString &text);

signals:
    void templateActivated(const QString &id);

private:
    void rebuild();

    Mode m_mode = Mode::Video;
    QLineEdit *m_search;
    QComboBox *m_scope;
    LibraryTree *m_tree;
};

// Panneau des propriétés de la sélection (ou du document quand rien n'est sélectionné).
class Inspector : public QWidget
{
    Q_OBJECT
public:
    explicit Inspector(Scene *scene, QWidget *parent = nullptr);
    void refresh();
    void scheduleRefresh();
    void focusText();

private:
    void buildDocument(QVBoxLayout *l);
    void buildElement(QVBoxLayout *l, const QString &uid);
    void buildCable(QVBoxLayout *l, const QString &uid);
    void buildLine(QVBoxLayout *l, const QString &uid);
    void buildNote(QVBoxLayout *l, const QString &uid);
    void buildMulti(QVBoxLayout *l, int count);

    Scene *m_scene;
    QScrollArea *m_scroll;
    QPointer<QWidget> m_content;
    QPointer<QWidget> m_firstText;
    bool m_pending = false;
};

} // namespace mt::schema
