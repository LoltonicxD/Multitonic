#pragma once

#include "tools/editor/EditProject.h"

#include <QComboBox>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QTimer>
#include <QWidget>

namespace mt::editor {

// Grille de vignettes regroupées par catégorie (façon CapCut). La vignette survolée s'anime.
class TileGallery : public QWidget
{
    Q_OBJECT
public:
    struct Item
    {
        QString id;
        QString label;
        QString category;
        QString tip;
    };

    explicit TileGallery(const QSize &tile, QWidget *parent = nullptr);
    void setItems(const QVector<Item> &items);
    void setSelected(const QStringList &ids);
    QStringList selected() const { return m_selected; }
    // Nombre de vignettes visibles (pour les tests).
    int count() const { return int(m_items.size()); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {m_tile.width() * 2 + 20, 120}; }

signals:
    void picked(const QString &id);

protected:
    // phase : temps écoulé depuis le début du survol (s), ou −1 pour la vignette fixe.
    virtual QImage renderTile(const Item &item, double phase) = 0;
    virtual bool animates(const Item &) const { return true; }
    void invalidate();

    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    bool event(QEvent *e) override;

    QSize tileSize() const { return m_tile; }

private:
    struct Cell
    {
        int item;
        QRect rect; // vignette + libellé
    };
    struct Header
    {
        QString text;
        QRect rect;
    };
    int relayout(int width);
    int cellAt(const QPoint &pos) const;

    QSize m_tile;
    QVector<Item> m_items;
    QVector<Cell> m_cells;
    QVector<Header> m_headers;
    QHash<QString, QImage> m_cache;
    QStringList m_selected;
    int m_hover = -1;
    QTimer m_anim;
    QElapsedTimer m_clock;
    int m_layoutWidth = -1;
};

// Toutes les transitions, avec aperçu animé au survol.
class TransitionGallery : public TileGallery
{
    Q_OBJECT
public:
    explicit TransitionGallery(QWidget *parent = nullptr);

protected:
    QImage renderTile(const Item &item, double phase) override;
    bool animates(const Item &item) const override { return !item.id.isEmpty(); }

private:
    QImage m_a, m_b;
};

// Tous les effets, appliqués à l'image du clip sélectionné.
class EffectGallery : public TileGallery
{
    Q_OBJECT
public:
    explicit EffectGallery(QWidget *parent = nullptr);
    void setSource(const QImage &image);

protected:
    QImage renderTile(const Item &item, double phase) override;
    bool animates(const Item &item) const override;

private:
    QImage m_source;
};

// Styles de texte prêts à l'emploi.
class TextStyleGallery : public TileGallery
{
    Q_OBJECT
public:
    explicit TextStyleGallery(QWidget *parent = nullptr);
    // L'index dans text::styles() de la vignette « id ».
    static int styleIndex(const QString &id);

protected:
    QImage renderTile(const Item &item, double phase) override;
    bool animates(const Item &) const override { return false; }
};

// Choix de police : polices intégrées (affichées dans leur propre style), puis polices du système.
class FontPicker : public QComboBox
{
    Q_OBJECT
public:
    explicit FontPicker(QWidget *parent = nullptr);
    void setFamily(const QString &family);
    QString family() const;

signals:
    void familyPicked(const QString &family);

private:
    bool m_systemLoaded = false;
    void loadSystemFonts();
};

} // namespace mt::editor
