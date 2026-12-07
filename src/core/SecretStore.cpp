#include "core/SecretStore.h"

#include <QByteArray>
#include <QSettings>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace mt::secrets {

namespace {
const QString kPrefix = QStringLiteral("dpapi:");

#ifdef Q_OS_WIN
// Entropie fixe propre à Multitonic : un autre programme de la même session doit la connaître.
const QByteArray kEntropy("Multitonic secrets v1");

QByteArray crypt(const QByteArray &in, bool encrypt)
{
    DATA_BLOB input{DWORD(in.size()), reinterpret_cast<BYTE *>(const_cast<char *>(in.constData()))};
    DATA_BLOB entropy{DWORD(kEntropy.size()), reinterpret_cast<BYTE *>(const_cast<char *>(kEntropy.constData()))};
    DATA_BLOB output{0, nullptr};
    const BOOL ok = encrypt
        ? CryptProtectData(&input, L"Multitonic", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!ok)
        return {};
    QByteArray out(reinterpret_cast<const char *>(output.pbData), int(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return out;
}
#endif
} // namespace

bool available()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool isProtected(const QString &stored)
{
    return stored.startsWith(kPrefix);
}

QString protect(const QString &plain)
{
    if (plain.isEmpty())
        return {};
#ifdef Q_OS_WIN
    const QByteArray enc = crypt(plain.toUtf8(), true);
    if (!enc.isEmpty())
        return kPrefix + QString::fromLatin1(enc.toBase64());
#endif
    return plain;
}

QString unprotect(const QString &stored)
{
    if (!isProtected(stored))
        return stored;
#ifdef Q_OS_WIN
    const QByteArray raw = QByteArray::fromBase64(stored.mid(kPrefix.size()).toLatin1());
    const QByteArray dec = crypt(raw, false);
    return QString::fromUtf8(dec);
#else
    // Valeur chiffrée sur un autre système : illisible ici.
    return {};
#endif
}

QString read(const QString &key)
{
    QSettings st;
    const QString stored = st.value(key).toString();
    const QString plain = unprotect(stored);
    if (!plain.isEmpty() && !isProtected(stored) && available())
        st.setValue(key, protect(plain)); // migration d'une valeur enregistrée en clair
    return plain;
}

void write(const QString &key, const QString &value)
{
    QSettings st;
    if (value.isEmpty())
        st.remove(key);
    else
        st.setValue(key, protect(value));
}

void remove(const QString &key)
{
    QSettings().remove(key);
}

} // namespace mt::secrets
