#pragma once

#include <QByteArray>
#include <QHash>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

// Lecture d'archives ZIP (documents .docx / .odt…) sans bibliothèque externe :
// méthodes « stockée » et « deflate », ce que produisent Word et LibreOffice.
namespace mt::zip {

// Décompresse un flux DEFLATE brut (RFC 1951). ok = false si le flux est invalide.
QByteArray inflate(const QByteArray &raw, bool *ok = nullptr);

class Reader
{
public:
    bool open(const QString &path);
    bool setData(const QByteArray &data);
    bool isValid() const { return m_valid; }
    QStringList entries() const { return m_order; }
    bool contains(const QString &name) const { return m_entries.contains(name); }
    // Contenu décompressé d'une entrée (vide si absente ou illisible).
    QByteArray read(const QString &name) const;

private:
    struct Entry
    {
        quint16 method = 0;
        quint32 compressedSize = 0;
        quint32 size = 0;
        quint32 localOffset = 0;
    };
    QByteArray m_data;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    bool m_valid = false;
};

// Écrit une archive ZIP non compressée (utile pour les tests et les petits fichiers).
QByteArray createStored(const QVector<QPair<QString, QByteArray>> &files);

} // namespace mt::zip
