#pragma once

#include <QStyledItemDelegate>

namespace mt {

// Dessine chaque vidéo comme une carte : miniature 16:9, durée, titre, infos techniques.
class VideoCardDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit VideoCardDelegate(QObject *parent = nullptr);

    void setCardWidth(int width);
    int cardWidth() const { return m_width; }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    int m_width = 236;
};

} // namespace mt
