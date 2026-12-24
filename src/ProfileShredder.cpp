#include "ProfileShredder.h"

#include "SecureMemory.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>

#include <io.h>
#include <windows.h>

// Size of the zero block used for overwriting in bytes
static const qint64 WIPE_BLOCK = 64 * 1024;

namespace ProfileShredder
{
/*
 * Overwrites, renames and deletes one file.
 *
 * Parameters:
 * - path: File to destroy.
 *
 * Returns: True when the file is gone.
 */
static bool shredFile(const QString &path)
{
    QFile file(path);
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

    if (file.open(QIODevice::ReadWrite))
    {
        const qint64 size = file.size();
        const QByteArray zeros(WIPE_BLOCK, '\0');
        qint64 written = 0;

        while (written < size)
        {
            const qint64 count = qMin(WIPE_BLOCK, size - written);

            if (file.write(zeros.constData(), count) != count)
            {
                break;
            }

            written += count;
        }

        file.flush();
        const intptr_t osHandle = _get_osfhandle(file.handle());

        if (osHandle != -1)
        {
            FlushFileBuffers(reinterpret_cast<HANDLE>(osHandle));
        }

        file.resize(0);
        file.close();
    }

    // A random name hides the original file name in the directory entry
    const QString renamed = QFileInfo(path).absolutePath() + QLatin1Char('/') + SecureMemory::randomToken(8);
    const QString target = QFile::rename(path, renamed) ? renamed : path;

    return QFile::remove(target);
}

/*
 * Returns: Root folder of all session profiles (%TEMP%\Vapr-sessions).
 */
QString sessionsRoot()
{
    return QDir::tempPath() + QStringLiteral("/Vapr-sessions");
}

/*
 * Shreds a folder and everything inside it.
 *
 * Parameters:
 * - path: Folder to destroy.
 *
 * Returns: Number of files that could not be removed (0 on success).
 */
int shredDirectory(const QString &path)
{
    QDir dir(path);

    if (path.isEmpty() || !dir.exists())
    {
        return 0;
    }

    int failures = 0;
    QDirIterator files(path, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);

    while (files.hasNext())
    {
        if (!shredFile(files.next()))
        {
            ++failures;
        }
    }

    if (failures == 0)
    {
        dir.removeRecursively();
    }

    return failures;
}

/*
 * Shreds the session profiles left behind by a crash or power loss.
 *
 * Returns: Number of leftover sessions found.
 */
int shredLeftovers()
{
    QDir root(sessionsRoot());

    if (!root.exists())
    {
        return 0;
    }

    const QStringList sessions = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);

    for (const QString &session : sessions)
    {
        shredDirectory(root.filePath(session));
    }

    return static_cast<int>(sessions.size());
}

/*
 * Shreds the folders older Vapr versions (Qt WebEngine) may have left (QtWebEngine under
 * the application data and cache locations). Off-the-record profiles keep
 * everything in memory; this removes anything Chromium still wrote.
 *
 * Returns: Number of files that could not be removed (0 on success).
 */
int shredEngineData()
{
    const QList<QStandardPaths::StandardLocation> locations =
    {
        QStandardPaths::AppDataLocation,
        QStandardPaths::AppLocalDataLocation,
        QStandardPaths::CacheLocation
    };

    QSet<QString> folders;

    for (const QStandardPaths::StandardLocation location : locations)
    {
        const QString base = QStandardPaths::writableLocation(location);

        if (!base.isEmpty())
        {
            folders.insert(base + QStringLiteral("/QtWebEngine"));
        }
    }

    int failures = 0;

    for (const QString &folder : std::as_const(folders))
    {
        failures += shredDirectory(folder);
    }

    return failures;
}
}
