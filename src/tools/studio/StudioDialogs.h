#pragma once

#include "tools/studio/AudioDsp.h"
#include "tools/studio/Scene.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QPointer>
#include <QVariantMap>

class QLabel;
class QListWidget;
class QTableWidget;
class QTimer;

namespace mt::studio {

// Boutons standard en français et sans icônes (Qt n'est pas traduit dans l'application).
inline void localizeButtons(QDialogButtonBox *box)
{
    const QList<QPair<QDialogButtonBox::StandardButton, QString>> names{
        {QDialogButtonBox::Ok, QObject::tr("OK")},
        {QDialogButtonBox::Cancel, QObject::tr("Annuler")},
        {QDialogButtonBox::Close, QObject::tr("Fermer")},
        {QDialogButtonBox::RestoreDefaults, QObject::tr("Valeurs par défaut")}};
    for (const auto &n : names)
        if (QPushButton *b = box->button(n.first)) {
            b->setText(n.second);
            b->setIcon(QIcon());
        }
}

class CanvasView;
class PropertiesView;
class StudioModel;

// Propriétés d'une source, appliquées en direct (Annuler rétablit les réglages d'origine).
class SourcePropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    SourcePropertiesDialog(StudioModel *model, const QString &sourceId, QWidget *parent = nullptr);

private:
    QPointer<StudioModel> m_model;
    QString m_id;
    QVariantMap m_original;
    PropertiesView *m_view;
    QLabel *m_preview;
    QLabel *m_status;
    QTimer *m_timer;
};

// Filtres audio et vidéo d'une source, avec aperçu du résultat.
class FiltersDialog : public QDialog
{
    Q_OBJECT
public:
    FiltersDialog(StudioModel *model, const QString &sourceId, QWidget *parent = nullptr);

private:
    void reloadLists();
    void select(bool audio, int row);
    void commit();
    void addFilter(bool audio, const QString &type, const QString &label);

    QPointer<StudioModel> m_model;
    QString m_id;
    QList<FilterInstance> m_video;
    QList<FilterInstance> m_audio;
    QListWidget *m_audioList = nullptr;
    QListWidget *m_videoList = nullptr;
    PropertiesView *m_view;
    QLabel *m_title;
    QLabel *m_preview = nullptr;
    QTimer *m_timer;
    bool m_selAudio = false;
    int m_selRow = -1;
};

// « Modifier la transformation » : position, rotation, taille, cadre, rognage.
class TransformDialog : public QDialog
{
    Q_OBJECT
public:
    TransformDialog(StudioModel *model, const QString &sceneId, const QString &itemId, QWidget *parent = nullptr);
};

// Propriétés audio avancées de toutes les sources : volume, mono, balance, décalage, écoute, pistes.
class AdvancedAudioDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AdvancedAudioDialog(StudioModel *model, QWidget *parent = nullptr);

private:
    void rebuild();
    QPointer<StudioModel> m_model;
    QTableWidget *m_table;
};

// Projecteur : le programme (ou l'aperçu) en plein écran sur un écran, ou dans une fenêtre.
class Projector : public QWidget
{
    Q_OBJECT
public:
    explicit Projector(const QString &title, QWidget *parent = nullptr);
    void setImage(const QImage &img);

protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;

private:
    QImage m_image;
};

} // namespace mt::studio
