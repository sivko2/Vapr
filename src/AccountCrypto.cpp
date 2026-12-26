#include "AccountCrypto.h"

#include <windows.h>
#include <wincrypt.h>

/*
 * Encrypts or decrypts data for the Windows account (DPAPI).
 *
 * Parameters:
 * - input: Data to convert.
 * - encrypt: True to encrypt, false to decrypt.
 *
 * Returns: The converted data, or an empty array on failure.
 */
static QByteArray protect(const QByteArray &input, bool encrypt)
{
    DATA_BLOB source;
    source.cbData = static_cast<DWORD>(input.size());
    source.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(input.constData()));
    DATA_BLOB target = { 0, nullptr };
    BOOL done = FALSE;

    if (encrypt)
    {
        done = CryptProtectData(&source, L"Vapr", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &target);
    }
    else
    {
        done = CryptUnprotectData(&source, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &target);
    }

    if (!done)
    {
        return QByteArray();
    }

    const QByteArray output(reinterpret_cast<const char *>(target.pbData), static_cast<qsizetype>(target.cbData));
    SecureZeroMemory(target.pbData, target.cbData);
    LocalFree(target.pbData);

    return output;
}

/*
 * Encrypts data.
 *
 * Parameters:
 * - plain: Data to encrypt.
 *
 * Returns: Encrypted data, or an empty array on failure.
 */
QByteArray AccountCrypto::encrypt(const QByteArray &plain)
{
    return protect(plain, true);
}

/*
 * Decrypts data.
 *
 * Parameters:
 * - encrypted: Data from encrypt.
 *
 * Returns: The original data, or an empty array on failure.
 */
QByteArray AccountCrypto::decrypt(const QByteArray &encrypted)
{
    return protect(encrypted, false);
}
