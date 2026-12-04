#include "tools/document/DocConverter.h"

#include "tools/document/DocumentImport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace mt::docs {

QString engineName(Engine e)
{
    switch (e) {
    case Engine::Auto: return QObject::tr("Automatique");
    case Engine::LibreOffice: return QStringLiteral("LibreOffice");
    case Engine::Word: return QStringLiteral("Microsoft Word");
    case Engine::Builtin: return QObject::tr("Moteur intégré");
    }
    return {};
}

QString customLibreOffice()
{
    return QSettings().value(QStringLiteral("document/soffice")).toString();
}

void setCustomLibreOffice(const QString &path)
{
    QSettings().setValue(QStringLiteral("document/soffice"), path);
}

QString libreOfficePath()
{
    QStringList candidates;
    const QString custom = customLibreOffice();
    if (!custom.isEmpty()) {
        candidates << custom;
        candidates << QDir(custom).filePath(QStringLiteral("program/soffice"));
    }
#if defined(Q_OS_WIN)
    for (const QString &env : {QStringLiteral("ProgramFiles"), QStringLiteral("ProgramFiles(x86)"), QStringLiteral("ProgramW6432")}) {
        const QString base = qEnvironmentVariable(env.toLatin1().constData());
        if (!base.isEmpty())
            candidates << QDir(base).filePath(QStringLiteral("LibreOffice/program/soffice.exe"));
    }
    candidates << QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                      .filePath(QStringLiteral("tools/LibreOffice/program/soffice.exe"));
#elif defined(Q_OS_MACOS)
    candidates << QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice");
#else
    candidates << QStringLiteral("/usr/bin/soffice") << QStringLiteral("/usr/lib/libreoffice/program/soffice")
               << QStringLiteral("/opt/libreoffice/program/soffice") << QStringLiteral("/snap/bin/libreoffice");
    const QDir opt(QStringLiteral("/opt"));
    for (const QString &d : opt.entryList({QStringLiteral("libreoffice*")}, QDir::Dirs))
        candidates << opt.filePath(d + QStringLiteral("/program/soffice"));
#endif
    for (QString c : candidates) {
        QFileInfo fi(c);
        if (fi.isDir())
            continue;
#if defined(Q_OS_WIN)
        // soffice.com attend la fin de la conversion (soffice.exe rend la main tout de suite).
        if (fi.fileName().compare(QLatin1String("soffice.exe"), Qt::CaseInsensitive) == 0) {
            const QString com = fi.dir().filePath(QStringLiteral("soffice.com"));
            if (QFileInfo::exists(com))
                return com;
        }
#endif
        if (fi.isFile() && fi.isExecutable())
            return fi.absoluteFilePath();
    }
    for (const QString &name : {QStringLiteral("soffice"), QStringLiteral("libreoffice")}) {
        const QString found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty())
            return found;
    }
    return {};
}

bool wordAvailable()
{
#if defined(Q_OS_WIN)
    static const bool available = [] {
        QSettings reg(QStringLiteral("HKEY_CLASSES_ROOT\\Word.Application\\CLSID"), QSettings::NativeFormat);
        return !reg.value(QStringLiteral("Default")).toString().isEmpty();
    }();
    return available;
#else
    return false;
#endif
}

QStringList acceptedExtensions()
{
    return {QStringLiteral("docx"), QStringLiteral("doc"),  QStringLiteral("docm"), QStringLiteral("dotx"),
            QStringLiteral("dot"),  QStringLiteral("odt"),  QStringLiteral("ott"),  QStringLiteral("rtf"),
            QStringLiteral("wpd"),  QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("markdown"),
            QStringLiteral("html"), QStringLiteral("htm"),  QStringLiteral("xlsx"), QStringLiteral("xls"),
            QStringLiteral("ods"),  QStringLiteral("pptx"), QStringLiteral("ppt"),  QStringLiteral("odp")};
}

Engine resolveEngine(Engine requested, const QString &file, QString *reason)
{
    const QString ext = QFileInfo(file).suffix().toLower();
    const bool builtin = isBuiltinSupported(file);
    const bool lo = !libreOfficePath().isEmpty();
    const bool word = wordAvailable() && (ext.startsWith(QLatin1String("doc")) || ext.startsWith(QLatin1String("dot"))
                                          || ext == QLatin1String("rtf") || ext == QLatin1String("odt")
                                          || ext == QLatin1String("txt") || ext == QLatin1String("htm")
                                          || ext == QLatin1String("html"));
    switch (requested) {
    case Engine::LibreOffice:
        if (lo)
            return Engine::LibreOffice;
        if (reason)
            *reason = QObject::tr("LibreOffice n'est pas installé.");
        return Engine::Auto;
    case Engine::Word:
        if (word)
            return Engine::Word;
        if (reason)
            *reason = wordAvailable() ? QObject::tr("Word ne sait pas ouvrir les fichiers .%1.").arg(ext)
                                      : QObject::tr("Microsoft Word n'est pas installé.");
        return Engine::Auto;
    case Engine::Builtin:
        if (builtin)
            return Engine::Builtin;
        if (reason)
            *reason = QObject::tr("Le moteur intégré ne lit pas les fichiers .%1 : installez LibreOffice.").arg(ext);
        return Engine::Auto;
    case Engine::Auto:
        break;
    }
    // Automatique : LibreOffice d'abord (rendu le plus fidèle), puis Word, puis le moteur intégré.
    if (lo)
        return Engine::LibreOffice;
    if (word)
        return Engine::Word;
    if (builtin)
        return Engine::Builtin;
    if (reason)
        *reason = QObject::tr("Les fichiers .%1 demandent LibreOffice (gratuit).").arg(ext);
    return Engine::Auto;
}

QStringList libreOfficeArguments(const QString &input, const QString &outDir, const QString &profileDir)
{
    return {QStringLiteral("-env:UserInstallation=") + QUrl::fromLocalFile(profileDir).toString(),
            QStringLiteral("--headless"),
            QStringLiteral("--norestore"),
            QStringLiteral("--nolockcheck"),
            QStringLiteral("--nodefault"),
            QStringLiteral("--convert-to"),
            QStringLiteral("pdf"),
            QStringLiteral("--outdir"),
            QDir::toNativeSeparators(outDir),
            QDir::toNativeSeparators(input)};
}

QString wordScript(const QString &input, const QString &output)
{
    auto quote = [](const QString &s) { return '\'' + QString(QDir::toNativeSeparators(s)).replace('\'', QStringLiteral("''")) + '\''; };
    // wdFormatPDF = 17. Word reste invisible et se ferme même en cas d'erreur.
    return QStringLiteral(
               "$ErrorActionPreference = 'Stop'; $w = $null; "
               "try { $w = New-Object -ComObject Word.Application; $w.Visible = $false; $w.DisplayAlerts = 0; "
               "$d = $w.Documents.Open(%1, $false, $true); $d.ExportAsFixedFormat(%2, 17); $d.Close(0) } "
               "catch { [Console]::Error.WriteLine($_.Exception.Message); exit 1 } "
               "finally { if ($w) { $w.Quit() } }")
        .arg(quote(input), quote(output));
}

QString pdfPathFor(const QString &input, const QString &dir, const QStringList &reserved)
{
    const QFileInfo fi(input);
    const QDir d(dir.isEmpty() ? fi.absolutePath() : dir);
    const QString base = fi.completeBaseName();
    QString candidate = d.filePath(base + QStringLiteral(".pdf"));
    for (int n = 2; QFileInfo::exists(candidate) || reserved.contains(candidate, Qt::CaseInsensitive); ++n)
        candidate = d.filePath(QStringLiteral("%1 (%2).pdf").arg(base).arg(n));
    return candidate;
}

// ---------------------------------------------------------------------------
// Converter
// ---------------------------------------------------------------------------

Converter::Converter(QObject *parent) : QObject(parent) {}

Converter::~Converter()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

void Converter::start(const QString &input, const QString &output, Engine engine)
{
    m_input = input;
    m_output = output;
    m_engine = engine;
    m_running = true;
    m_canceled = false;
    ++m_generation;
    switch (engine) {
    case Engine::LibreOffice: runLibreOffice(); break;
    case Engine::Word: runWord(); break;
    default: runBuiltin(); break;
    }
}

void Converter::cancel()
{
    m_canceled = true;
    if (m_process)
        m_process->kill();
}

void Converter::done(bool ok, const QString &message, const QStringList &warnings)
{
    m_running = false;
    m_temp.reset();
    emit finished(ok, message, warnings, m_engine);
}

void Converter::runLibreOffice()
{
    const QString soffice = libreOfficePath();
    m_temp = std::make_unique<QTemporaryDir>();
    if (soffice.isEmpty() || !m_temp->isValid()) {
        done(false, tr("LibreOffice est introuvable."));
        return;
    }
    // Profil séparé : la conversion marche même si LibreOffice est déjà ouvert.
    const QString profile = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                .filePath(QStringLiteral("tools/libreoffice-profile"));
    QDir().mkpath(profile);
    auto *p = new QProcess(this);
    m_process = p;
    p->setProcessChannelMode(QProcess::MergedChannels);
    const int gen = m_generation;
    auto *timeout = new QTimer(p);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, p, [p] { p->kill(); });
    timeout->start(5 * 60 * 1000);
    connect(p, &QProcess::errorOccurred, this, [this, p, gen](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || gen != m_generation)
            return;
        p->deleteLater();
        done(false, tr("LibreOffice n'a pas pu démarrer."));
    });
    connect(p, &QProcess::finished, this, [this, p, gen](int code) {
        p->deleteLater();
        if (gen != m_generation)
            return;
        const QString log = QString::fromLocal8Bit(p->readAll()).trimmed();
        if (m_canceled) {
            done(false, tr("Annulée"));
            return;
        }
        const QString produced = QDir(m_temp->path()).filePath(QFileInfo(m_input).completeBaseName() + QStringLiteral(".pdf"));
        if (!QFileInfo::exists(produced)) {
            QString msg = log.split('\n').filter(QStringLiteral("rror")).join(' ');
            if (msg.isEmpty())
                msg = code != 0 ? tr("LibreOffice s'est arrêté (code %1).").arg(code)
                                : tr("LibreOffice n'a produit aucun PDF (document protégé ou abîmé ?).");
            done(false, msg);
            return;
        }
        QFile::remove(m_output);
        if (!QFile::rename(produced, m_output) && !(QFile::copy(produced, m_output))) {
            done(false, tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(m_output)));
            return;
        }
        done(true, {});
    });
    p->start(soffice, libreOfficeArguments(m_input, m_temp->path(), profile));
}

void Converter::runWord()
{
    auto *p = new QProcess(this);
    m_process = p;
    const int gen = m_generation;
    connect(p, &QProcess::errorOccurred, this, [this, p, gen](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || gen != m_generation)
            return;
        p->deleteLater();
        done(false, tr("PowerShell n'a pas pu démarrer."));
    });
    connect(p, &QProcess::finished, this, [this, p, gen](int code) {
        p->deleteLater();
        if (gen != m_generation)
            return;
        if (m_canceled) {
            done(false, tr("Annulée"));
            return;
        }
        const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
        if (code != 0 || !QFileInfo::exists(m_output)) {
            done(false, err.isEmpty() ? tr("Word n'a pas pu convertir ce document.") : err);
            return;
        }
        done(true, {});
    });
    p->start(QStringLiteral("powershell.exe"),
             {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"),
              QStringLiteral("Bypass"), QStringLiteral("-Command"), wordScript(m_input, m_output)});
}

void Converter::runBuiltin()
{
    struct Result
    {
        bool ok = false;
        QString error;
        QStringList warnings;
    };
    auto *watcher = new QFutureWatcher<Result>(this);
    const int gen = m_generation;
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, gen] {
        const Result r = watcher->result();
        watcher->deleteLater();
        if (gen != m_generation)
            return;
        if (m_canceled) {
            QFile::remove(m_output);
            done(false, tr("Annulée"));
            return;
        }
        done(r.ok, r.error, r.warnings);
    });
    const QString in = m_input, out = m_output;
    watcher->setFuture(QtConcurrent::run([in, out] {
        Result r;
        r.ok = convertBuiltin(in, out, &r.error, &r.warnings);
        return r;
    }));
}

} // namespace mt::docs
