#include "tools/regie/ImportDialog.h"

#include "core/Platform.h"
#include "core/Theme.h"
#include "core/Ui.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace mt::regie {

namespace {

enum Column { ColCheck, ColDate, ColTitle, ColType, ColStatus, ColCount };

QIcon typeDot(const QColor &c)
{
    QPixmap pm(QSize(12, 12) * qApp->devicePixelRatio());
    pm.setDevicePixelRatio(qApp->devicePixelRatio());
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c.isValid() ? c : theme::textMuted);
    p.drawEllipse(QRectF(1, 1, 10, 10));
    return QIcon(pm);
}

} // namespace

ImportDialog::ImportDialog(const Database &db, const QString &text, const QString &sourceName,
                           const QString &notice, QWidget *parent)
    : QDialog(parent)
    , m_db(db)
    , m_parser(db)
{
    const bool mobile = platform::isMobile();
    setWindowTitle(tr("Importer un emploi du temps"));
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);

    auto *head = ui::label(sourceName.isEmpty() ? tr("Emploi du temps")
                                                : tr("Emploi du temps : %1").arg(sourceName),
                           "SectionTitle");
    head->setWordWrap(true);
    v->addWidget(head);
    if (!notice.isEmpty()) {
        auto *warn = ui::label(notice, "WarningBox");
        warn->setWordWrap(true);
        v->addWidget(warn);
    }
    m_summary = ui::label(QString(), "Muted");
    m_summary->setWordWrap(true);
    v->addWidget(m_summary);

    m_table = new QTableWidget(0, ColCount);
    m_table->setHorizontalHeaderLabels({QString(), tr("Date"), tr("Titre"), tr("Type"), tr("État")});
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(ColCheck, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColDate, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColType, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ColStatus, QHeaderView::ResizeToContents);
    if (mobile)
        m_table->setColumnHidden(ColStatus, true);  // l'état reste visible en infobulle et en couleur
    platform::enableTouchScrolling(m_table);
    v->addWidget(m_table, 1);

    auto *tools = new QHBoxLayout;
    auto *all = ui::button(tr("Tout cocher"), QStringLiteral("check"));
    auto *none = ui::button(tr("Tout décocher"), QStringLiteral("x"));
    auto *add = ui::button(tr("Ajouter une ligne"), QStringLiteral("plus"));
    tools->addWidget(all);
    tools->addWidget(none);
    tools->addWidget(add);
    tools->addStretch(1);
    v->addLayout(tools);
    connect(all, &QPushButton::clicked, this, [this] {
        for (int r = 0; r < m_rows.size(); ++r)
            setChecked(r, true);
    });
    connect(none, &QPushButton::clicked, this, [this] {
        for (int r = 0; r < m_rows.size(); ++r)
            setChecked(r, false);
    });
    connect(add, &QPushButton::clicked, this, [this] {
        Candidate c;
        c.date = m_rows.isEmpty() ? QDate::currentDate() : m_rows.last().date->date();
        c.type = m_parser.guessType(QString());
        addRow(c, true);
        m_table->scrollToBottom();
        m_rows.last().title->setFocus();
        refreshStatus();
    });

    // Texte lu dans le document : visible pour vérifier, modifiable puis « Relire ».
    auto *toggle = new QToolButton;
    toggle->setText(tr("Texte lu dans le document"));
    toggle->setCheckable(true);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle->setArrowType(Qt::RightArrow);
    toggle->setAutoRaise(true);
    v->addWidget(toggle);
    auto *textBox = new QWidget;
    auto *tv = new QVBoxLayout(textBox);
    tv->setContentsMargins(0, 0, 0, 0);
    m_text = new QPlainTextEdit(text);
    m_text->setPlaceholderText(tr("Collez ici le texte de l'emploi du temps (une date et un titre par ligne, "
                                  "par exemple « lundi 12 janvier : Le Loup et moi (scolaire) »)."));
    m_text->setMinimumHeight(mobile ? 120 : 160);
    tv->addWidget(m_text);
    auto *reread = ui::button(tr("Relire ce texte"), QStringLiteral("refresh"));
    reread->setToolTip(tr("Recherche à nouveau les événements dans le texte ci-dessus "
                          "(les corrections faites dans le tableau sont perdues)"));
    auto *rr = new QHBoxLayout;
    rr->addWidget(reread);
    rr->addStretch(1);
    tv->addLayout(rr);
    v->addWidget(textBox);
    const bool showText = text.trimmed().isEmpty();  // PDF scanné : on propose de coller le texte
    textBox->setVisible(showText);
    toggle->setChecked(showText);
    toggle->setArrowType(showText ? Qt::DownArrow : Qt::RightArrow);
    connect(toggle, &QToolButton::toggled, this, [toggle, textBox](bool on) {
        textBox->setVisible(on);
        toggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
    });
    connect(reread, &QPushButton::clicked, this, &ImportDialog::reanalyze);

    auto *box = new QDialogButtonBox;
    m_ok = box->addButton(tr("Ajouter au planning"), QDialogButtonBox::AcceptRole);
    m_ok->setProperty("primary", true);
    m_ok->setIcon(icons::icon(QStringLiteral("check"), QColor(Qt::white)));
    box->addButton(QDialogButtonBox::Cancel)->setText(tr("Annuler"));
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);

    fill(m_parser.parse(text));
    if (mobile)
        setWindowState(windowState() | Qt::WindowMaximized);
    else
        resize(900, 620);
}

void ImportDialog::reanalyze()
{
    fill(m_parser.parse(m_text->toPlainText()));
}

void ImportDialog::fill(const QList<Candidate> &candidates)
{
    m_table->setRowCount(0);
    m_rows.clear();
    for (const Candidate &c : candidates)
        addRow(c, true);
    refreshStatus();
    // Les doublons (déjà au planning, ou deux fois dans le document) sont décochés d'office.
    for (int r = 0; r < m_rows.size(); ++r)
        if (statusAt(r) != tr("Nouveau"))
            setChecked(r, false);
    updateSummary();
}

void ImportDialog::addRow(const Candidate &c, bool checked)
{
    const int r = m_table->rowCount();
    m_table->insertRow(r);
    Row row;
    auto *cell = new QWidget;
    auto *ch = new QHBoxLayout(cell);
    ch->setContentsMargins(8, 0, 4, 0);
    row.check = new QCheckBox;
    row.check->setChecked(checked);
    ch->addWidget(row.check);
    m_table->setCellWidget(r, ColCheck, cell);

    row.date = new QDateEdit(c.date);
    row.date->setDisplayFormat(QStringLiteral("ddd dd/MM/yyyy"));
    row.date->setLocale(QLocale(QLocale::French, QLocale::France));
    row.date->setCalendarPopup(true);
    row.date->setMinimumWidth(row.date->fontMetrics().horizontalAdvance(QStringLiteral("mer. 00/00/0000")) + 48);
    if (c.guessedYear)
        row.date->setToolTip(tr("Année absente du document : déduite de la saison. À vérifier."));
    m_table->setCellWidget(r, ColDate, row.date);

    row.title = new QLineEdit(c.title);
    row.title->setPlaceholderText(tr("Titre de l'événement"));
    if (!c.source.isEmpty())
        row.title->setToolTip(tr("Ligne du document : %1").arg(c.source));
    m_table->setCellWidget(r, ColTitle, row.title);

    row.type = new QComboBox;
    for (const EventType &t : m_db.types)
        row.type->addItem(typeDot(t.color), t.name, t.id);
    const int ti = row.type->findData(c.type);
    row.type->setCurrentIndex(ti < 0 ? 0 : ti);
    m_table->setCellWidget(r, ColType, row.type);

    auto *status = new QTableWidgetItem;
    status->setToolTip(c.source);
    m_table->setItem(r, ColStatus, status);
    m_rows.append(row);

    connect(row.check, &QCheckBox::toggled, this, &ImportDialog::updateSummary);
    connect(row.date, &QDateEdit::dateChanged, this, &ImportDialog::refreshStatus);
    connect(row.title, &QLineEdit::textChanged, this, &ImportDialog::refreshStatus);
}

void ImportDialog::refreshStatus()
{
    for (int r = 0; r < m_rows.size(); ++r) {
        const Row &row = m_rows.at(r);
        const QDate d = row.date->date();
        const QString title = row.title->text();
        QString status = tr("Nouveau");
        QColor color = QColor(0x27, 0xAE, 0x60);
        const QList<Event> same = m_db.eventsOn(d);
        if (std::any_of(same.begin(), same.end(), [&](const Event &e) { return ScheduleParser::sameTitle(e.title, title); })) {
            status = tr("Déjà au planning");
            color = theme::textMuted;
        } else {
            for (int k = 0; k < r; ++k)
                if (m_rows.at(k).date->date() == d && ScheduleParser::sameTitle(m_rows.at(k).title->text(), title)) {
                    status = tr("En double");
                    color = theme::textMuted;
                    break;
                }
        }
        if (title.trimmed().isEmpty()) {
            status = tr("Titre manquant");
            color = QColor(0xC0, 0x39, 0x2B);
        }
        if (QTableWidgetItem *it = m_table->item(r, ColStatus)) {
            it->setText(status);
            it->setForeground(color);
        }
        row.check->setToolTip(status);
    }
    updateSummary();
}

void ImportDialog::updateSummary()
{
    const int total = rowCount();
    const int checked = checkedCount();
    int dup = 0;
    for (int r = 0; r < total; ++r)
        if (statusAt(r) == tr("Déjà au planning") || statusAt(r) == tr("En double"))
            ++dup;
    QString s;
    if (!total)
        s = tr("Aucune date trouvée. Vérifiez le texte lu ci-dessous, corrigez-le ou collez-le, puis "
               "« Relire ce texte » ; ou ajoutez les lignes à la main.");
    else
        s = tr("%1 événement(s) détecté(s), %2 coché(s) pour l'ajout").arg(total).arg(checked)
            + (dup ? tr(", %1 déjà présent(s) ou en double (décochés)").arg(dup) : QString())
            + tr(". Vérifiez les dates, titres et types : tout reste modifiable.");
    m_summary->setText(s);
    m_ok->setText(checked ? tr("Ajouter au planning (%1)").arg(checked) : tr("Ajouter au planning"));
    m_ok->setEnabled(checked > 0);
}

QList<Event> ImportDialog::selectedEvents() const
{
    QList<Event> out;
    for (const Row &row : m_rows) {
        if (!row.check->isChecked())
            continue;
        const QString title = row.title->text().simplified();
        if (title.isEmpty() || !row.date->date().isValid())
            continue;
        out.append(Event{row.date->date(), title, row.type->currentData().toString(), {}});
    }
    std::stable_sort(out.begin(), out.end(), [](const Event &a, const Event &b) { return a.date < b.date; });
    return out;
}

int ImportDialog::rowCount() const
{
    return int(m_rows.size());
}

int ImportDialog::checkedCount() const
{
    return int(std::count_if(m_rows.begin(), m_rows.end(), [](const Row &r) {
        return r.check->isChecked() && !r.title->text().trimmed().isEmpty();
    }));
}

QString ImportDialog::statusAt(int row) const
{
    const QTableWidgetItem *it = m_table->item(row, ColStatus);
    return it ? it->text() : QString();
}

bool ImportDialog::isChecked(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).check->isChecked();
}

void ImportDialog::setChecked(int row, bool on)
{
    if (row >= 0 && row < m_rows.size())
        m_rows.at(row).check->setChecked(on);
}

} // namespace mt::regie
