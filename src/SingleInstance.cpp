#include "SingleInstance.h"

#include <QCryptographicHash>
#include <QLocalServer>
#include <QLocalSocket>

#include <windows.h>

// Message sent by a second start without an address
static const char *const ACTIVATE_MESSAGE = "activate";
// Prefix of the message sent by a second start with an address
static const char *const OPEN_PREFIX = "open\t";
// Command line switch and message that ask the running instance to exit
static const char *const QUIT_MESSAGE = "--quit";

/*
 * Creates the guard.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
SingleInstance::SingleInstance(QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_server_ptr(nullptr)
    , m_mutex_ptr(nullptr)
{
}

/*
 * Returns: Name of the local socket and mutex, unique per user.
 */
QString SingleInstance::key()
{
    const QByteArray user = qgetenv("USERDOMAIN") + '\\' + qgetenv("USERNAME");

    return QStringLiteral("Vapr-") + QString::fromLatin1(QCryptographicHash::hash(user, QCryptographicHash::Sha256).toHex().left(16));
}

/*
 * Becomes the running instance, or wakes up the one already running.
 *
 * Parameters:
 * - address: Address to hand to the running instance (may be empty).
 *
 * Returns: True when this process is the only instance and may continue.
 */
bool SingleInstance::claim(const QString &address)
{
    const QString name = key();
    const std::wstring mutexName = (QStringLiteral("Local\\") + name).toStdWString();
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    const DWORD error = GetLastError();

    // Access is denied when the running Vapr has administrator rights and this one has not
    if ((mutex != nullptr && error == ERROR_ALREADY_EXISTS) || (mutex == nullptr && error == ERROR_ACCESS_DENIED))
    {
        if (mutex != nullptr)
        {
            CloseHandle(mutex);
        }

        QLocalSocket socket;
        socket.connectToServer(name);

        if (socket.waitForConnected(1500))
        {
            QByteArray message = QByteArray(OPEN_PREFIX) + address.toUtf8();

            if (address.isEmpty())
            {
                message = ACTIVATE_MESSAGE;
            }
            else if (address == QLatin1String(QUIT_MESSAGE))
            {
                message = QUIT_MESSAGE;
            }

            socket.write(message);
            socket.waitForBytesWritten(1500);
            socket.disconnectFromServer();
        }

        return false;
    }

    m_mutex_ptr = mutex;
    QLocalServer::removeServer(name);
    m_server_ptr = new QLocalServer(this);
    m_server_ptr->setSocketOptions(QLocalServer::UserAccessOption);
    m_server_ptr->listen(name);

    connect(m_server_ptr, &QLocalServer::newConnection, this, [this]()
    {
        QLocalSocket *socket_ptr = m_server_ptr->nextPendingConnection();

        // The whole message is read when the other instance disconnects
        connect(socket_ptr, &QLocalSocket::disconnected, this, [this, socket_ptr]()
        {
            const QByteArray message = socket_ptr->readAll().left(8192);
            socket_ptr->deleteLater();

            if (message.startsWith(OPEN_PREFIX))
            {
                emit openRequested(QString::fromUtf8(message.mid(static_cast<int>(qstrlen(OPEN_PREFIX)))).trimmed());
            }
            else if (message == ACTIVATE_MESSAGE)
            {
                emit activateRequested();
            }
            else if (message == QUIT_MESSAGE)
            {
                emit quitRequested();
            }
        });
    });

    return true;
}
