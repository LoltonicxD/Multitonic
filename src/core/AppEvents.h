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
    // Envoie des fichiers à un outil sans changer de page.
    void filesSentToTool(const QString &toolId, const QStringList &files);
    void appearanceChanged();
    // Le dossier du dépôt de médias a changé (Paramètres ou page du dépôt).
    void vaultDirectoryChanged();
    void conversionRunningChanged(bool running);
    // Outils épinglés en favoris (accueil et menu latéral).
    void favoritesChanged();
    // Ouvrir la page Paramètres, éventuellement sur une rubrique (« accounts », « programs »…).
    void settingsRequested(const QString &section);
    // Projet Firebase de TempTaff modifié dans les Paramètres.
    void temptaffConfigChanged();
    // Ouvrir les réglages de diffusion du studio (clés de flux).
    void studioStreamSettingsRequested();

public:
    bool isConversionRunning() const { return m_conversionRunning; }
    void setConversionRunning(bool running)
    {
        if (running == m_conversionRunning)
            return;
        m_conversionRunning = running;
        emit conversionRunningChanged(running);
    }

private:
    using QObject::QObject;
    bool m_conversionRunning = false;
};

} // namespace mt
