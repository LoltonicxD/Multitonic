#include "tools/document/DocumentTool.h"

#include "core/Ui.h"
#include "tools/document/DocumentImport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>

namespace mt {

namespace {

enum Column { ColFile, ColEngine, ColState, ColumnCount };
const QColor kAccent(0x60, 0xA5, 0xFA);

QString defaultOutputDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral("Multitonic")));
}

} // namespace

QString DocumentTool::name() const
{
    return QObject::tr("Word vers PDF");
}

QString DocumentTool::description() const
{
    return QObject::tr("Convertissez vos documents Word (.docx, .doc), OpenDocument et RTF en PDF, par lots, "
                       "sans avoir besoin de Word.");
}

ToolPage *DocumentTool::createPage(QWidget *parent)
{
    return new DocumentPage(parent);
}

DocumentPage::DocumentPage(QWidget *parent) : ToolPage(parent), m_converter(new docs::Converter(this))
{
    setObjectName(QStringLiteral("PageRoot"));
    setAcceptDrops(true);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(18);
    root->addLayout(ui::pageHeader(QStringLiteral("utilities/file-text"), kAccent, tr("Word vers PDF"),
                                   tr("Glissez vos documents Word, OpenDocument ou RTF : ils sont convertis en PDF, "
                                      "même sans Microsoft Word.")));
    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(16);
    splitter->addWidget(buildQueue());
    splitter->addWidget(buildSettings());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({820, 360});
    root->addWidget(splitter, 1);

    connect(m_converter, &docs::Converter::finished, this,
            [this](bool ok, const QString &message, const QStringList &warnings, docs::Engine used) {
                if (m_current >= 0 && m_current < m_jobs.size()) {
                    Job &job = m_jobs[m_current];
                    job.engine = used;
                    job.warnings = warnings;
                    if (ok) {
                        job.state = Job::Done;
                        job.message.clear();
                        if (m_openAfter->isChecked())
                            QDesktopServices::openUrl(QUrl::fromLocalFile(job.output));
                    } else {
                        job.state = message == tr("Annulée") ? Job::Canceled : Job::Failed;
                        job.message = message;
                    }
                    updateRow(m_current);
                }
                runNext();
            });

    QSettings st;
    m_engine->setCurrentIndex(qMax(0, m_engine->findData(st.value("document/engine", 0).toInt())));
    m_sameFolder->setChecked(st.value("document/sameFolder", true).toBool());
    m_outputDir->setText(st.value("document/outputDir", defaultOutputDir()).toString());
    m_openAfter->setChecked(st.value("document/openAfter", false).toBool());
    m_outputDir->setEnabled(!m_sameFolder->isChecked());
#ifdef Q_OS_ANDROID
    // Android : les fichiers choisis arrivent sous forme d'adresses « content:// » dont le dossier
    // n'est pas accessible en écriture ; les résultats vont toujours dans le dossier de destination.
    m_sameFolder->setChecked(false);
    m_sameFolder->hide();
    m_outputDir->setEnabled(true);
#endif
    refreshEngines();
    updateSummary();
}

QWidget *DocumentPage::buildQueue()
{
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("Card"));
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->addWidget(ui::label(tr("Documents"), "SectionTitle"));
    top->addStretch();
    auto *add = ui::button(tr("Ajouter des documents"), QStringLiteral("plus"));
    auto *addFolder = ui::button(tr("Dossier"), QStringLiteral("folder"));
    auto *clear = ui::iconButton(QStringLiteral("x"), tr("Vider la liste"));
    top->addWidget(add);
    top->addWidget(addFolder);
    top->addWidget(clear);
    v->addLayout(top);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("DOCUMENT"), tr("MOTEUR"), tr("ÉTAT")});
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setDefaultSectionSize(40);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setSectionResizeMode(ColFile, QHeaderView::Stretch);
    m_table->setColumnWidth(ColEngine, 150);
    m_table->setColumnWidth(ColState, 200);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);

    m_emptyHint = new QWidget;
    auto *eh = new QVBoxLayout(m_emptyHint);
    eh->addStretch();
    auto *icon = new QLabel;
    icon->setPixmap(icons::pixmap(QStringLiteral("utilities/file-text"), theme::textMuted, 40));
    icon->setAlignment(Qt::AlignCenter);
    eh->addWidget(icon);
    auto *hint = ui::label(tr("Déposez vos documents ici (.docx, .doc, .odt, .rtf…)\n"
                              "ou cliquez sur « Ajouter des documents »"), "Muted");
    hint->setAlignment(Qt::AlignCenter);
    eh->addWidget(hint);
    eh->addStretch();
    v->addWidget(m_emptyHint, 1);
    v->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_summary = ui::label(QString(), "Muted");
    bottom->addWidget(m_summary, 1);
    auto *open = ui::button(tr("Ouvrir le dossier"), QStringLiteral("folder"));
    m_stopButton = ui::button(tr("Arrêter"), QStringLiteral("stop"));
    m_stopButton->setProperty("danger", true);
    m_startButton = ui::button(tr("Convertir en PDF"), QStringLiteral("play"), true);
    m_startButton->setMinimumWidth(180);
    bottom->addWidget(open);
    bottom->addWidget(m_stopButton);
    bottom->addWidget(m_startButton);
    v->addLayout(bottom);

    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Ajouter des documents"), QSettings().value("document/lastDir").toString(),
            tr("Documents (%1);;Tous les fichiers (*)")
                .arg(QStringLiteral("*.") + docs::acceptedExtensions().join(QStringLiteral(" *."))));
        if (!files.isEmpty()) {
            QSettings().setValue("document/lastDir", QFileInfo(files.first()).absolutePath());
            addFiles(files);
        }
    });
    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Ajouter un dossier"));
        if (!dir.isEmpty())
            addFiles({dir});
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (m_running)
            return;
        m_jobs.clear();
        m_table->setRowCount(0);
        updateSummary();
    });
    connect(open, &QPushButton::clicked, this, [this] {
        for (int i = int(m_jobs.size()) - 1; i >= 0; --i)
            if (m_jobs.at(i).state == Job::Done) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_jobs.at(i).output).absolutePath()));
                return;
            }
        QDir().mkpath(outputDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(outputDir()));
    });
    connect(m_startButton, &QPushButton::clicked, this, &DocumentPage::start);
    connect(m_stopButton, &QPushButton::clicked, this, [this] {
        m_running = false;
        for (Job &j : m_jobs)
            if (j.state == Job::Waiting)
                j.state = Job::Canceled;
        m_converter->cancel();
        for (int i = 0; i < m_jobs.size(); ++i)
            updateRow(i);
        updateSummary();
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const Job &job = m_jobs.at(row);
        QDesktopServices::openUrl(QUrl::fromLocalFile(job.state == Job::Done ? job.output : job.input));
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int row = m_table->rowAt(pos.y());
        if (row < 0)
            return;
        const Job job = m_jobs.at(row);
        QMenu menu(this);
        menu.addAction(icons::icon("external"), tr("Ouvrir le document"), this,
                       [job] { QDesktopServices::openUrl(QUrl::fromLocalFile(job.input)); });
        if (job.state == Job::Done) {
            menu.addAction(icons::icon("external"), tr("Ouvrir le PDF"), this,
                           [job] { QDesktopServices::openUrl(QUrl::fromLocalFile(job.output)); });
            menu.addAction(icons::icon("folder"), tr("Ouvrir le dossier"), this, [job] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(job.output).absolutePath()));
            });
        }
        if (!m_running && job.state != Job::Waiting)
            menu.addAction(icons::icon("refresh"), tr("Reconvertir"), this, [this, row] {
                m_jobs[row].state = Job::Waiting;
                m_jobs[row].message.clear();
                updateRow(row);
                updateSummary();
            });
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });
    return panel;
}

QWidget *DocumentPage::buildSettings()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(330);
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 8, 0);
    v->setSpacing(4);

    auto *engineBox = new QGroupBox(tr("MOTEUR DE CONVERSION"));
    auto *ev = new QVBoxLayout(engineBox);
    ev->setSpacing(8);
    m_engine = new QComboBox;
    for (docs::Engine e : {docs::Engine::Auto, docs::Engine::LibreOffice, docs::Engine::Word, docs::Engine::Builtin})
        m_engine->addItem(docs::engineName(e), int(e));
    ev->addWidget(m_engine);
    m_engineInfo = ui::label(QString(), "Muted");
    m_engineInfo->setWordWrap(true);
    ev->addWidget(m_engineInfo);

    auto *loRow = new QHBoxLayout;
    m_loStatus = new QLabel;
    loRow->addWidget(ui::label(QStringLiteral("LibreOffice"), nullptr));
    loRow->addStretch();
    loRow->addWidget(m_loStatus);
    ev->addLayout(loRow);
    auto *loButtons = new QHBoxLayout;
    auto *getLo = ui::button(tr("Télécharger LibreOffice"), QStringLiteral("external"));
    getLo->setToolTip(tr("Suite bureautique libre et gratuite : rendu le plus fidèle, lit aussi les anciens .doc et le RTF."));
    auto *pickLo = ui::iconButton(QStringLiteral("folder"), tr("Indiquer où se trouve LibreOffice (soffice)…"));
    loButtons->addWidget(getLo, 1);
    loButtons->addWidget(pickLo);
    ev->addLayout(loButtons);
    auto *wordRow = new QHBoxLayout;
    m_wordStatus = new QLabel;
    wordRow->addWidget(ui::label(QStringLiteral("Microsoft Word"), nullptr));
    wordRow->addStretch();
    wordRow->addWidget(m_wordStatus);
    ev->addLayout(wordRow);
    auto *builtinRow = new QHBoxLayout;
    auto *builtinStatus = new QLabel;
    ui::setPillState(builtinStatus, "ok", tr("Toujours disponible"));
    builtinRow->addWidget(ui::label(tr("Moteur intégré"), nullptr));
    builtinRow->addStretch();
    builtinRow->addWidget(builtinStatus);
    ev->addLayout(builtinRow);
#if !defined(Q_OS_WIN)
    m_wordStatus->hide();
    wordRow->itemAt(0)->widget()->hide();
#endif
    v->addWidget(engineBox);

    auto *destBox = new QGroupBox(tr("DESTINATION"));
    auto *dv = new QVBoxLayout(destBox);
    m_sameFolder = new QCheckBox(tr("À côté du document d'origine"));
    auto *dirRow = new QHBoxLayout;
    m_outputDir = new QLineEdit;
    auto *browse = ui::iconButton(QStringLiteral("folder"), tr("Choisir un dossier"));
    dirRow->addWidget(m_outputDir, 1);
    dirRow->addWidget(browse);
    m_openAfter = new QCheckBox(tr("Ouvrir chaque PDF une fois prêt"));
    dv->addWidget(m_sameFolder);
    dv->addLayout(dirRow);
    dv->addWidget(m_openAfter);
    v->addWidget(destBox);
    v->addStretch();
    scroll->setWidget(w);

    connect(m_engine, &QComboBox::currentIndexChanged, this, [this] {
        QSettings().setValue("document/engine", m_engine->currentData());
        refreshEngines();
        for (int i = 0; i < m_jobs.size(); ++i)
            updateRow(i);
    });
    connect(getLo, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://fr.libreoffice.org/download/telecharger-libreoffice/")));
    });
    connect(pickLo, &QPushButton::clicked, this, [this] {
#if defined(Q_OS_WIN)
        const QString filter = tr("LibreOffice (soffice.exe soffice.com)");
#else
        const QString filter = tr("LibreOffice (soffice libreoffice)");
#endif
        const QString file = QFileDialog::getOpenFileName(this, tr("Où se trouve LibreOffice ?"), QString(), filter);
        if (file.isEmpty())
            return;
        docs::setCustomLibreOffice(file);
        refreshEngines();
        for (int i = 0; i < m_jobs.size(); ++i)
            updateRow(i);
    });
    connect(m_sameFolder, &QCheckBox::toggled, this, [this](bool on) {
        m_outputDir->setEnabled(!on);
        QSettings().setValue("document/sameFolder", on);
    });
    connect(m_openAfter, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("document/openAfter", on); });
    connect(m_outputDir, &QLineEdit::editingFinished, this,
            [this] { QSettings().setValue("document/outputDir", m_outputDir->text()); });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Dossier des PDF"), m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(QDir::toNativeSeparators(dir));
            m_sameFolder->setChecked(false);
            QSettings().setValue("document/outputDir", m_outputDir->text());
        }
    });
    return scroll;
}

void DocumentPage::refreshEngines()
{
    const QString lo = docs::libreOfficePath();
    if (lo.isEmpty())
        ui::setPillState(m_loStatus, "warn", tr("Non installé"));
    else
        ui::setPillState(m_loStatus, "ok", tr("Prêt"));
    m_loStatus->setToolTip(QDir::toNativeSeparators(lo));
    if (docs::wordAvailable())
        ui::setPillState(m_wordStatus, "ok", tr("Prêt"));
    else
        ui::setPillState(m_wordStatus, "warn", tr("Non installé"));

    QString info;
    switch (docs::Engine(m_engine->currentData().toInt())) {
    case docs::Engine::Auto:
        info = tr("Utilise LibreOffice s'il est installé (rendu le plus fidèle), sinon Word, sinon le moteur intégré.");
        break;
    case docs::Engine::LibreOffice:
        info = tr("Rendu très fidèle, lit .doc, .docx, .odt, .rtf, et aussi tableurs et présentations.");
        break;
    case docs::Engine::Word:
        info = tr("Rendu identique à Word (Windows, Word installé). Word travaille en arrière-plan.");
        break;
    case docs::Engine::Builtin:
        info = tr("Aucun logiciel requis. Reproduit le texte, les styles, les listes, les tableaux et les images "
                  "des .docx et .odt. Les en-têtes, pieds de page, notes, zones de texte flottantes et "
                  "équations ne sont pas reproduits.");
        break;
    }
    m_engineInfo->setText(info);
}

QString DocumentPage::outputDir() const
{
    const QString dir = QDir::fromNativeSeparators(m_outputDir->text().trimmed());
    return dir.isEmpty() ? QDir::fromNativeSeparators(defaultOutputDir()) : dir;
}

void DocumentPage::openFiles(const QStringList &files)
{
    addFiles(files);
}

void DocumentPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void DocumentPage::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &u : event->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    addFiles(paths);
}

void DocumentPage::addFiles(const QStringList &paths)
{
    const QStringList accepted = docs::acceptedExtensions();
    QStringList files;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                if (accepted.contains(QFileInfo(f).suffix().toLower()) && !QFileInfo(f).fileName().startsWith(QLatin1String("~$")))
                    files << f;
            }
        } else if (fi.isFile()) {
            files << fi.absoluteFilePath();
        }
    }
    for (const QString &f : files) {
        bool known = false;
        for (const Job &j : m_jobs)
            known = known || j.input == f;
        if (known)
            continue;
        Job job;
        job.input = f;
        m_jobs.push_back(job);
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto *name = new QTableWidgetItem(icons::icon(QStringLiteral("utilities/file-text"), theme::textMuted),
                                          QFileInfo(f).fileName());
        name->setToolTip(QDir::toNativeSeparators(f));
        m_table->setItem(row, ColFile, name);
        m_table->setItem(row, ColEngine, new QTableWidgetItem);
        m_table->setItem(row, ColState, new QTableWidgetItem);
        updateRow(row);
    }
    updateSummary();
}

void DocumentPage::updateRow(int row)
{
    const Job &job = m_jobs.at(row);
    QString reason;
    const docs::Engine planned = job.state == Job::Done || job.state == Job::Running
                                     ? job.engine
                                     : docs::resolveEngine(docs::Engine(m_engine->currentData().toInt()), job.input, &reason);
    m_table->item(row, ColEngine)->setText(planned == docs::Engine::Auto ? QStringLiteral("—") : docs::engineName(planned));
    QString state;
    QColor color = theme::textMuted;
    QString tip;
    switch (job.state) {
    case Job::Waiting:
        state = planned == docs::Engine::Auto ? reason : tr("Prêt");
        color = planned == docs::Engine::Auto ? theme::warning : theme::textMuted;
        break;
    case Job::Running: state = tr("Conversion…"); color = theme::text; break;
    case Job::Done:
        state = job.warnings.isEmpty() ? tr("Terminé") : tr("Terminé, avec réserves");
        color = job.warnings.isEmpty() ? theme::success : theme::warning;
        tip = job.warnings.isEmpty() ? QDir::toNativeSeparators(job.output)
                                     : tr("Non reproduit par le moteur intégré :\n• %1").arg(job.warnings.join(QStringLiteral("\n• ")));
        break;
    case Job::Failed: state = tr("Échec"); color = theme::danger; tip = job.message; break;
    case Job::Canceled: state = tr("Annulé"); break;
    }
    QTableWidgetItem *it = m_table->item(row, ColState);
    it->setText(state);
    it->setForeground(color);
    it->setToolTip(tip.isEmpty() ? state : tip);
}

void DocumentPage::updateSummary()
{
    const bool empty = m_jobs.isEmpty();
    m_emptyHint->setVisible(empty);
    m_table->setVisible(!empty);
    int done = 0, failed = 0, waiting = 0;
    for (const Job &j : m_jobs) {
        done += j.state == Job::Done;
        failed += j.state == Job::Failed;
        waiting += j.state == Job::Waiting;
    }
    QStringList parts;
    parts << tr("%n document(s)", nullptr, int(m_jobs.size()));
    if (done)
        parts << tr("%n PDF créé(s)", nullptr, done);
    if (failed)
        parts << tr("%n en échec", nullptr, failed);
    m_summary->setText(empty ? QString() : parts.join(QStringLiteral(" · ")));
    m_startButton->setEnabled(!m_running && waiting > 0);
    m_stopButton->setEnabled(m_running);
}

void DocumentPage::start()
{
    if (!m_sameFolder->isChecked() && !QDir().mkpath(outputDir())) {
        m_summary->setText(tr("Le dossier de destination est inaccessible."));
        return;
    }
    m_running = true;
    runNext();
}

void DocumentPage::runNext()
{
    m_current = -1;
    if (!m_running) {
        updateSummary();
        return;
    }
    for (int i = 0; i < m_jobs.size(); ++i) {
        Job &job = m_jobs[i];
        if (job.state != Job::Waiting)
            continue;
        QString reason;
        const docs::Engine engine = docs::resolveEngine(docs::Engine(m_engine->currentData().toInt()), job.input, &reason);
        if (engine == docs::Engine::Auto) {
            job.state = Job::Failed;
            job.message = reason;
            updateRow(i);
            continue;
        }
        QStringList reserved;
        for (const Job &j : m_jobs)
            if (!j.output.isEmpty() && j.state == Job::Done)
                reserved << j.output;
        job.output = docs::pdfPathFor(job.input, m_sameFolder->isChecked() ? QString() : outputDir(), reserved);
        job.state = Job::Running;
        job.engine = engine;
        m_current = i;
        updateRow(i);
        updateSummary();
        m_converter->start(job.input, job.output, engine);
        return;
    }
    m_running = false;
    updateSummary();
}

} // namespace mt
