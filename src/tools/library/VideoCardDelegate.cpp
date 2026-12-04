#include "tools/library/VideoCardDelegate.h"

#include "core/Icons.h"
#include "core/Theme.h"
#include "tools/library/MediaVault.h"
#include "tools/library/VideoLibraryModel.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

namespace mt {

namespace {
constexpr int kMargin = 6;
constexpr int kPad = 10;
constexpr int kTextBlock = 58;
} // namespace

VideoCardDelegate::VideoCardDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

void VideoCardDelegate::setCardWidth(int width)
{
    m_width = width;
}

QSize VideoCardDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    const int thumbH = (m_width - 2 * kPad) * 9 / 16;
    return {m_width + 2 * kMargin, thumbH + kTextBlock + kPad + 2 * kMargin};
}

void VideoCardDelegate::paint(QPainter *p, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    using M = VideoLibraryModel;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);

    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    const QRectF card = QRectF(option.rect).adjusted(kMargin, kMargin, -kMargin, -kMargin);

    // Fond de carte
    QPainterPath cardPath;
    cardPath.addRoundedRect(card, 14, 14);
    p->fillPath(cardPath, hovered || selected ? theme::surfaceRaised : theme::surface);
    if (selected) {
        QLinearGradient g(card.topLeft(), card.bottomRight());
        g.setColorAt(0, theme::accent);
        g.setColorAt(1, theme::accentAlt);
        p->setPen(QPen(QBrush(g), 2));
    } else {
        p->setPen(QPen(theme::border, 1));
    }
    p->drawPath(cardPath);

    // Miniature
    const QRectF thumb(card.left() + kPad, card.top() + kPad, card.width() - 2 * kPad,
                       (card.width() - 2 * kPad) * 9.0 / 16.0);
    QPainterPath thumbPath;
    thumbPath.addRoundedRect(thumb, 10, 10);
    p->save();
    p->setClipPath(thumbPath);
    const QPixmap pm = index.data(M::ThumbnailRole).value<QPixmap>();
    if (!pm.isNull()) {
        p->fillRect(thumb, Qt::black);
        // Remplissage « cover » : on recadre pour remplir le 16:9 sans déformer.
        const QSizeF scaled = QSizeF(pm.size()).scaled(thumb.size(), Qt::KeepAspectRatioByExpanding);
        const QRectF target(thumb.center().x() - scaled.width() / 2,
                            thumb.center().y() - scaled.height() / 2, scaled.width(), scaled.height());
        p->drawPixmap(target, pm, QRectF(pm.rect()));
    } else {
        QLinearGradient g(thumb.topLeft(), thumb.bottomRight());
        g.setColorAt(0, QColor(0x2A, 0x1F, 0x4D));
        g.setColorAt(1, QColor(0x10, 0x34, 0x46));
        p->fillRect(thumb, g);
        const bool missing = index.data(M::MissingRole).toBool();
        const int kind = index.data(M::KindRole).toInt();
        const char *placeholder = kind == int(vault::Kind::Audio) ? "music"
                                : kind == int(vault::Kind::Image) ? "image"
                                                                   : "film";
        const QPixmap icon = icons::pixmap(missing ? "alert" : placeholder,
                                           missing ? theme::warning : QColor(255, 255, 255, 140), 34);
        const QSizeF is = QSizeF(icon.size()) / icon.devicePixelRatio();
        p->drawPixmap(QPointF(thumb.center().x() - is.width() / 2, thumb.center().y() - is.height() / 2), icon);
    }
    if (hovered && index.data(M::KindRole).toInt() != int(vault::Kind::Image)) {
        p->fillRect(thumb, QColor(0, 0, 0, 70));
        const QPointF c = thumb.center();
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(255, 255, 255, 230));
        p->drawEllipse(c, 22, 22);
        QPainterPath tri;
        tri.moveTo(c.x() - 6, c.y() - 10);
        tri.lineTo(c.x() + 11, c.y());
        tri.lineTo(c.x() - 6, c.y() + 10);
        tri.closeSubpath();
        p->fillPath(tri, theme::accent);
    }
    p->restore();

    // Badge durée
    const QString badge = index.data(M::BadgeRole).toString();
    QFont small = option.font;
    small.setPointSizeF(8);
    small.setBold(true);
    if (!badge.isEmpty()) {
        p->setFont(small);
        const QFontMetrics fm(small);
        const QRectF b(thumb.right() - fm.horizontalAdvance(badge) - 16, thumb.bottom() - 24,
                       fm.horizontalAdvance(badge) + 10, 18);
        QPainterPath bp;
        bp.addRoundedRect(b, 6, 6);
        p->fillPath(bp, QColor(0, 0, 0, 180));
        p->setPen(Qt::white);
        p->drawText(b, Qt::AlignCenter, badge);
    }

    // Publiée sur YouTube
    if (!index.data(M::YouTubeRole).toString().isEmpty()) {
        const QRectF s(thumb.right() - 30, thumb.top() + 6, 24, 24);
        QPainterPath sp;
        sp.addRoundedRect(s, 7, 7);
        p->fillPath(sp, QColor(0xE0, 0x24, 0x24, 220));
        const QPixmap yt = icons::pixmap("imaging/youtube", Qt::white, 14);
        p->drawPixmap(QPointF(s.left() + 5, s.top() + 5), yt);
    }

    // Favori
    if (index.data(M::FavoriteRole).toBool()) {
        const QRectF s(thumb.left() + 6, thumb.top() + 6, 24, 24);
        QPainterPath sp;
        sp.addRoundedRect(s, 7, 7);
        p->fillPath(sp, QColor(0, 0, 0, 150));
        const QPixmap star = icons::pixmap("star", theme::warning, 14, true);
        p->drawPixmap(QPointF(s.left() + 5, s.top() + 5), star);
    }

    // Titre et sous-titre
    const QRectF textRect(thumb.left() + 2, thumb.bottom() + 8, thumb.width() - 4, kTextBlock - 12);
    QFont title = option.font;
    title.setPointSizeF(10);
    title.setBold(true);
    p->setFont(title);
    p->setPen(theme::text);
    const QFontMetrics tfm(title);
    p->drawText(QRectF(textRect.left(), textRect.top(), textRect.width(), tfm.height()),
                Qt::AlignLeft | Qt::AlignVCenter,
                tfm.elidedText(index.data(M::TitleRole).toString(), Qt::ElideRight, int(textRect.width())));

    QFont sub = option.font;
    sub.setPointSizeF(8.5);
    p->setFont(sub);
    const bool missing = index.data(M::MissingRole).toBool();
    p->setPen(missing ? theme::warning : theme::textMuted);
    const QFontMetrics sfm(sub);
    QString subtitle = index.data(M::SubtitleRole).toString();
    const QStringList tags = index.data(M::TagsRole).toStringList();
    if (!tags.isEmpty())
        subtitle += QStringLiteral("  ·  #") + tags.join(QStringLiteral(" #"));
    p->drawText(QRectF(textRect.left(), textRect.top() + tfm.height() + 4, textRect.width(), sfm.height()),
                Qt::AlignLeft | Qt::AlignVCenter,
                sfm.elidedText(subtitle, Qt::ElideRight, int(textRect.width())));
    p->restore();
}

} // namespace mt
