#pragma once

#include "core/Tool.h"
#include "tools/temptaff/Store.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTimeEdit;
class QTimer;

namespace mt {

namespace temptaff {
class BarChart;
class DonutChart;
} // namespace temptaff

class TempTaffTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("temptaff"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("temptaff/clock"); }
    QColor accentColor() const override { return QColor(0x63, 0x66, 0xF1); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

// Suivi d'heures base 35h (reprise du site TempTaff, même base de données).
class TempTaffPage : public ToolPage
{
    Q_OBJECT
public:
    // showHeader = false : pas d'en-tête de page (l'application TempTaff autonome a sa propre barre).
    explicit TempTaffPage(QWidget *parent = nullptr, bool showHeader = true);

    temptaff::Store *store() const { return m_store; }
    // Remplace la configuration Firebase (tests, autre projet). Déconnecte la session.
    void setFirebaseConfig(const temptaff::FirebaseConfig &config);
    QString currentWeek() const { return m_week; }
    void setCurrentWeek(const QString &weekKey);

    // Accès pour les tests.
    QLabel *statCounted() const { return m_statCounted; }
    QLabel *statBalance() const { return m_statBalance; }
    QLabel *globalBalanceLabel() const { return m_globalValue; }
    QTableWidget *shiftTable() const { return m_table; }
    QLabel *loginError() const { return m_loginError; }
    bool showingApp() const;
    void fillLogin(const QString &user, const QString &pin, bool local);
    void submitLogin(bool create);
    void fillShift(const QDate &date, const QString &type, bool nightMult, const QString &start,
                   const QString &end, int breakMins, const QString &category, const QString &role,
                   const QString &show, const QString &patch);
    void submitShift();
    static QString webPageFile(); // copie locale du site (pour l'ouvrir dans le navigateur)

private:
    QWidget *buildLogin();
    QWidget *buildApp();
    QWidget *buildWeekTab();
    QWidget *buildStatsTab();
    QWidget *buildDataTab();
    void makeStore(temptaff::Store::Mode mode);
    void enterApp();
    void logout();
    void refreshAll();
    void renderWeek();
    void renderRadar();
    void renderStats();
    void updateSalary();
    void startEdit(const QString &weekKey, const QString &id);
    void cancelEdit();
    void deleteEntry(const QString &weekKey, const QString &id);
    void exportPdf();
    void exportCsv();
    void exportBackup();
    void importBackup();
    void openWebVersion();
    void saveWebVersion();
    void setBusy(bool busy, const QString &message = {});
    void toast(const QString &message, bool error = false);
    void typeChanged();

    temptaff::Store *m_store = nullptr;
    temptaff::FirebaseConfig m_config;
    QString m_week;
    QString m_editingId;
    temptaff::Period m_period = temptaff::Period::Month;
    bool m_rankByOvertime = false;
    int m_globalBalance = 0;

    QStackedWidget *m_stack;
    // Connexion
    QRadioButton *m_modeCloud;
    QRadioButton *m_modeLocal;
    QLineEdit *m_loginUser;
    QLineEdit *m_loginPin;
    QCheckBox *m_remember;
    QLabel *m_loginError;
    QPushButton *m_loginBtn;
    QPushButton *m_registerBtn;
    // En-tête de session
    QLabel *m_userLabel;
    QLabel *m_modePill;
    QLabel *m_status;
    QTabWidget *m_tabs;
    // Semaine
    QLabel *m_radar;
    QLabel *m_weekLabel;
    QLabel *m_statCounted;
    QLabel *m_statReal;
    QLabel *m_statNight;
    QLabel *m_statBalance;
    QLabel *m_formTitle;
    QDateEdit *m_date;
    QComboBox *m_type;
    QComboBox *m_night;
    QTimeEdit *m_start;
    QTimeEdit *m_end;
    QSpinBox *m_break;
    QComboBox *m_category;
    QComboBox *m_role;
    QLineEdit *m_show;
    QPlainTextEdit *m_patch;
    QLabel *m_preview;
    QPushButton *m_saveBtn;
    QPushButton *m_cancelEditBtn;
    QTableWidget *m_table;
    // Statistiques
    QLabel *m_globalValue;
    QLabel *m_globalPill;
    QDoubleSpinBox *m_rate;
    QLabel *m_salary;
    QButtonGroup *m_periodGroup;
    QLabel *m_periodTotal;
    temptaff::BarChart *m_bars;
    temptaff::DonutChart *m_donut;
    QLabel *m_donutLegend;
    QPushButton *m_rankTotal;
    QPushButton *m_rankOver;
    QTableWidget *m_ranking;
    // Données

    QTimer *m_poll;
};

} // namespace mt
