#pragma once

#include <QDialog>
#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace mt {

class TempTaffPage;

// Fenêtre de l'application TempTaff autonome : la page TempTaff de Multitonic,
// une barre du haut avec le bouton « Mise à jour » et les réglages de l'application.
class TempTaffWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit TempTaffWindow(QWidget *parent = nullptr);

    TempTaffPage *page() const { return m_page; }
    QPushButton *updateButton() const { return m_updateBtn; }
    QLabel *updateStatus() const { return m_updateStatus; }
    void saveWindowState();
    // Ouvre les réglages (base Firebase, mises à jour, apparence).
    void showSettings();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void onUpdateClicked();
    void refreshUpdateState(const QString &error = {}, bool justChecked = false);

    TempTaffPage *m_page;
    QPushButton *m_updateBtn;
    QLabel *m_updateStatus;
    bool m_installAfterCheck = false;
};

// Réglages de l'application autonome (ce que Multitonic range dans ses Paramètres).
class TempTaffSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TempTaffSettingsDialog(QWidget *parent = nullptr);

private:
    QLineEdit *m_project;
    QLineEdit *m_key;
    QLabel *m_fbStatus;
    QCheckBox *m_autoCheck;
    QComboBox *m_mode;
};

namespace temptaffapp {
// Premier lancement : reprend le compte TempTaff, la base Firebase et l'apparence
// déjà réglés dans Multitonic (sur le même ordinateur). Ne fait rien les fois suivantes.
void importFromMultitonic();
} // namespace temptaffapp

} // namespace mt
