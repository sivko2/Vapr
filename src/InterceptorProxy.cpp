#include "InterceptorProxy.h"

#include "DohResolver.h"
#include "EventLog.h"
#include "ProxyConnection.h"
#include "Settings.h"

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
InterceptorProxy::InterceptorProxy(Settings *settings_ptr, RequestFilter *filter_ptr, DohResolver *resolver_ptr,
                                   VpnManager *vpn_ptr, EventLog *log_ptr, QObject *parent_ptr)
    : QTcpServer(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_filter_ptr(filter_ptr)
    , m_resolver_ptr(resolver_ptr)
    , m_vpn_ptr(vpn_ptr)
    , m_log_ptr(log_ptr)
    , m_active(0)
{
    // Settings changes propagate to the running proxy at once
    connect(m_settings_ptr, &Settings::networkChanged, this, &InterceptorProxy::applySettings);
    // Open connections must not go on over the old route, e.g. past a VPN that was just switched on
    connect(m_settings_ptr, &Settings::routeChanged, this, &InterceptorProxy::closeAll);
    applySettings();
}

/*
 * Starts listening on a random loopback port.
 *
 * Returns: True on success.
 */
bool InterceptorProxy::start()
{
    if (isListening())
    {
        return true;
    }

    const bool ok = listen(QHostAddress::LocalHost, 0);

    if (ok)
    {
        m_log_ptr->append(QStringLiteral("session"), QStringLiteral("127.0.0.1:%1").arg(serverPort()),
                          tr("Network interceptor listening"));
    }
    else
    {
        m_log_ptr->append(QStringLiteral("error"), QString(), tr("Interceptor could not start: %1").arg(errorString()));
    }

    emit runningChanged();

    return ok;
}

/*
 * Returns: True when listening.
 */
bool InterceptorProxy::running() const
{
    return isListening();
}

/*
 * Returns: Listening port or 0.
 */
int InterceptorProxy::port() const
{
    return isListening() ? serverPort() : 0;
}

/*
 * Returns: Number of open connections.
 */
int InterceptorProxy::activeConnections() const
{
    return m_active;
}

/*
 * Closes every connection (used when the route changes and when Vapr exits).
 */
void InterceptorProxy::closeAll()
{
    const QList<ProxyConnection *> connections = findChildren<ProxyConnection *>(Qt::FindDirectChildrenOnly);

    for (ProxyConnection *connection_ptr : connections)
    {
        connection_ptr->abort();
    }
}

/*
 * Returns: User settings.
 */
Settings *InterceptorProxy::settings() const
{
    return m_settings_ptr;
}

/*
 * Returns: Request filter.
 */
RequestFilter *InterceptorProxy::filter() const
{
    return m_filter_ptr;
}

/*
 * Returns: DNS-over-HTTPS resolver.
 */
DohResolver *InterceptorProxy::resolver() const
{
    return m_resolver_ptr;
}

/*
 * Returns: Built-in VPN.
 */
VpnManager *InterceptorProxy::vpn() const
{
    return m_vpn_ptr;
}

/*
 * Returns: Event log.
 */
EventLog *InterceptorProxy::log() const
{
    return m_log_ptr;
}

/*
 * Accepts a connection from the engine.
 *
 * Parameters:
 * - socketDescriptor: Native socket.
 */
void InterceptorProxy::incomingConnection(qintptr socketDescriptor)
{
    ProxyConnection *connection_ptr = new ProxyConnection(socketDescriptor, this);
    ++m_active;
    emit activeConnectionsChanged();

    connect(connection_ptr, &QObject::destroyed, this, [this]()
    {
        --m_active;
        emit activeConnectionsChanged();
    });
}

/*
 * Applies the current network settings.
 */
void InterceptorProxy::applySettings()
{
    m_resolver_ptr->setEndpoint(m_settings_ptr->dohUrl());

    if (m_log_ptr != nullptr && isListening())
    {
        m_log_ptr->append(QStringLiteral("session"), QString(), tr("Route: %1").arg(m_settings_ptr->routeDescription()));
    }
}
