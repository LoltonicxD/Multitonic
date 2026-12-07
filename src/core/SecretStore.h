#pragma once

#include <QString>

// Secrets (clés de flux, identifiants et jetons YouTube) rangés dans les réglages de l'utilisateur.
// Sous Windows ils sont chiffrés avec DPAPI (liés à la session Windows de l'utilisateur) : copier le
// fichier de réglages sur un autre compte ou un autre PC ne permet pas de les relire.
// Ailleurs ils restent dans les réglages de l'utilisateur, protégés par les droits du fichier.
namespace mt::secrets {

// Chiffre une valeur pour stockage (préfixe « dpapi: » sous Windows). Chaîne vide → chaîne vide.
QString protect(const QString &plain);
// Déchiffre une valeur stockée. Une valeur sans préfixe (anciennes versions) est renvoyée telle quelle.
QString unprotect(const QString &stored);
// Vrai si la valeur stockée est chiffrée.
bool isProtected(const QString &stored);
// Vrai si le chiffrement est disponible sur ce système.
bool available();

// Lecture / écriture directes dans QSettings. read() rechiffre au passage une ancienne valeur en clair.
QString read(const QString &key);
void write(const QString &key, const QString &value);
void remove(const QString &key);

} // namespace mt::secrets
