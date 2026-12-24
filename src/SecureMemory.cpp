#include "SecureMemory.h"

#include <QRandomGenerator>

#include <windows.h>

namespace SecureMemory
{
/*
 * Zeroes a raw memory range.
 *
 * Parameters:
 * - data_ptr: Start of the range.
 * - size: Number of bytes.
 */
void wipe(void *data_ptr, size_t size)
{
    if (data_ptr != nullptr && size > 0)
    {
        SecureZeroMemory(data_ptr, size);
    }
}

/*
 * Zeroes the bytes of a buffer and clears it. Shared (implicitly copied)
 * buffers are only cleared, because their memory belongs to other owners too.
 *
 * Parameters:
 * - data: Buffer to wipe.
 */
void wipe(QByteArray &data)
{
    if (data.isDetached() && !data.isEmpty())
    {
        wipe(data.data(), static_cast<size_t>(data.size()));
    }

    data.clear();
}

/*
 * Zeroes the characters of a string and clears it.
 *
 * Parameters:
 * - text: String to wipe.
 */
void wipe(QString &text)
{
    if (text.isDetached() && !text.isEmpty())
    {
        wipe(text.data(), static_cast<size_t>(text.size()) * sizeof(QChar));
    }

    text.clear();
}

/*
 * Creates cryptographically random bytes.
 *
 * Parameters:
 * - count: Number of bytes.
 *
 * Returns: Random bytes.
 */
QByteArray randomBytes(int count)
{
    QByteArray bytes(count, '\0');
    QRandomGenerator *generator_ptr = QRandomGenerator::system();

    for (int i = 0; i < count; ++i)
    {
        bytes[i] = static_cast<char>(generator_ptr->bounded(256));
    }

    return bytes;
}

/*
 * Creates a random hexadecimal token.
 *
 * Parameters:
 * - byteCount: Number of random bytes (token has twice as many characters).
 *
 * Returns: Lower-case hexadecimal token.
 */
QString randomToken(int byteCount)
{
    QByteArray bytes = randomBytes(byteCount);
    const QString token = QString::fromLatin1(bytes.toHex());
    wipe(bytes);

    return token;
}
}
