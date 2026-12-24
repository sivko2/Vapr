#pragma once

#include <QDateTime>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <functional>

// Callback with the resolved addresses (empty on failure) and an error text
using ResolveCallback = std::function<void(const QList<QHostAddress> &addresses, const QString &error)>;

// DNS-over-HTTPS resolver (RFC 8484, DNS wire format over HTTPS GET).
// Host names are never sent to the operating system resolver, so the local
// network and ISP cannot log visited domains. Answers are cached in memory
// only, for their TTL, and the cache is cleared when the provider changes.
class DohResolver : public QObject
{
    Q_OBJECT

public:
    /*
     * Creates the resolver.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit DohResolver(QObject *parent_ptr = nullptr);

    /*
     * Selects the DNS-over-HTTPS endpoint and clears the cache.
     *
     * Parameters:
     * - endpoint: RFC 8484 endpoint URL.
     */
    void setEndpoint(const QUrl &endpoint);

    /*
     * Resolves a host name to IPv4 and IPv6 addresses (IPv4 first).
     *
     * Parameters:
     * - host: Host name.
     * - context_ptr: The callback is dropped when this object is gone.
     * - callback: Receives the result.
     */
    void resolve(const QString &host, QObject *context_ptr, const ResolveCallback &callback);

    /*
     * Removes every cached answer.
     */
    void clearCache();

private:
    // Cached answer of one host
    struct CacheEntry
    {
        // Resolved addresses
        QList<QHostAddress> addresses;
        // Expiry time
        QDateTime expires;
    };

    // Waiting caller of a lookup in progress
    struct Waiter
    {
        // Lifetime guard
        QPointer<QObject> context;
        // Callback to call
        ResolveCallback callback;
    };

    // Lookup in progress (A and AAAA queries in parallel)
    struct Pending
    {
        // Callers waiting for this host
        QList<Waiter> waiters;
        // IPv4 answers
        QList<QHostAddress> v4;
        // IPv6 answers
        QList<QHostAddress> v6;
        // Smallest TTL seen in seconds
        quint32 ttl = 300;
        // Number of queries still running
        int outstanding = 0;
        // Last error
        QString error;
    };

    /*
     * Sends one query.
     *
     * Parameters:
     * - host: Host name.
     * - type: DNS record type (1 = A, 28 = AAAA).
     */
    void sendQuery(const QString &host, quint16 type);

    /*
     * Completes a host lookup and notifies the waiting callers.
     *
     * Parameters:
     * - host: Host name.
     */
    void finish(const QString &host);

    /*
     * Builds a DNS query message.
     *
     * Parameters:
     * - host: Host name.
     * - type: DNS record type.
     *
     * Returns: Wire format query or empty when the name is invalid.
     */
    static QByteArray buildQuery(const QString &host, quint16 type);

    /*
     * Parses a DNS response message.
     *
     * Parameters:
     * - message: Wire format response.
     * - addresses: Receives A / AAAA addresses.
     * - ttl: Lowered to the smallest TTL found.
     *
     * Returns: Empty string or an error text.
     */
    static QString parseResponse(const QByteArray &message, QList<QHostAddress> &addresses, quint32 &ttl);

    // HTTPS client for the resolver endpoint
    QNetworkAccessManager m_network;
    // RFC 8484 endpoint
    QUrl m_endpoint;
    // In-memory answer cache
    QHash<QString, CacheEntry> m_cache;
    // Lookups in progress
    QHash<QString, Pending> m_pending;
};
