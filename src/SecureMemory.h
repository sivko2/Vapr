#pragma once

#include <QByteArray>
#include <QString>

// Helpers that zero sensitive buffers before they are released, so session
// data cannot be recovered from freed heap memory or a RAM dump.
namespace SecureMemory
{
    /*
     * Zeroes the bytes of a buffer and clears it. Shared (implicitly copied)
     * buffers are only cleared, because their memory belongs to other owners too.
     *
     * Parameters:
     * - data: Buffer to wipe.
     */
    void wipe(QByteArray &data);

    /*
     * Zeroes the characters of a string and clears it.
     *
     * Parameters:
     * - text: String to wipe.
     */
    void wipe(QString &text);

    /*
     * Zeroes a raw memory range.
     *
     * Parameters:
     * - data_ptr: Start of the range.
     * - size: Number of bytes.
     */
    void wipe(void *data_ptr, size_t size);

    /*
     * Creates cryptographically random bytes.
     *
     * Parameters:
     * - count: Number of bytes.
     *
     * Returns: Random bytes.
     */
    QByteArray randomBytes(int count);

    /*
     * Creates a random hexadecimal token.
     *
     * Parameters:
     * - byteCount: Number of random bytes (token has twice as many characters).
     *
     * Returns: Lower-case hexadecimal token.
     */
    QString randomToken(int byteCount);
}
