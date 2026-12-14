#pragma once

#include <QDialog>
#include <QMainWindow>

class QCheckBox;
class QComboBox;

namespace mt {

class RegiePage;
class UpdateButton;

// Fenêtre de l'application « Régie Chauny » autonome : la page Régie de Multitonic (même base de
// données que le site), une barre du haut avec le bouton « Mise à jour » et les réglages.
class RegieWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit RegieWindow(QWidget *parent = nullptr);

    RegiePage *page() const { return m_page; }
    UpdateButton *update() const { return m_update; }
    void saveWindowState();
    void showSettings();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    RegiePage *m_page;
    UpdateButton *m_update;
};

// Réglages de l'application autonome : mises à jour et apparence.
class RegieSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RegieSettingsDialog(QWidget *parent = nullptr);

private:
    QCheckBox *m_autoCheck;
    QComboBox *m_mode;
};

namespace regieapp {
// Premier lancement : reprend l'apparence et le stock modifié dans Multitonic (même ordinateur).
void importFromMultitonic();
} // namespace regieapp

} // namespace mt
