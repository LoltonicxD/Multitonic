#pragma once

#include "tools/regie/RegieData.h"
#include "tools/regie/ScheduleImport.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace mt::regie {

// Aperçu d'un emploi du temps importé : l'utilisateur vérifie et corrige les événements
// détectés (date, titre, type), décoche les doublons, puis les ajoute au planning.
class ImportDialog : public QDialog
{
    Q_OBJECT
public:
    // db : planning actuel (doublons, types, saison). text : texte lu dans le document.
    // notice : message affiché en tête (PDF scanné, lecture impossible…).
    ImportDialog(const Database &db, const QString &text, const QString &sourceName,
                 const QString &notice = {}, QWidget *parent = nullptr);

    // Événements cochés (titre non vide), dans l'ordre des dates.
    QList<Event> selectedEvents() const;
    int rowCount() const;
    int checkedCount() const;
    QTableWidget *table() const { return m_table; }
    QPlainTextEdit *textEdit() const { return m_text; }
    // État d'une ligne : « Nouveau », « Déjà au planning », « En double ».
    QString statusAt(int row) const;
    bool isChecked(int row) const;
    void setChecked(int row, bool on);
    // Relit le texte de la zone « Texte lu » (après correction ou copier-coller).
    void reanalyze();
    void addRow(const Candidate &c, bool checked = true);

private:
    struct Row
    {
        QCheckBox *check = nullptr;
        QDateEdit *date = nullptr;
        QLineEdit *title = nullptr;
        QComboBox *type = nullptr;
    };
    void fill(const QList<Candidate> &candidates);
    void refreshStatus();
    void updateSummary();

    const Database &m_db;
    ScheduleParser m_parser;
    QList<Row> m_rows;
    QTableWidget *m_table = nullptr;
    QLabel *m_summary = nullptr;
    QPlainTextEdit *m_text = nullptr;
    QPushButton *m_ok = nullptr;
};

} // namespace mt::regie
