#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <memory>

class QProcess;
class QTemporaryDir;

namespace mt::docs {

enum class Engine { Auto = 0, LibreOffice = 1, Word = 2, Builtin = 3 };

QString engineName(Engine e);
// LibreOffice : chemin choisi dans l'outil, sinon installations habituelles, sinon PATH.
QString customLibreOffice();
void setCustomLibreOffice(const QString &path);
QString libreOfficePath();
// Microsoft Word installé (Windows seulement).
bool wordAvailable();
// Extensions acceptées par l'outil (toutes passent par LibreOffice ou Word ; le moteur
// intégré en couvre une partie, voir builtinExtensions()).
QStringList acceptedExtensions();
// Moteur effectivement utilisé pour un fichier ; « reason » explique un choix impossible.
Engine resolveEngine(Engine requested, const QString &file, QString *reason = nullptr);

QStringList libreOfficeArguments(const QString &input, const QString &outDir, const QString &profileDir);
QString wordScript(const QString &input, const QString &output);
// « rapport.docx » + dossier → « dossier/rapport.pdf » sans écraser un fichier existant.
QString pdfPathFor(const QString &input, const QString &dir, const QStringList &reserved = {});

// Conversion d'un fichier, de façon asynchrone.
class Converter : public QObject
{
    Q_OBJECT
public:
    explicit Converter(QObject *parent = nullptr);
    ~Converter() override;

    void start(const QString &input, const QString &output, Engine engine);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void finished(bool ok, const QString &message, const QStringList &warnings, mt::docs::Engine used);

private:
    void runLibreOffice();
    void runWord();
    void runBuiltin();
    void done(bool ok, const QString &message, const QStringList &warnings = {});

    QString m_input;
    QString m_output;
    Engine m_engine = Engine::Builtin;
    QPointer<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_temp;
    bool m_running = false;
    bool m_canceled = false;
    int m_generation = 0;
};

} // namespace mt::docs
