#pragma once

#include <QObject>
#include <QString>

class QLabel;
class QPushButton;
class QWidget;

namespace mt {

// Bouton « Mise à jour » des applications autonomes (TempTaff, Régie Chauny) : un clic vérifie la
// dernière release GitHub (notes de version comprises), puis propose de télécharger et d'installer
// la nouvelle version (installeur Windows silencieux, ou APK sur Android). L'étiquette d'état
// (« ✓ à jour », « Nouvelle version disponible »…) est à placer à côté du bouton.
class UpdateButton : public QObject
{
    Q_OBJECT
public:
    // appName : nom affiché dans les messages (« TempTaff », « Régie Chauny »).
    UpdateButton(const QString &appName, QWidget *window);

    QPushButton *button() const { return m_button; }
    QLabel *status() const { return m_status; }

    void onClicked();
    void refresh(const QString &error = {}, bool justChecked = false);

private:
    QString m_appName;
    QWidget *m_window;
    QPushButton *m_button;
    QLabel *m_status;
    bool m_installAfterCheck = false;
};

} // namespace mt
