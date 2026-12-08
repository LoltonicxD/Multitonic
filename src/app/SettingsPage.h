#pragma once

#include <QStringList>
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace mt {

// Paramètres rangés par rubrique : Apparence, Comptes et clés, Programmes, Dossiers,
// Mises à jour, À propos. Toutes les données personnelles (identifiants, clés, chemins)
// se saisissent ici ; les secrets restent chiffrés (DPAPI sous Windows).
class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void refresh();
    // Affiche une rubrique : « appearance », « accounts », « programs », « folders », « updates », « about ».
    void showSection(const QString &id);
    QStringList sectionIds() const { return m_sectionIds; }

private:
    // Ajoute une rubrique et renvoie la colonne où placer ses blocs.
    QVBoxLayout *addSection(const QString &id, const QString &title, const QString &icon, const QString &subtitle);
    void applyFfmpegDirectory(const QString &dir);
    QGroupBox *buildAppearance();
    QGroupBox *buildUpdates();
    QGroupBox *buildFfmpeg();
    QGroupBox *buildYtDlp();
    QGroupBox *buildLibreOffice();
    QGroupBox *buildVault();
    QGroupBox *buildYouTube();
    QGroupBox *buildYouTubeDefaults();
    QGroupBox *buildTempTaff();
    QGroupBox *buildStreaming();
    QGroupBox *buildAbout();
    void appearanceEdited();
    void refreshUpdateState();
    void refreshPrograms();
    void refreshStreaming();

    QListWidget *m_nav = nullptr;
    QComboBox *m_navCombo = nullptr;
    QStackedWidget *m_stack;
    QStringList m_sectionIds;

    QComboBox *m_mode;
    QButtonGroup *m_accents;
    QComboBox *m_textSize;
    QCheckBox *m_compact;
    QCheckBox *m_hover;

    QLabel *m_updateStatus;
    QLabel *m_updateNotes;
    QPushButton *m_checkButton;
    QPushButton *m_installButton;
    QProgressBar *m_downloadBar;
    QCheckBox *m_autoCheck;

    QLabel *m_ffmpegStatus = nullptr;
    QLabel *m_ffmpegVersion = nullptr;
    QLineEdit *m_ffmpegDir = nullptr;
    QLabel *m_ytdlpStatus = nullptr;
    QLineEdit *m_ytdlpPath = nullptr;
    QLabel *m_officeStatus = nullptr;
    QLineEdit *m_officePath = nullptr;
    QLineEdit *m_vaultDir = nullptr;

    QLineEdit *m_fbProject = nullptr;
    QLineEdit *m_fbKey = nullptr;
    QLabel *m_fbStatus = nullptr;

    QLabel *m_streamSummary = nullptr;
};

} // namespace mt
