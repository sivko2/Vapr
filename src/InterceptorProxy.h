#pragma once

#include <QTcpServer>

class DohResolver;
class EventLog;
class RequestFilter;
class Settings;
class VpnManager;

// Network interceptor: a local proxy on 127.0.0.1 that the Chromium engine is
// locked to. Every connection of the engine passes through it, so it can:
//  - enforce secure connections only (plain HTTP and non-TLS tunnels are dropped),
//  - block trackers, ads, crypto-miners, malware and engine telemetry before a
//    connection is even opened (declarative filter),
//  - resolve host names over DNS over HTTPS, or hand them to Tor / SOCKS5 / the VPN,
//  - log every decision to the in-memory event log.
class InterceptorProxy : public QTcpServer
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int port READ port NOTIFY runningChanged)
    Q_PROPERTY(int activeConnections READ activeConnections NOTIFY activeConnectionsChanged)

public:
    /*
     * Creates the proxy.
     *
     * Parameters:
     * - settings_ptr: User settings (route, resolver, decoys).
     * - filter_ptr: Request filter.
     * - resolver_ptr: DNS-over-HTTPS resolver.
     * - vpn_ptr: Built-in VPN.
     * - log_ptr: Event log.
     * - parent_ptr: Owning QObject.
     */
    InterceptorProxy(Settings *settings_ptr, RequestFilter *filter_ptr, DohResolver *resolver_ptr,
                     VpnManager *vpn_ptr, EventLog *log_ptr, QObject *parent_ptr = nullptr);

    /*
     * Starts listening on a random loopback port.
     *
     * Returns: True on success.
     */
    bool start();

    /*
     * Returns: True when listening.
     */
    bool running() const;

    /*
     * Returns: Listening port or 0.
     */
    int port() const;

    /*
     * Returns: Number of open connections.
     */
    int activeConnections() const;

    /*
     * Closes every connection (used when the route changes and when Vapr exits).
     */
    void closeAll();

    /*
     * Returns: User settings.
     */
    Settings *settings() const;

    /*
     * Returns: Request filter.
     */
    RequestFilter *filter() const;

    /*
     * Returns: DNS-over-HTTPS resolver.
     */
    DohResolver *resolver() const;

    /*
     * Returns: Built-in VPN.
     */
    VpnManager *vpn() const;

    /*
     * Returns: Event log.
     */
    EventLog *log() const;

signals:
    // Emitted when the listening state changes
    void runningChanged();
    // Emitted when the number of connections changes
    void activeConnectionsChanged();

protected:
    /*
     * Accepts a connection from the engine.
     *
     * Parameters:
     * - socketDescriptor: Native socket.
     */
    void incomingConnection(qintptr socketDescriptor) override;

private:
    /*
     * Applies the current network settings.
     */
    void applySettings();

    // User settings
    Settings *m_settings_ptr;
    // Request filter
    RequestFilter *m_filter_ptr;
    // DNS-over-HTTPS resolver
    DohResolver *m_resolver_ptr;
    // Built-in VPN
    VpnManager *m_vpn_ptr;
    // Event log
    EventLog *m_log_ptr;
    // Number of open connections
    int m_active;
};
