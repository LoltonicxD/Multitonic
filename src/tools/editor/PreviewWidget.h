#pragma once

#include "tools/editor/EditProject.h"

#include <QImage>
#include <QWidget>

namespace mt::editor {

// Zone d'aperçu : affiche l'image composée, et permet de sélectionner et
// déplacer les textes directement dans l'image.
class PreviewWidget : public QWidget
{
    Q_OBJECT
public:
    explicit PreviewWidget(QWidget *parent = nullptr);

    void setFrame(const QImage &frame);
    void setProject(const EditProject *project, const QSize &frameSize);
    void setPosition(double t);
    void setSelectedText(const QString &id);
    void setMessage(const QString &message);
    // Indication « Original » pendant la comparaison avant / après.
    void setBadge(const QString &badge);

    QSize sizeHint() const override { return {640, 360}; }
    QSize minimumSizeHint() const override { return {240, 140}; }

signals:
    void textClicked(const QString &id);
    void textMoved(const QString &id, const QPointF &position);
    void textEditRequested(const QString &id);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    QRectF imageRect() const;
    QRectF textBox(const TextClip &t) const; // en coordonnées du widget
    QString textAt(const QPointF &pos) const;

    QImage m_frame;
    const EditProject *m_project = nullptr;
    QSize m_frameSize{640, 360};
    double m_position = 0;
    QString m_selected;
    QString m_message;
    QString m_badge;
    QString m_dragId;
    QPointF m_dragOffset;
    bool m_guideX = false, m_guideY = false;
};

} // namespace mt::editor
