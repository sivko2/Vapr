#pragma once

#include <QHostAddress>
#include <QObject>
#include <QTimer>

class InterceptorProxy;
class QTcpSocket;

// One engine connection through the interceptor proxy: parses the proxy
// request, applies the filter, resolves (DoH) or hands the name to SOCKS5,
// then tunnels TLS bytes in both directions. Buffers are zeroed when freed.
class ProxyConnection : public QObject
{
    Q_OBJECT

public:
    /*
     * Takes over an accepted socket.
     *
     * Parameters:
     * - socketDescriptor: Native socket from the engine.
     * - proxy_ptr: Owning proxy (also the QObject parent).
     */
    ProxyConnection(qintptr socketDescriptor, InterceptorProxy *proxy_ptr);

    /*
     * Wipes the buffers.
     */
    ~ProxyConnection() override;

    /*
     * Closes the connection immediately.
     */
    void abort();

private:
    // Connection state
    enum class State
    {
        ReadingRequest,    // Waiting for the proxy request header
        Resolving,         // DNS over HTTPS lookup running
        Connecting,        // Connecting to the server or SOCKS5 proxy
        WaitingForVpn,     // Waiting until the VPN tunnel exists
        SocksGreeting,     // Waiting for the SOCKS5 method reply
        SocksLogin,        // Waiting for the SOCKS5 login reply (VPN tunnel)
        SocksConnecting,   // Waiting for the SOCKS5 connect reply
        Tunneling,         // Relaying bytes
        Closing,           // Response sent, waiting for the engine to disconnect
        Closed             // Finished
    };

    /*
     * Handles data from the engine.
     */
    void onClientReadyRead();

    /*
     * Handles data from the server or SOCKS5 proxy.
     */
    void onUpstreamReadyRead();

    /*
     * Parses the proxy request once the header is complete.
     */
    void handleRequest();

    /*
     * Handles a CONNECT request (the only kind that is allowed through).
     *
     * Parameters:
     * - authority: host:port from the request line.
     */
    void handleConnect(const QString &authority);

    /*
     * Connects to the next resolved address of the server.
     */
    void connectNextAddress();

    /*
     * Starts the upstream connection for the active route.
     */
    void connectUpstream();

    /*
     * VPN route: goes on once the tunnel exists, or fails when there will be none.
     */
    void checkVpn();

    /*
     * Asks the SOCKS5 proxy for the connection to the server.
     */
    void sendSocksRequest();

    /*
     * Handles the SOCKS5 handshake replies.
     */
    void handleSocks();

    /*
     * Confirms the tunnel to the engine and starts relaying.
     */
    void tunnelEstablished();

    /*
     * Relays available bytes, honouring back-pressure.
     *
     * Parameters:
     * - from_ptr: Source socket.
     * - to_ptr: Destination socket.
     */
    void pump(QTcpSocket *from_ptr, QTcpSocket *to_ptr);

    /*
     * Strict TLS 1.3: holds back the first server bytes until the ServerHello
     * is complete, then lets the tunnel continue only for TLS 1.3.
     *
     * Returns: True when the tunnel may relay server bytes, false while
     *          waiting for more bytes or after the connection was closed.
     */
    bool checkServerHello();

    /*
     * Sends an HTTP response to the engine and closes afterwards.
     *
     * Parameters:
     * - status: Status line without the HTTP version ("403 Forbidden").
     * - title: Page title.
     * - message: Page text (HTML escaped by the caller).
     */
    void respond(const QByteArray &status, const QString &title, const QString &message);

    /*
     * Fails the connection with 502 and logs the reason.
     *
     * Parameters:
     * - reason: Error text.
     */
    void fail(const QString &reason);

    /*
     * Closes when both sides are disconnected.
     */
    void maybeFinish();

    /*
     * Releases both sockets and schedules deletion.
     */
    void close();

    // Owning proxy
    InterceptorProxy *m_proxy_ptr;
    // Socket from the engine
    QTcpSocket *m_client_ptr;
    // Socket to the server or SOCKS5 proxy
    QTcpSocket *m_upstream_ptr;
    // Current state
    State m_state;
    // Request header / SOCKS5 reply buffer
    QByteArray m_buffer;
    // Engine bytes received before the tunnel was ready
    QByteArray m_early;
    // Target host
    QString m_host;
    // Target port
    quint16 m_port;
    // True when the connection goes through a SOCKS5 proxy
    bool m_socks;
    // True when that proxy is the VPN tunnel
    bool m_vpn;
    // Host of the SOCKS5 proxy
    QString m_socksHost;
    // Port of the SOCKS5 proxy
    quint16 m_socksPort;
    // SOCKS5 login message (empty = no login)
    QByteArray m_socksLogin;
    // Resolved addresses
    QList<QHostAddress> m_addresses;
    // Address being tried
    int m_addressIndex;
    // True when the host is an analytics tracker that gets decoy cookies
    bool m_decoy;
    // True once the first engine bytes were verified to be TLS
    bool m_tlsVerified;
    // True once the server's TLS version was checked (or no check is needed)
    bool m_serverChecked;
    // First server bytes held back until the ServerHello is complete
    QByteArray m_serverHead;
    // Timeout for request, lookup and connect
    QTimer m_timer;
};
