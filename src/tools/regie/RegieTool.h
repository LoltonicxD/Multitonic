#pragma once

#include "core/Tool.h"
#include "tools/regie/RegieData.h"
#include "tools/regie/ScheduleImport.h"

#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>

#include <memory>

class QComboBox;
namespace mt::regie { class ImportDialog; }
class QLabel;
class QLineEdit;
class QListView;
class QListWidget;
class QPushButton;
class QTabWidget;
class QVBoxLayout;

namespace mt {

// Outil « Régie Chauny » : reprise du site « Régie Technique - Chauny » (tableau de bord,
// stock de gélatines LEE, planning de saison), avec la même base de données que le site.
class RegieTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("regie"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("regie/spot"); }
    QColor accentColor() const override { return QColor(0xE6, 0x7E, 0x22); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

namespace regie {

// Catalogue des gélatines (une ligne par gélatine de la base).
class GelModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role { RefRole = Qt::UserRole + 1, NameRole, ColorRole, InStockRole, ModifiedRole };
    GelModel(const Database *db, Stock *stock, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    void stockChanged();

private:
    const Database *m_db;
    Stock *m_stock;
};

// Recherche (référence ou nom) et filtre « en stock uniquement », comme sur le site.
class GelFilter : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setSearch(const QString &text);
    void setStockOnly(bool on);
    bool stockOnly() const { return m_stockOnly; }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    QString m_search;
    bool m_stockOnly = false;
};

// Carte d'une gélatine : pastille de couleur, référence, nom, état du stock.
class GelDelegate : public QStyledItemDelegate
{
public:
    explicit GelDelegate(bool compact, QObject *parent = nullptr);
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &index) const override;
    QSize cardSize() const;

private:
    bool m_compact;
};

// Calendrier d'un mois avec les événements de la base (pastilles colorées par type).
class SeasonCalendar : public QWidget
{
    Q_OBJECT
public:
    explicit SeasonCalendar(const Database *db, QWidget *parent = nullptr);
    void setMonth(int year, int month);
    int year() const { return m_year; }
    int month() const { return m_month; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    // Date sous un point du widget (invalide hors des jours du mois).
    QDate dateAt(const QPoint &pos) const;

signals:
    void dayClicked(const QDate &date);

protected:
    void paintEvent(QPaintEvent *) override;
    bool event(QEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QRect cellRect(int index) const;
    int firstOffset() const;
    int rows() const;
    int headerHeight() const;

    const Database *m_db;
    int m_year = 2025;
    int m_month = 9;
};

} // namespace regie

class RegiePage : public ToolPage
{
    Q_OBJECT
public:
    // showHeader = false : pas d'en-tête (l'application « Régie Chauny » a sa propre barre).
    explicit RegiePage(QWidget *parent = nullptr, bool showHeader = true);
    ~RegiePage() override;

    const regie::Database &database() const { return *m_db; }
    regie::Stock &stock() { return *m_stock; }
    QTabWidget *tabs() const { return m_tabs; }
    regie::GelFilter *gelFilter() const { return m_filter; }
    QLabel *countLabel() const { return m_count; }
    regie::SeasonCalendar *calendar() const { return m_calendar; }
    QListWidget *monthEvents() const { return m_monthList; }
    QLineEdit *searchField() const { return m_search; }
    void showStock(bool stockOnly);
    void showMonth(int year, int month);
    // Mois affiché à l'ouverture : le mois en cours pendant la saison, sinon le prochain
    // mois avec des événements, sinon le premier mois de la saison qui en a.
    static QDate defaultMonth(const regie::Database &db, const QDate &today);
    void setStockOnly(bool on);
    void toggleStock(const QString &ref);
    // Copie le site dans un dossier local (page + base) et renvoie le chemin de index.html.
    static QString extractWebSite(QString *error = nullptr);

    // Import d'un emploi du temps (PDF) : choix du fichier, aperçu, ajout au planning.
    void importSchedule();
    // Lit le fichier puis ouvre l'aperçu (exec = false : renvoie la fenêtre sans l'ouvrir, pour les tests).
    regie::ImportDialog *openImportDialog(const QString &path, bool exec = true);
    // Ajoute des événements au planning (enregistrés dans le fichier de l'utilisateur).
    QString addImportedEvents(const QList<regie::Event> &events);
    bool undoLastImport(bool confirm = true);
    regie::UserEvents &userEvents() { return *m_user; }
    QPushButton *importButton() const { return m_importBtn; }

private:
    QWidget *buildDashboard();
    QWidget *buildStock();
    QWidget *buildPlanning();
    void refreshStock();
    void refreshDashboard();
    void refreshMonth();
    void openWebSite();
    void stockMenu(const QPoint &pos);
    void monthMenu(const QPoint &pos);
    void importedMenu();
    // Planning = base data.js + événements importés ; met à jour toutes les vues.
    void reloadEvents();
    void refreshMonthCombo();

    regie::Database m_base;                 // base data.js seule
    std::unique_ptr<regie::Database> m_db;  // base + événements importés
    std::unique_ptr<regie::UserEvents> m_user;
    std::unique_ptr<regie::Stock> m_stock;
    QString m_loadError;
    QTabWidget *m_tabs = nullptr;
    // Tableau de bord
    QLabel *m_statStock = nullptr;
    QLabel *m_statEvents = nullptr;
    QLabel *m_statNext = nullptr;
    QLabel *m_statNextDate = nullptr;
    QListWidget *m_upcoming = nullptr;
    // Stock
    regie::GelModel *m_model = nullptr;
    regie::GelFilter *m_filter = nullptr;
    QListView *m_gelView = nullptr;
    QLineEdit *m_search = nullptr;
    QPushButton *m_btnAll = nullptr;
    QPushButton *m_btnStock = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_resetStock = nullptr;
    QLabel *m_localInfo = nullptr;
    // Planning
    regie::SeasonCalendar *m_calendar = nullptr;
    QComboBox *m_monthCombo = nullptr;
    QListWidget *m_monthList = nullptr;
    QLabel *m_monthSummary = nullptr;
    QPushButton *m_importBtn = nullptr;
    QPushButton *m_importedBtn = nullptr;
};

} // namespace mt
