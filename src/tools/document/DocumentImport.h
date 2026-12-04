#pragma once

#include <QMarginsF>
#include <QSizeF>
#include <QString>
#include <QStringList>

class QTextDocument;

// Moteur de conversion intégré : lit un document Word (.docx), OpenDocument (.odt),
// HTML, Markdown ou texte, et le met en page en PDF avec Qt, sans aucun logiciel externe.
namespace mt::docs {

struct PageSetup
{
    QSizeF sizeMm{210.0, 297.0};          // A4
    QMarginsF marginsMm{25.0, 25.0, 25.0, 25.0};
    QString title;
};

// Résolution utilisée pour la mise en page (les longueurs internes sont en pixels à cette résolution).
constexpr int kLayoutDpi = 300;

// Formats pris en charge par le moteur intégré.
QStringList builtinExtensions();
bool isBuiltinSupported(const QString &path);

// Remplit « doc » à partir du fichier. « warnings » reçoit les éléments non reproduits.
bool importDocument(const QString &path, QTextDocument *doc, PageSetup *page, QString *error,
                    QStringList *warnings = nullptr);
bool importDocx(const QByteArray &zipData, QTextDocument *doc, PageSetup *page, QString *error,
                QStringList *warnings = nullptr);
bool importOdt(const QByteArray &zipData, QTextDocument *doc, PageSetup *page, QString *error,
               QStringList *warnings = nullptr);

// Met en page et écrit le PDF ; renvoie le nombre de pages (0 en cas d'échec).
int writePdf(QTextDocument *doc, const PageSetup &page, const QString &output, QString *error);

// Conversion complète avec le moteur intégré.
bool convertBuiltin(const QString &input, const QString &output, QString *error, QStringList *warnings = nullptr,
                    int *pages = nullptr);

} // namespace mt::docs
