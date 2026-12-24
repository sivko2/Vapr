#pragma once

#include <QObject>

class QLocalServer;

// Makes sure only one Vapr runs per user. A second start asks the running
// instance to show its main window and then exits.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    /*
     * Creates the guard.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit SingleInstance(QObject *parent_ptr = nullptr);

    /*
     * Becomes the running instance, or wakes up the one already running.
     *
     * Parameters:
     * - address: Address to hand to the running instance (may be empty).
     *
     * Returns: True when this process is the only instance and may continue.
     */
    bool claim(const QString &address);

signals:
    // Another start asked this instance to show itself
    void activateRequested();
    // Another start asked this instance to open an address in a new tab
    void openRequested(const QString &address);
    // Another start (installer, uninstaller) asked this instance to exit cleanly
    void quitRequested();

private:
    /*
     * Returns: Name of the local socket and mutex, unique per user.
     */
    static QString key();

    // Local socket server of the running instance
    QLocalServer *m_server_ptr;
    // Named mutex held while this instance runs
    void *m_mutex_ptr;
};
