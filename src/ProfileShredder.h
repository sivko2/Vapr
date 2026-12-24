#pragma once

#include <QString>

// Destroys session profile folders: every file is overwritten with zeros,
// flushed to the device, truncated, renamed to a random name and deleted,
// so that file names and contents do not survive in the file system.
namespace ProfileShredder
{
    /*
     * Returns: Root folder of all session profiles (%TEMP%\Vapr-sessions).
     */
    QString sessionsRoot();

    /*
     * Shreds a folder and everything inside it.
     *
     * Parameters:
     * - path: Folder to destroy.
     *
     * Returns: Number of files that could not be removed (0 on success).
     */
    int shredDirectory(const QString &path);

    /*
     * Shreds the session profiles left behind by a crash or power loss.
     *
     * Returns: Number of leftover sessions found.
     */
    int shredLeftovers();

    /*
     * Shreds the folders older Vapr versions (Qt WebEngine) may have left (QtWebEngine under
     * the application data and cache locations). Off-the-record profiles keep
     * everything in memory; this removes anything Chromium still wrote.
     *
     * Returns: Number of files that could not be removed (0 on success).
     */
    int shredEngineData();
}
