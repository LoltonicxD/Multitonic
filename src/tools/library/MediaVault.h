#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

// Dossier du dépôt de médias : types de fichiers, rangement par type et recherche sur le disque.
namespace mt::vault {

enum class Kind { Video, Image, Audio, Other };

QStringList videoExtensions();
QStringList imageExtensions();
QStringList audioExtensions();
QStringList mediaExtensions();
Kind kindOf(const QString &path);
bool isMediaFile(const QString &path);
// Sous-dossier de rangement dans le dépôt : « Vidéos », « Images », « Audio ».
QString folderFor(Kind kind);

// Dossier du dépôt (réglage « library/vaultDir », sinon Vidéos/Multitonic).
QString directory();
void setDirectory(const QString &dir);
// L'utilisateur a-t-il déjà choisi le dossier ?
bool directoryChosen();

// Médias présents dans un dossier (récursif ; dossiers cachés et fichiers temporaires ignorés).
QStringList scan(const QString &dir);
// Index nom de fichier (minuscules) → chemins, pour retrouver des fichiers déplacés.
QHash<QString, QStringList> indexByName(const QString &dir);
// Copie `src` dans le dépôt (sous-dossier selon le type), sans écraser : renvoie le chemin créé.
QString copyIntoVault(const QString &src, const QString &vaultDir, QString *error = nullptr);
bool isInside(const QString &path, const QString &dir);

} // namespace mt::vault
