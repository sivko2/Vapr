#pragma once

#include <QByteArray>

// Encryption for the Windows account (DPAPI): only the same account on this
// computer can decrypt the data. Used for everything private Vapr keeps
// (bookmarks and VPN profiles).
namespace AccountCrypto
{
    /*
     * Encrypts data.
     *
     * Parameters:
     * - plain: Data to encrypt.
     *
     * Returns: Encrypted data, or an empty array on failure.
     */
    QByteArray encrypt(const QByteArray &plain);

    /*
     * Decrypts data.
     *
     * Parameters:
     * - encrypted: Data from encrypt.
     *
     * Returns: The original data, or an empty array on failure.
     */
    QByteArray decrypt(const QByteArray &encrypted);
}
