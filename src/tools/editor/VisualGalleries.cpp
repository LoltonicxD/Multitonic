#include "tools/editor/VisualGalleries.h"

#include "core/Theme.h"
#include "tools/editor/Effects.h"
#include "tools/editor/Fonts.h"
#include "tools/editor/TextRenderer.h"
#include "tools/editor/Transitions.h"

#include <QFontDatabase>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStandardItemModel>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

constexpr int kGap = 8;
constexpr int kLabelHeight = 18;
constexpr int kHeaderHeight = 22;

} // namespace

// ---------------------------------------------------------------------------
// TileGallery
// ---------------------------------------------------------------------------

TileGallery::TileGallery(const QSize &tile, QWidget *parent) : QWidget(parent), m_tile(tile)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_anim.setInterval(33);
    connect(&m_anim, &QTimer::timeout, this, [this] {
        if (m_hover >= 0)
            update(m_cells.value(m_hover).rect);
    });
}

void TileGallery::setItems(const QVector<Item> &items)
{
    m_items = items;
    m_cache.clear();
    m_hover = -1;
    m_layoutWidth = -1;
    const int h = relayout(width() > 0 ? width() : sizeHint().width());
    setFixedHeight(h);
    update();
}

void TileGallery::setSelected(const QStringList &ids)
{
    if (ids == m_selected)
        return;
    m_selected = ids;
    update();
}

void TileGallery::invalidate()
{
    m_cache.clear();
    update();
}

QSize TileGallery::sizeHint() const
{
    return {m_tile.width() * 3 + 2 * kGap, height() > 0 ? height() : 200};
}

int TileGallery::relayout(int width)
{
    m_cells.clear();
    m_headers.clear();
    width = std::max(width, m_tile.width());
    const int cols = std::max(1, (width + kGap) / (m_tile.width() + kGap));
    const int cellW = (width - (cols - 1) * kGap) / cols;
    const int tileH = int(std::lround(cellW * double(m_tile.height()) / m_tile.width()));
    const int cellH = tileH + kLabelHeight;
    int y = 0, col = 0;
    QString category = QStringLiteral("\x01");
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &it = m_items.at(i);
        if (it.category != category) {
            category = it.category;
            if (col != 0) {
                y += cellH + kGap;
                col = 0;
            }
            if (!category.isEmpty()) {
                m_headers.append({category.toUpper(), QRect(0, y, width, kHeaderHeight)});
                y += kHeaderHeight;
            }
        }
        m_cells.append({i, QRect(col * (cellW + kGap), y, cellW, cellH)});
        if (++col == cols) {
            col = 0;
            y += cellH + kGap;
        }
    }
    if (col != 0)
        y += cellH + kGap;
    m_layoutWidth = width;
    return std::max(y, 10);
}

void TileGallery::resizeEvent(QResizeEvent *)
{
    if (width() == m_layoutWidth)
        return;
    const int h = relayout(width());
    if (h != height())
        setFixedHeight(h);
}

int TileGallery::cellAt(const QPoint &pos) const
{
    for (int i = 0; i < m_cells.size(); ++i)
        if (m_cells.at(i).rect.contains(pos))
            return i;
    return -1;
}

void TileGallery::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QFont small = font();
    small.setPointSizeF(std::max(7.0, small.pointSizeF() * 0.85));
    QFont header = small;
    header.setBold(true);
    header.setLetterSpacing(QFont::PercentageSpacing, 108);

    for (const Header &h : m_headers) {
        if (!h.rect.intersects(e->rect()))
            continue;
        p.setFont(header);
        p.setPen(theme::textMuted);
        p.drawText(h.rect.adjusted(0, 4, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, h.text);
    }
    p.setFont(small);
    for (int i = 0; i < m_cells.size(); ++i) {
        const Cell &c = m_cells.at(i);
        if (!c.rect.intersects(e->rect()))
            continue;
        const Item &it = m_items.at(c.item);
        const QRect tile(c.rect.left(), c.rect.top(), c.rect.width(), c.rect.height() - kLabelHeight);
        const bool hover = i == m_hover;
        const bool selected = m_selected.contains(it.id);
        QImage img;
        if (hover && animates(it)) {
            img = renderTile(it, m_clock.elapsed() / 1000.0);
        } else {
            img = m_cache.value(it.id);
            if (img.isNull()) {
                img = renderTile(it, -1);
                m_cache.insert(it.id, img);
            }
        }
        QPainterPath clip;
        clip.addRoundedRect(QRectF(tile), 7, 7);
        p.save();
        p.setClipPath(clip);
        p.fillRect(tile, theme::surfaceRaised);
        if (!img.isNull())
            p.drawImage(tile, img);
        p.restore();
        if (selected || hover) {
            p.setPen(QPen(selected ? theme::accent : theme::textMuted, selected ? 2.5 : 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(tile).adjusted(1, 1, -1, -1), 7, 7);
        }
        if (selected) {
            const QRectF badge(tile.right() - 19, tile.top() + 4, 15, 15);
            p.setPen(Qt::NoPen);
            p.setBrush(theme::accent);
            p.drawEllipse(badge);
            p.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath check;
            check.moveTo(badge.left() + 4, badge.center().y());
            check.lineTo(badge.left() + 6.5, badge.bottom() - 4.5);
            check.lineTo(badge.right() - 3.5, badge.top() + 4.5);
            p.drawPath(check);
        }
        p.setPen(selected ? theme::text : theme::textMuted);
        const QRect label(c.rect.left(), tile.bottom() + 2, c.rect.width(), kLabelHeight - 2);
        p.drawText(label, Qt::AlignHCenter | Qt::AlignTop,
                   QFontMetrics(small).elidedText(it.label, Qt::ElideRight, label.width()));
    }
}

void TileGallery::mouseMoveEvent(QMouseEvent *e)
{
    const int c = cellAt(e->position().toPoint());
    if (c == m_hover)
        return;
    if (m_hover >= 0)
        update(m_cells.value(m_hover).rect);
    m_hover = c;
    setCursor(c >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (c >= 0) {
        m_clock.start();
        m_anim.start();
        update(m_cells.value(c).rect);
    } else {
        m_anim.stop();
    }
}

void TileGallery::leaveEvent(QEvent *)
{
    if (m_hover >= 0)
        update(m_cells.value(m_hover).rect);
    m_hover = -1;
    m_anim.stop();
}

void TileGallery::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const int c = cellAt(e->position().toPoint());
    if (c >= 0)
        emit picked(m_items.at(m_cells.at(c).item).id);
}

bool TileGallery::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *he = static_cast<QHelpEvent *>(e);
        const int c = cellAt(he->pos());
        if (c >= 0) {
            const Item &it = m_items.at(m_cells.at(c).item);
            QToolTip::showText(he->globalPos(), it.tip.isEmpty() ? it.label : it.label + QStringLiteral("\n") + it.tip,
                               this, m_cells.at(c).rect);
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    return QWidget::event(e);
}

// ---------------------------------------------------------------------------
// TransitionGallery
// ---------------------------------------------------------------------------

TransitionGallery::TransitionGallery(QWidget *parent) : TileGallery(QSize(96, 54), parent)
{
    m_a = transitions::sampleFrame(0, tileSize());
    m_b = transitions::sampleFrame(1, tileSize());
    QVector<Item> items;
    for (const TransitionKind &k : transitionKinds())
        items.append({k.id, k.label, k.category, {}});
    setItems(items);
}

QImage TransitionGallery::renderTile(const Item &item, double phase)
{
    if (item.id.isEmpty()) {
        // « Aucune » : les deux images côte à côte, séparées par une coupe.
        QImage img = m_a.copy();
        QPainter p(&img);
        p.drawImage(QRect(img.width() / 2, 0, img.width() - img.width() / 2, img.height()), m_b,
                    QRect(img.width() / 2, 0, img.width() - img.width() / 2, img.height()));
        p.setPen(QPen(Qt::white, 2));
        p.drawLine(img.width() / 2, 0, img.width() / 2, img.height());
        return img;
    }
    double x = 0.5;
    if (phase >= 0) {
        const double cycle = std::fmod(phase, 1.8);
        x = std::clamp((cycle - 0.3) / 1.1, 0.0, 1.0);
    }
    return transitions::render(m_a, m_b, x, item.id);
}

// ---------------------------------------------------------------------------
// EffectGallery
// ---------------------------------------------------------------------------

EffectGallery::EffectGallery(QWidget *parent) : TileGallery(QSize(96, 54), parent)
{
    m_source = transitions::sampleFrame(0, tileSize());
    QVector<Item> items;
    for (const EffectKind &k : effectKinds())
        items.append({k.id, k.label, k.category, k.description});
    setItems(items);
}

void EffectGallery::setSource(const QImage &image)
{
    QImage src = image.isNull() ? transitions::sampleFrame(0, tileSize())
                                : image.scaled(tileSize(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (src.size() != tileSize())
        src = src.copy((src.width() - tileSize().width()) / 2, (src.height() - tileSize().height()) / 2,
                       tileSize().width(), tileSize().height());
    m_source = src.convertToFormat(QImage::Format_RGBX8888);
    invalidate();
}

bool EffectGallery::animates(const Item &item) const
{
    const EffectKind *k = effectKind(item.id);
    return k && k->animated;
}

QImage EffectGallery::renderTile(const Item &item, double phase)
{
    QImage img = m_source.copy();
    const EffectKind *k = effectKind(item.id);
    if (!k)
        return img;
    effects::Context ctx;
    ctx.frame = img.size();
    ctx.clipLength = 3;
    ClipEffect e{item.id, k->defaultAmount};
    double t = phase >= 0 ? std::fmod(phase, ctx.clipLength) : (item.id == QLatin1String("fadeout") ? 2.6 : 0.6);
    if (item.id == QLatin1String("flash") && phase < 0)
        t = 0.25; // au sommet de l'éclair
    effects::applyOne(img, e, t, ctx);
    if (k->exportOnly) {
        QPainter p(&img);
        p.fillRect(QRect(0, img.height() - 14, img.width(), 14), QColor(0, 0, 0, 150));
        QFont f;
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRect(0, img.height() - 14, img.width(), 14), Qt::AlignCenter, QObject::tr("à l'export"));
    }
    return img;
}

// ---------------------------------------------------------------------------
// TextStyleGallery
// ---------------------------------------------------------------------------

TextStyleGallery::TextStyleGallery(QWidget *parent) : TileGallery(QSize(96, 54), parent)
{
    QVector<Item> items;
    const auto &list = text::styles();
    for (int i = 0; i < list.size(); ++i)
        items.append({QString::number(i), list.at(i).name, QString(), list.at(i).look.font});
    setItems(items);
}

int TextStyleGallery::styleIndex(const QString &id)
{
    bool ok = false;
    const int i = id.toInt(&ok);
    return ok && i >= 0 && i < text::styles().size() ? i : -1;
}

QImage TextStyleGallery::renderTile(const Item &item, double)
{
    const QSize size = tileSize() * 2; // rendu net sur les écrans haute densité
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&img);
    QLinearGradient bg(0, 0, size.width(), size.height());
    bg.setColorAt(0, QColor(58, 64, 84));
    bg.setColorAt(1, QColor(30, 33, 44));
    p.fillRect(img.rect(), bg);
    const int i = styleIndex(item.id);
    if (i >= 0) {
        TextClip t = text::styles().at(i).look;
        t.text = QStringLiteral("Abc");
        t.size = 40;
        t.position = QPointF(0.5, 0.5);
        t.animationIn = t.animationOut = TextAnimation::None;
        t.loop = TextLoop::None;
        text::paint(p, t, size, 1);
    }
    p.end();
    return img;
}

// ---------------------------------------------------------------------------
// FontPicker
// ---------------------------------------------------------------------------

FontPicker::FontPicker(QWidget *parent) : QComboBox(parent)
{
    setMaxVisibleItems(18);
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(12);
    addItem(tr("Police par défaut"), QString());
    insertSeparator(count());
    QString category;
    auto *model = qobject_cast<QStandardItemModel *>(this->model());
    for (const fonts::FontChoice &f : fonts::bundled()) {
        if (f.category != category) {
            category = f.category;
            addItem(category.toUpper(), QStringLiteral("\x01"));
            if (model) {
                QStandardItem *it = model->item(count() - 1);
                it->setFlags(it->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsEnabled));
                QFont hf = font();
                hf.setBold(true);
                hf.setPointSizeF(hf.pointSizeF() * 0.8);
                it->setFont(hf);
            }
        }
        addItem(f.family, f.family);
        QFont ff(f.family);
        ff.setPixelSize(17);
        setItemData(count() - 1, ff, Qt::FontRole);
    }
    loadSystemFonts();
    connect(this, &QComboBox::currentIndexChanged, this, [this] { emit familyPicked(family()); });
}

void FontPicker::loadSystemFonts()
{
    if (m_systemLoaded)
        return;
    m_systemLoaded = true;
    insertSeparator(count());
    addItem(tr("POLICES DU SYSTÈME"), QStringLiteral("\x01"));
    if (auto *model = qobject_cast<QStandardItemModel *>(this->model())) {
        QStandardItem *it = model->item(count() - 1);
        it->setFlags(it->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsEnabled));
    }
    for (const QString &f : QFontDatabase::families()) {
        if (fonts::isBundled(f) || QFontDatabase::isPrivateFamily(f))
            continue;
        addItem(f, f);
    }
}

void FontPicker::setFamily(const QString &family)
{
    int i = findData(family);
    if (i < 0 && !family.isEmpty()) {
        addItem(family, family);
        i = count() - 1;
    }
    setCurrentIndex(std::max(0, i));
}

QString FontPicker::family() const
{
    const QString f = currentData().toString();
    return f == QStringLiteral("\x01") ? QString() : f;
}

} // namespace mt::editor
