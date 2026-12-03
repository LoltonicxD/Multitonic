#pragma once

#include <QPointer>
#include <QWidget>

class QHBoxLayout;

namespace mt::photo {

class Workspace;
class Editor;
class CanvasView;

// Barre d'options de l'outil courant (taille, dureté, tolérance, mode de sélection…).
class ToolOptionsBar : public QWidget
{
    Q_OBJECT
public:
    ToolOptionsBar(Workspace *ws, QWidget *parent = nullptr);
    void setEditor(Editor *editor) { m_editor = editor; }
    void setCanvas(CanvasView *canvas) { m_canvas = canvas; }
    void rebuild();

signals:
    void transformRequested();

private:
    Workspace *m_ws;
    QPointer<Editor> m_editor;
    QPointer<CanvasView> m_canvas;
    QHBoxLayout *m_row;
    QWidget *m_content = nullptr;
};

// Couleurs de premier plan / d'arrière-plan (cliquables), avec inversion et réinitialisation.
class ColorWell : public QWidget
{
    Q_OBJECT
public:
    explicit ColorWell(Workspace *ws, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {56, 60}; }

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;

private:
    Workspace *m_ws;
    QRect fgRect() const { return {4, 4, 30, 30}; }
    QRect bgRect() const { return {20, 20, 30, 30}; }
    QRect swapRect() const { return {36, 2, 16, 14}; }
    QRect resetRect() const { return {2, 40, 16, 16}; }
};

} // namespace mt::photo
