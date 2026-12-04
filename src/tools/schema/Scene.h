#pragma once

#include "tools/schema/Document.h"
#include "tools/schema/Painter.h"

#include <QGraphicsScene>
#include <QHash>
#include <QJsonObject>
#include <QPointer>

class QGraphicsPathItem;

namespace mt::schema {

class ElementItem;
class CableItem;
class NoteItem;

enum class Align { Left, HCenter, Right, Top, VCenter, Bottom };

// Scène du schéma : affiche un Document et en est la seule source de modifications
// (déplacements, câblage, copier-coller, alignements, annuler / rétablir).
class Scene : public QGraphicsScene
{
    Q_OBJECT
public:
    explicit Scene(QObject *parent = nullptr);

    const Document &doc() const { return m_doc; }
    Document &doc() { return m_doc; }
    // Remplace le document (vide l'historique).
    void setDocument(const Document &doc);

    const Style &style() const { return m_style; }
    void setStyle(const Style &s);
    void setShowGrid(bool on);
    bool showGrid() const { return m_showGrid; }
    // Pendant un export : pas de grille ni de sélection.
    void setExporting(bool on);

    // --- Édition ------------------------------------------------------------------------
    QString addFromTemplate(const QString &templateId, const QPointF &scenePos);
    QString addNote(NoteKind kind, const QPointF &scenePos, const QString &text = {});
    void deleteSelection();
    void duplicateSelection();
    void copySelection() const;
    void paste(const QPointF *at = nullptr);
    void align(Align a);
    void distribute(Qt::Orientation o);
    void rotateSelection(double degrees);
    void nudgeSelection(const QPointF &delta);
    void autoNumber();
    void autoAddress();

    // Enregistre l'état courant dans l'historique et prévient l'interface.
    void commit();
    bool canUndo() const { return m_index > 0; }
    bool canRedo() const { return m_index + 1 < m_history.size(); }
    void undo();
    void redo();
    bool isModified() const { return m_modified; }
    void setModified(bool m);

    // Éléments sélectionnés.
    QStringList selectedElements() const;
    QStringList selectedCables() const;
    QStringList selectedNotes() const;
    void selectUids(const QStringList &uids);

    // Met à jour l'affichage après une modification du document faite de l'extérieur.
    void refreshElement(const QString &uid);
    void refreshCable(const QString &uid);
    void refreshNote(const QString &uid);
    void refreshAll();

    // Zone occupée par le dessin (pour « ajuster » et les exports).
    QRectF contentRect() const;

    // --- Câblage (appelé par les appareils) ---------------------------------------------
    void beginConnect(const QString &el, const QString &port, const QPointF &scenePos);
    void updateConnect(const QPointF &scenePos);
    void endConnect(const QPointF &scenePos);
    bool connecting() const { return !m_connectEl.isEmpty(); }
    bool isCandidate(const QString &el, const QString &port) const;
    // Port sous un point de la scène.
    bool portAt(const QPointF &scenePos, QString *el, QString *port) const;

    // --- Traits de couleur (câbles simples, sans ports) ---------------------------------
    // Outil « tracer un câble » : un glisser sur le schéma pose un trait (d'un appareil à un autre
    // ou vers un point libre). Les appareils ne se déplacent pas tant qu'il est actif.
    void setLineTool(bool on);
    bool lineTool() const { return m_lineTool; }
    void setLineColor(const QColor &c) { m_lineColor = c; }
    QColor lineColor() const { return m_lineColor; }
    void setLineWidth(double w) { m_lineWidth = w; }
    double lineWidth() const { return m_lineWidth; }
    void beginLine(const QString &el, const QPointF &scenePos);
    void updateLine(const QPointF &scenePos);
    void endLine(const QPointF &scenePos);
    bool drawingLine() const { return m_lining; }
    QString lineTarget() const { return m_lineTarget; }
    // Appareil, projecteur ou structure sous un point (vide si aucun).
    QString elementAt(const QPointF &scenePos) const;
    // Passe le schéma en vue détaillée (ports) ou en photos.
    void setDetailedView(bool on);

    // Appelés par les éléments.
    void elementMoved(const QString &uid);
    void noteMoved(const QString &uid);
    void itemReleased(bool moved);

    // Couleurs proposées pour les traits.
    static QVector<QColor> linePalette();

    static constexpr const char *kMime = "application/x-multitonic-schema";
    static constexpr const char *kTemplateMime = "application/x-multitonic-schema-template";

signals:
    void documentChanged();
    void historyChanged();
    void message(const QString &text);
    void editRequested(const QString &uid);
    void lineToolChanged(bool on);

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;

private:
    void rebuild();
    void updateCablesOf(const QString &elementUid);
    QJsonObject selectionJson() const;
    void insertJson(const QJsonObject &o, const QPointF &offset);
    void restore(const QJsonObject &o);

    Document m_doc;
    Style m_style;
    bool m_showGrid = true;
    bool m_exporting = false;
    bool m_modified = false;
    QVector<QJsonObject> m_history;
    int m_index = -1;

    QHash<QString, ElementItem *> m_elements;
    QHash<QString, CableItem *> m_cables;
    QHash<QString, NoteItem *> m_notes;

    // Câble en cours de tirage.
    QString m_connectEl, m_connectPort;
    QGraphicsPathItem *m_ghost = nullptr;
    QSet<QString> m_candidates;  // « uid:port »

    // Trait de couleur en cours.
    bool m_lineTool = false;
    bool m_lining = false;
    QColor m_lineColor = QColor(0x3B, 0x82, 0xF6);
    double m_lineWidth = 3;
    QString m_lineFrom, m_lineTarget;
    QPointF m_lineStart;
};

} // namespace mt::schema
