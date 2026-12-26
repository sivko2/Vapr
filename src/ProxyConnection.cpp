#include "ProxyConnection.h"

#include "DohResolver.h"
#include "EventLog.h"
#include "InterceptorProxy.h"
#include "RequestFilter.h"
#include "SecureMemory.h"
#include "Settings.h"
#include "VpnManager.h"

#include <QNetworkProxy>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QUrl>

// Largest accepted proxy request header in bytes
static const int MAX_HEADER = 32 * 1024;
// Size of one relayed chunk in bytes
static const qint64 CHUNK = 64 * 1024;
// Back-pressure limit for unsent bytes in bytes
static const qint64 MAX_PENDING = 1024 * 1024;
// Read buffer of each socket in bytes (lets TCP flow control work)
static const qint64 READ_BUFFER = 256 * 1024;
// Time allowed for request, lookup and connect in milliseconds
static const int SETUP_TIMEOUT_MS = 20000;
// First byte of a TLS handshake record
static const char TLS_HANDSHAKE = 0x16;
// Handshake message type of a ServerHello
static const int TLS_SERVER_HELLO = 0x02;
// Extension type "supported_versions" (carries the TLS 1.3 version in a ServerHello)
static const int TLS_EXT_SUPPORTED_VERSIONS = 0x002b;
// Largest TLS record that is held back while waiting for the ServerHello in bytes
static const int TLS_MAX_RECORD = 5 + 16384 + 2048;

// Result of inspecting the first server bytes of a tunnel
enum class ServerHelloVerdict
{
    Incomplete,   // More bytes are needed
    Tls13,        // The server chose TLS 1.3
    Refused       // Older TLS, no ServerHello or malformed data
};

/*
 * Reads the TLS version chosen by the server from its ServerHello.
 *
 * Parameters:
 * - data: First bytes the server sent in the tunnel.
 *
 * Returns: Verdict for strict TLS 1.3.
 */
static ServerHelloVerdict inspectServerHello(const QByteArray &data)
{
    if (data.size() < 5)
    {
        return ServerHelloVerdict::Incomplete;
    }

    const uchar *bytes_ptr = reinterpret_cast<const uchar *>(data.constData());

    if (bytes_ptr[0] != static_cast<uchar>(TLS_HANDSHAKE))
    {
        return ServerHelloVerdict::Refused;
    }

    const int recordEnd = 5 + ((bytes_ptr[3] << 8) | bytes_ptr[4]);

    if (data.size() < recordEnd)
    {
        return ServerHelloVerdict::Incomplete;
    }

    int pos = 5;

    if (recordEnd - pos < 4 || bytes_ptr[pos] != TLS_SERVER_HELLO)
    {
        return ServerHelloVerdict::Refused;
    }

    const int helloEnd = pos + 4 + ((bytes_ptr[pos + 1] << 16) | (bytes_ptr[pos + 2] << 8) | bytes_ptr[pos + 3]);

    // A ServerHello split over several records is refused (fails closed)
    if (helloEnd > recordEnd)
    {
        return ServerHelloVerdict::Refused;
    }

    // Skip header, legacy version and random
    pos += 4 + 2 + 32;

    if (pos + 1 > helloEnd)
    {
        return ServerHelloVerdict::Refused;
    }

    // Skip session id, cipher suite and compression method
    pos += 1 + bytes_ptr[pos] + 2 + 1;

    // No extensions: TLS 1.2 or older
    if (pos + 2 > helloEnd)
    {
        return ServerHelloVerdict::Refused;
    }

    const int extensionsEnd = pos + 2 + ((bytes_ptr[pos] << 8) | bytes_ptr[pos + 1]);
    pos += 2;

    if (extensionsEnd > helloEnd)
    {
        return ServerHelloVerdict::Refused;
    }

    while (pos + 4 <= extensionsEnd)
    {
        const int type = (bytes_ptr[pos] << 8) | bytes_ptr[pos + 1];
        const int length = (bytes_ptr[pos + 2] << 8) | bytes_ptr[pos + 3];
        pos += 4;

        if (pos + length > extensionsEnd)
        {
            return ServerHelloVerdict::Refused;
        }

        if (type == TLS_EXT_SUPPORTED_VERSIONS && length == 2 && bytes_ptr[pos] == 0x03 && bytes_ptr[pos + 1] == 0x04)
        {
            return ServerHelloVerdict::Tls13;
        }

        pos += length;
    }

    return ServerHelloVerdict::Refused;
}

/*
 * Returns: True when the address must never be reached through the proxy.
 *
 * Parameters:
 * - address: Address to check.
 */
static bool isForbiddenAddress(const QHostAddress &address)
{
    return address.isLoopback() || address.isNull() || address == QHostAddress::AnyIPv4 ||
           address == QHostAddress::AnyIPv6 || address.isMulticast();
}

/*
 * Takes over an accepted socket.
 *
 * Parameters:
 * - socketDescriptor: Native socket from the engine.
 * - proxy_ptr: Owning proxy (also the QObject parent).
 */
ProxyConnection::ProxyConnection(qintptr socketDescriptor, InterceptorProxy *proxy_ptr)
    : QObject(proxy_ptr)
    , m_proxy_ptr(proxy_ptr)
    , m_client_ptr(new QTcpSocket(this))
    , m_upstream_ptr(nullptr)
    , m_state(State::ReadingRequest)
    , m_port(0)
    , m_socks(false)
    , m_vpn(false)
    , m_socksPort(0)
    , m_addressIndex(0)
    , m_decoy(false)
    , m_tlsVerified(false)
    , m_serverChecked(false)
{
    m_client_ptr->setSocketDescriptor(socketDescriptor);
    m_client_ptr->setReadBufferSize(READ_BUFFER);

    connect(m_client_ptr, &QTcpSocket::readyRead, this, &ProxyConnection::onClientReadyRead);
    connect(m_client_ptr, &QTcpSocket::disconnected, this, [this]()
    {
        if (m_state == State::Tunneling && m_upstream_ptr != nullptr)
        {
            pump(m_client_ptr, m_upstream_ptr);
            m_upstream_ptr->disconnectFromHost();
            maybeFinish();

            return;
        }

        close();
    });
    connect(m_client_ptr, &QTcpSocket::bytesWritten, this, [this]()
    {
        if (m_state == State::Tunneling)
        {
            pump(m_upstream_ptr, m_client_ptr);
        }
    });

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]()
    {
        if (m_state == State::ReadingRequest)
        {
            close();

            return;
        }

        fail(tr("timed out"));
    });
    m_timer.start(SETUP_TIMEOUT_MS);
}

/*
 * Wipes the buffers.
 */
ProxyConnection::~ProxyConnection()
{
    SecureMemory::wipe(m_buffer);
    SecureMemory::wipe(m_early);
    SecureMemory::wipe(m_socksLogin);
}

/*
 * Closes the connection immediately.
 */
void ProxyConnection::abort()
{
    close();
}

/*
 * Handles data from the engine.
 */
void ProxyConnection::onClientReadyRead()
{
    switch (m_state)
    {
    case State::ReadingRequest:
        m_buffer.append(m_client_ptr->readAll());

        if (m_buffer.contains("\r\n\r\n"))
        {
            handleRequest();
        }
        else if (m_buffer.size() > MAX_HEADER)
        {
            respond("431 Request Header Fields Too Large", tr("Request too large"), tr("The request was rejected."));
        }

        break;

    case State::Tunneling:
        pump(m_client_ptr, m_upstream_ptr);
        break;

    case State::Closing:
    case State::Closed:
        m_client_ptr->readAll();
        break;

    default:
        // Bytes that arrive before the tunnel exists are kept until it does
        m_early.append(m_client_ptr->readAll());
        break;
    }
}

/*
 * Handles data from the server or SOCKS5 proxy.
 */
void ProxyConnection::onUpstreamReadyRead()
{
    if (m_state == State::SocksGreeting || m_state == State::SocksLogin || m_state == State::SocksConnecting)
    {
        handleSocks();

        return;
    }

    if (m_state == State::Tunneling)
    {
        pump(m_upstream_ptr, m_client_ptr);
    }
}

/*
 * Parses the proxy request once the header is complete.
 */
void ProxyConnection::handleRequest()
{
    const qsizetype end = m_buffer.indexOf("\r\n\r\n");
    const QByteArray requestLine = m_buffer.left(m_buffer.indexOf("\r\n"));
    m_early = m_buffer.mid(end + 4);
    SecureMemory::wipe(m_buffer);

    const QList<QByteArray> parts = requestLine.split(' ');

    if (parts.size() != 3)
    {
        respond("400 Bad Request", tr("Bad request"), tr("The request was malformed."));

        return;
    }

    const QByteArray method = parts.at(0).toUpper();
    const QString target = QString::fromLatin1(parts.at(1));

    if (method == "CONNECT")
    {
        handleConnect(target);

        return;
    }

    // Anything but CONNECT is an unencrypted request: secure connections only
    const QUrl url(target);
    const QString host = url.host().toLower();
    m_proxy_ptr->log()->append(QStringLiteral("insecure"), host,
                               tr("Plain HTTP %1 dropped (secure connections only)").arg(QString::fromLatin1(method)));
    respond("403 Forbidden", tr("Insecure connection blocked"),
            tr("Vapr only allows secure (HTTPS) connections. The unencrypted request to <b>%1</b> was blocked "
               "before it left your computer.").arg(host.toHtmlEscaped()));
}

/*
 * Handles a CONNECT request (the only kind that is allowed through).
 *
 * Parameters:
 * - authority: host:port from the request line.
 */
void ProxyConnection::handleConnect(const QString &authority)
{
    QString host;
    QString portText;

    if (authority.startsWith(QLatin1Char('[')))
    {
        const qsizetype close = authority.indexOf(QStringLiteral("]:"));
        host = authority.mid(1, close - 1);
        portText = authority.mid(close + 2);
    }
    else
    {
        const qsizetype colon = authority.lastIndexOf(QLatin1Char(':'));
        host = authority.left(colon);
        portText = authority.mid(colon + 1);
    }

    bool portOk = false;
    const uint port = portText.toUInt(&portOk);
    m_host = host.toLower();
    m_port = static_cast<quint16>(port);

    static const QRegularExpression validName(QStringLiteral("^[a-z0-9]([a-z0-9._-]{0,251}[a-z0-9])?$"));
    const QHostAddress literal(m_host);

    if (!portOk || port == 0 || port > 65535 || (literal.isNull() && !validName.match(m_host).hasMatch()))
    {
        respond("400 Bad Request", tr("Bad request"), tr("The address was malformed."));

        return;
    }

    const QString target = QStringLiteral("%1:%2").arg(m_host).arg(m_port);

    if (m_host == QLatin1String("localhost") || m_host.endsWith(QLatin1String(".localhost")) ||
        (!literal.isNull() && isForbiddenAddress(literal)))
    {
        m_proxy_ptr->log()->append(QStringLiteral("blocked"), target, tr("Local address (protects local services)"));
        respond("403 Forbidden", tr("Blocked"), tr("Local addresses cannot be opened."));

        return;
    }

    const FilterVerdict verdict = m_proxy_ptr->filter()->classify(m_host, m_proxy_ptr->settings()->useDecoys());

    if (verdict.block)
    {
        m_proxy_ptr->log()->append(QStringLiteral("blocked"), target, tr("%1 (rule %2)").arg(verdict.category, verdict.rule));
        respond("403 Forbidden", tr("Blocked"), tr("Blocked by the Vapr request filter."));

        return;
    }

    m_decoy = verdict.decoy;

    // The route is chosen once: a connection never changes it half way
    m_socks = m_proxy_ptr->settings()->useSocks();
    m_vpn = m_proxy_ptr->settings()->useVpn();
    m_socksHost = m_proxy_ptr->settings()->upstreamHost();
    m_socksPort = m_proxy_ptr->settings()->upstreamPort();

    if (m_vpn)
    {
        m_state = State::WaitingForVpn;
        connect(m_proxy_ptr->vpn(), &VpnManager::stateChanged, this, &ProxyConnection::checkVpn);
        checkVpn();

        return;
    }

    if (m_socks || !literal.isNull())
    {
        if (!literal.isNull())
        {
            m_addresses = { literal };
        }

        connectUpstream();

        return;
    }

    m_state = State::Resolving;

    m_proxy_ptr->resolver()->resolve(m_host, this, [this, target](const QList<QHostAddress> &addresses, const QString &error)
    {
        if (m_state != State::Resolving)
        {
            return;
        }

        for (const QHostAddress &address : addresses)
        {
            if (!isForbiddenAddress(address))
            {
                m_addresses.append(address);
            }
        }

        if (m_addresses.isEmpty())
        {
            if (!addresses.isEmpty())
            {
                m_proxy_ptr->log()->append(QStringLiteral("blocked"), target, tr("Name resolves to a local address (DNS rebinding)"));
                respond("403 Forbidden", tr("Blocked"), tr("The name resolves to a local address."));

                return;
            }

            fail(tr("DNS over HTTPS: %1").arg(error));

            return;
        }

        connectUpstream();
    });
}

/*
 * Starts the upstream connection for the active route.
 */
void ProxyConnection::connectUpstream()
{
    m_state = State::Connecting;
    m_upstream_ptr = new QTcpSocket(this);
    m_upstream_ptr->setProxy(QNetworkProxy::NoProxy);
    m_upstream_ptr->setReadBufferSize(READ_BUFFER);

    connect(m_upstream_ptr, &QTcpSocket::readyRead, this, &ProxyConnection::onUpstreamReadyRead);
    connect(m_upstream_ptr, &QTcpSocket::bytesWritten, this, [this]()
    {
        if (m_state == State::Tunneling)
        {
            pump(m_client_ptr, m_upstream_ptr);
        }
    });
    connect(m_upstream_ptr, &QTcpSocket::disconnected, this, [this]()
    {
        if (m_state == State::Tunneling)
        {
            pump(m_upstream_ptr, m_client_ptr);
            m_client_ptr->disconnectFromHost();
            maybeFinish();

            return;
        }

        if (m_state != State::Connecting)
        {
            fail(tr("connection closed by the server"));
        }
    });

    if (m_socks)
    {
        connect(m_upstream_ptr, &QTcpSocket::connected, this, [this]()
        {
            m_state = State::SocksGreeting;
            // Version 5, one method: no authentication, or user name and password for the VPN tunnel
            m_upstream_ptr->write(m_socksLogin.isEmpty() ? QByteArray("\x05\x01\x00", 3) : QByteArray("\x05\x01\x02", 3));
        });
        connect(m_upstream_ptr, &QTcpSocket::errorOccurred, this, [this]()
        {
            if (m_state != State::Tunneling && m_state != State::Closed)
            {
                fail(tr("SOCKS5 proxy %1:%2 not reachable (%3)")
                         .arg(m_socksHost)
                         .arg(m_socksPort)
                         .arg(m_upstream_ptr->errorString()));
            }
        });
        m_upstream_ptr->connectToHost(m_socksHost, m_socksPort);

        return;
    }

    connect(m_upstream_ptr, &QTcpSocket::connected, this, &ProxyConnection::tunnelEstablished);
    connect(m_upstream_ptr, &QTcpSocket::errorOccurred, this, [this]()
    {
        if (m_state != State::Connecting)
        {
            return;
        }

        ++m_addressIndex;
        QTimer::singleShot(0, this, &ProxyConnection::connectNextAddress);
    });
    m_addressIndex = 0;
    connectNextAddress();
}

/*
 * Connects to the next resolved address of the server.
 */
void ProxyConnection::connectNextAddress()
{
    if (m_state != State::Connecting)
    {
        return;
    }

    if (m_addressIndex >= m_addresses.size())
    {
        fail(tr("server not reachable"));

        return;
    }

    m_upstream_ptr->abort();
    m_upstream_ptr->connectToHost(m_addresses.at(m_addressIndex), m_port);
}

/*
 * VPN route: goes on once the tunnel exists, or fails when there will be none.
 */
void ProxyConnection::checkVpn()
{
    if (m_state != State::WaitingForVpn)
    {
        return;
    }

    VpnManager *vpn_ptr = m_proxy_ptr->vpn();

    if (vpn_ptr->port() != 0)
    {
        m_socksPort = vpn_ptr->port();
        m_socksLogin = vpn_ptr->socksLogin();
        connectUpstream();

        return;
    }

    // While the server is looked up the connection waits (until the timeout)
    if (vpn_ptr->state() != VpnManager::State::Resolving)
    {
        fail(vpn_ptr->statusText());
    }
}

/*
 * Asks the SOCKS5 proxy for the connection to the server.
 */
void ProxyConnection::sendSocksRequest()
{
    // CONNECT request with the name: DNS is resolved remotely (e.g. by Tor)
    QByteArray request("\x05\x01\x00", 3);
    const QHostAddress literal(m_host);

    if (literal.protocol() == QAbstractSocket::IPv4Protocol)
    {
        const quint32 ip = literal.toIPv4Address();
        request.append('\x01');
        request.append(static_cast<char>(ip >> 24));
        request.append(static_cast<char>((ip >> 16) & 0xFF));
        request.append(static_cast<char>((ip >> 8) & 0xFF));
        request.append(static_cast<char>(ip & 0xFF));
    }
    else if (literal.protocol() == QAbstractSocket::IPv6Protocol)
    {
        const Q_IPV6ADDR ip = literal.toIPv6Address();
        request.append('\x04');
        request.append(reinterpret_cast<const char *>(ip.c), 16);
    }
    else
    {
        const QByteArray name = QUrl::toAce(m_host);
        request.append('\x03');
        request.append(static_cast<char>(name.size()));
        request.append(name);
    }

    request.append(static_cast<char>(m_port >> 8));
    request.append(static_cast<char>(m_port & 0xFF));
    m_upstream_ptr->write(request);
    SecureMemory::wipe(request);
    m_state = State::SocksConnecting;
}

/*
 * Handles the SOCKS5 handshake replies.
 */
void ProxyConnection::handleSocks()
{
    m_buffer.append(m_upstream_ptr->readAll());

    if (m_state == State::SocksGreeting)
    {
        if (m_buffer.size() < 2)
        {
            return;
        }

        const char method = m_socksLogin.isEmpty() ? '\x00' : '\x02';

        if (m_buffer.at(0) != 0x05 || m_buffer.at(1) != method)
        {
            fail(tr("SOCKS5 proxy requires an unsupported authentication"));

            return;
        }

        m_buffer.remove(0, 2);

        if (!m_socksLogin.isEmpty())
        {
            m_upstream_ptr->write(m_socksLogin);
            SecureMemory::wipe(m_socksLogin);
            m_state = State::SocksLogin;

            return;
        }

        sendSocksRequest();
    }

    if (m_state == State::SocksLogin)
    {
        if (m_buffer.size() < 2)
        {
            return;
        }

        if (m_buffer.at(1) != 0x00)
        {
            fail(tr("SOCKS5 proxy refused the login"));

            return;
        }

        m_buffer.remove(0, 2);
        sendSocksRequest();
    }

    if (m_state != State::SocksConnecting || m_buffer.size() < 5)
    {
        return;
    }

    if (m_buffer.at(0) != 0x05)
    {
        fail(tr("invalid SOCKS5 reply"));

        return;
    }

    const int reply = static_cast<quint8>(m_buffer.at(1));
    const int addressType = static_cast<quint8>(m_buffer.at(3));
    int addressLength = 0;

    if (addressType == 0x01)
    {
        addressLength = 4;
    }
    else if (addressType == 0x04)
    {
        addressLength = 16;
    }
    else
    {
        addressLength = 1 + static_cast<quint8>(m_buffer.at(4));
    }

    const int total = 4 + addressLength + 2;

    if (m_buffer.size() < total)
    {
        return;
    }

    if (reply != 0x00)
    {
        static const char *const reasons[] =
        {
            "succeeded", "general failure", "not allowed by ruleset", "network unreachable",
            "host unreachable", "connection refused", "TTL expired", "command not supported",
            "address type not supported"
        };
        const QString reason = reply < 9 ? QString::fromLatin1(reasons[reply]) : QString::number(reply);

        if (m_vpn && !m_proxy_ptr->vpn()->connected())
        {
            fail(m_proxy_ptr->vpn()->statusText());

            return;
        }

        fail(m_vpn ? tr("VPN: %1").arg(reason) : tr("SOCKS5: %1").arg(reason));

        return;
    }

    m_buffer.remove(0, total);
    tunnelEstablished();
}

/*
 * Confirms the tunnel to the engine and starts relaying.
 */
void ProxyConnection::tunnelEstablished()
{
    m_timer.stop();
    m_state = State::Tunneling;
    m_client_ptr->write("HTTP/1.1 200 Connection established\r\n\r\n");

    // Server bytes that arrived together with the SOCKS5 reply (checked like any other server bytes)
    if (!m_buffer.isEmpty())
    {
        m_serverHead.append(m_buffer);
        SecureMemory::wipe(m_buffer);
    }

    QString detail = tr("via VPN");

    if (!m_vpn)
    {
        detail = m_socks ? tr("via SOCKS5") : tr("via %1").arg(m_upstream_ptr->peerAddress().toString());
    }

    if (m_decoy)
    {
        detail += tr(", analytics: receives decoy cookies only");
    }

    m_proxy_ptr->log()->append(QStringLiteral("allowed"), QStringLiteral("%1:%2").arg(m_host).arg(m_port), detail);

    if (!m_early.isEmpty())
    {
        if (m_early.at(0) != TLS_HANDSHAKE)
        {
            m_proxy_ptr->log()->append(QStringLiteral("insecure"), m_host, tr("Non-TLS data in tunnel dropped"));
            close();

            return;
        }

        m_tlsVerified = true;
        m_upstream_ptr->write(m_early);
        SecureMemory::wipe(m_early);
    }

    pump(m_client_ptr, m_upstream_ptr);
    pump(m_upstream_ptr, m_client_ptr);
}

/*
 * Relays available bytes, honouring back-pressure.
 *
 * Parameters:
 * - from_ptr: Source socket.
 * - to_ptr: Destination socket.
 */
void ProxyConnection::pump(QTcpSocket *from_ptr, QTcpSocket *to_ptr)
{
    if (from_ptr == nullptr || to_ptr == nullptr || m_state != State::Tunneling)
    {
        return;
    }

    // Secure connections only: the first bytes of the engine must start a TLS handshake
    if (from_ptr == m_client_ptr && !m_tlsVerified && from_ptr->bytesAvailable() > 0)
    {
        char first = 0;
        from_ptr->peek(&first, 1);

        if (first != TLS_HANDSHAKE)
        {
            m_proxy_ptr->log()->append(QStringLiteral("insecure"), m_host, tr("Non-TLS data in tunnel dropped"));
            close();

            return;
        }

        m_tlsVerified = true;
    }

    // Strict TLS 1.3: the server's first bytes are held back until its TLS version is known
    if (from_ptr == m_upstream_ptr && !m_serverChecked && !checkServerHello())
    {
        return;
    }

    while (from_ptr->bytesAvailable() > 0 && to_ptr->bytesToWrite() < MAX_PENDING)
    {
        QByteArray chunk = from_ptr->read(CHUNK);
        to_ptr->write(chunk);
        SecureMemory::wipe(chunk);
    }
}

/*
 * Strict TLS 1.3: holds back the first server bytes until the ServerHello
 * is complete, then lets the tunnel continue only for TLS 1.3.
 *
 * Returns: True when the tunnel may relay server bytes, false while
 *          waiting for more bytes or after the connection was closed.
 */
bool ProxyConnection::checkServerHello()
{
    if (!m_proxy_ptr->settings()->strictTls13())
    {
        m_serverChecked = true;
    }
    else
    {
        m_serverHead.append(m_upstream_ptr->readAll());
        const ServerHelloVerdict verdict = inspectServerHello(m_serverHead);

        if (verdict == ServerHelloVerdict::Incomplete && m_serverHead.size() < TLS_MAX_RECORD)
        {
            return false;
        }

        if (verdict != ServerHelloVerdict::Tls13)
        {
            m_proxy_ptr->log()->append(QStringLiteral("insecure"), m_host,
                                       tr("Server does not use TLS 1.3, connection refused (strict TLS 1.3 only)"));
            close();

            return false;
        }

        m_serverChecked = true;
    }

    // Bytes held back so far go out first
    if (!m_serverHead.isEmpty())
    {
        m_client_ptr->write(m_serverHead);
        SecureMemory::wipe(m_serverHead);
    }

    return true;
}

/*
 * Sends an HTTP response to the engine and closes afterwards.
 *
 * Parameters:
 * - status: Status line without the HTTP version ("403 Forbidden").
 * - title: Page title.
 * - message: Page text (HTML escaped by the caller).
 */
void ProxyConnection::respond(const QByteArray &status, const QString &title, const QString &message)
{
    if (m_state == State::Closing || m_state == State::Closed)
    {
        return;
    }

    m_timer.stop();
    m_state = State::Closing;

    const QByteArray body = QStringLiteral(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Vapr - %1</title>"
        "<style>body{font-family:system-ui,sans-serif;background:#141a2e;color:#e8ecf6;display:flex;"
        "align-items:center;justify-content:center;height:100vh;margin:0}"
        "div{max-width:560px;padding:32px;border-radius:16px;background:#1d2540}"
        "h1{font-size:22px;color:#7ff3e6;margin-top:0}p{line-height:1.5}</style></head>"
        "<body><div><h1>%1</h1><p>%2</p><p style=\"opacity:.6\">Vapr network interceptor</p></div></body></html>")
        .arg(title.toHtmlEscaped(), message).toUtf8();

    QByteArray response = "HTTP/1.1 " + status + "\r\n"
                          "Content-Type: text/html; charset=utf-8\r\n"
                          "Cache-Control: no-store\r\n"
                          "Connection: close\r\n"
                          "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    m_client_ptr->write(response);
    m_client_ptr->disconnectFromHost();

    if (m_upstream_ptr != nullptr)
    {
        m_upstream_ptr->abort();
    }
}

/*
 * Fails the connection with 502 and logs the reason.
 *
 * Parameters:
 * - reason: Error text.
 */
void ProxyConnection::fail(const QString &reason)
{
    if (m_state == State::Closing || m_state == State::Closed)
    {
        return;
    }

    if (m_state == State::Tunneling)
    {
        close();

        return;
    }

    m_proxy_ptr->log()->append(QStringLiteral("error"), QStringLiteral("%1:%2").arg(m_host).arg(m_port), reason);
    respond("502 Bad Gateway", tr("Connection failed"), reason.toHtmlEscaped());
}

/*
 * Closes when both sides are disconnected.
 */
void ProxyConnection::maybeFinish()
{
    const bool clientDone = m_client_ptr->state() == QAbstractSocket::UnconnectedState;
    const bool upstreamDone = m_upstream_ptr == nullptr || m_upstream_ptr->state() == QAbstractSocket::UnconnectedState;

    if (clientDone && upstreamDone)
    {
        close();
    }
}

/*
 * Releases both sockets and schedules deletion.
 */
void ProxyConnection::close()
{
    if (m_state == State::Closed)
    {
        return;
    }

    m_state = State::Closed;
    m_timer.stop();
    m_client_ptr->disconnect(this);
    m_client_ptr->abort();

    if (m_upstream_ptr != nullptr)
    {
        m_upstream_ptr->disconnect(this);
        m_upstream_ptr->abort();
    }

    SecureMemory::wipe(m_buffer);
    SecureMemory::wipe(m_early);
    SecureMemory::wipe(m_serverHead);
    deleteLater();
}
