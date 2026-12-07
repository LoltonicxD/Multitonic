#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QWidget>

namespace mt {

// Page d'un outil : un widget qui peut aussi recevoir des fichiers
// envoyés par un autre outil (glisser-déposer, « Envoyer vers… »).
class ToolPage : public QWidget
{
    Q_OBJECT
public:
    using QWidget::QWidget;
    virtual void openFiles(const QStringList &files) { Q_UNUSED(files) }
};

// Description d'un outil. Pour ajouter un outil à Multitonic :
//   1. hériter de Tool (et de ToolPage pour l'interface),
//   2. l'enregistrer dans ToolRegistry::registerBuiltinTools().
class Tool
{
public:
    virtual ~Tool() = default;
    virtual QString id() const = 0;
    virtual QString name() const = 0;
    virtual QString description() const = 0;
    virtual QString iconName() const = 0;     // nom d'une icône de resources/icons
    virtual QColor accentColor() const = 0;
    virtual ToolPage *createPage(QWidget *parent) = 0;
    // Outil utilisable sur téléphone (Android) : il ne dépend d'aucun programme externe
    // (FFmpeg, yt-dlp, LibreOffice…). Les autres y sont remplacés par un message.
    virtual bool availableOnMobile() const { return false; }
};

} // namespace mt
