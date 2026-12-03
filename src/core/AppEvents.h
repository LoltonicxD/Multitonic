#pragma once

#include <QObject>
#include <QStringList>

namespace mt {

// Bus d'événements global : permet aux outils de communiquer entre eux
// (ex. « envoyer ces vidéos au convertisseur ») sans se connaître.
class AppEvents : public QObject
{
    Q_OBJECT
public:
    static AppEvents *instance();

signals:
    void openToolRequested(const QString &toolId, const QStringList &files);
    void statusMessage(const QString &message);
    void ffmpegConfigurationChanged();

private:
    using QObject::QObject;
};

} // namespace mt
