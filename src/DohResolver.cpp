#include "DohResolver.h"

#include "SecureMemory.h"

#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslConfiguration>
#include <QUrlQuery>

// DNS record type A (IPv4)
static const quint16 TYPE_A = 1;
// DNS record type AAAA (IPv6)
static const quint16 TYPE_AAAA = 28;
// Upper bound for cached answers in seconds
static const quint32 MAX_TTL = 600;
// Timeout of one DNS-over-HTTPS request in milliseconds
static const int QUERY_TIMEOUT_MS = 6000;

/*
 * Reads a big-endian 16-bit value.
 *
 * Parameters:
 * - data: Buffer.
 * - offset: Position.
 *
 * Returns: Value.
 */
static quint16 read16(const QByteArray &data, int offset)
{
    return static_cast<quint16>((static_cast<quint8>(data[offset]) << 8) | static_cast<quint8>(data[offset + 1]));
}

/*
 * Appends a big-endian 16-bit value.
 *
 * Parameters:
 * - data: Buffer.
 * - value: Value.
 */
static void append16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value >> 8));
    data.append(static_cast<char>(value & 0xFF));
}

/*
 * Skips a (possibly compressed) domain name.
 *
 * Parameters:
 * - data: Message.
 * - offset: Position, moved past the name.
 *
 * Returns: False when the message is malformed.
 */
static bool skipName(const QByteArray &data, int &offset)
{
    while (offset < data.size())
    {
        const quint8 length = static_cast<quint8>(data[offset]);

        if ((length & 0xC0) == 0xC0)
        {
            offset += 2;

            return offset <= data.size();
        }

        if (length == 0)
        {
            offset += 1;

            return true;
        }

        offset += length + 1;
    }

    return false;
}

/*
 * Creates the resolver.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
DohResolver::DohResolver(QObject *parent_ptr)
    : QObject(parent_ptr)
{
    // The resolver itself must never use a system proxy or keep cookies
    m_network.setProxy(QNetworkProxy::NoProxy);
    m_network.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
}

/*
 * Selects the DNS-over-HTTPS endpoint and clears the cache.
 *
 * Parameters:
 * - endpoint: RFC 8484 endpoint URL.
 */
void DohResolver::setEndpoint(const QUrl &endpoint)
{
    if (endpoint == m_endpoint)
    {
        return;
    }

    m_endpoint = endpoint;
    clearCache();
    m_network.clearConnectionCache();
}

/*
 * Removes every cached answer.
 */
void DohResolver::clearCache()
{
    m_cache.clear();
}

/*
 * Resolves a host name to IPv4 and IPv6 addresses (IPv4 first).
 *
 * Parameters:
 * - host: Host name.
 * - context_ptr: The callback is dropped when this object is gone.
 * - callback: Receives the result.
 */
void DohResolver::resolve(const QString &host, QObject *context_ptr, const ResolveCallback &callback)
{
    const QString key = host.toLower();
    auto cached = m_cache.constFind(key);

    if (cached != m_cache.constEnd() && cached->expires > QDateTime::currentDateTimeUtc())
    {
        const QList<QHostAddress> addresses = cached->addresses;
        QPointer<QObject> guard(context_ptr);

        // Answer asynchronously so callers always see the same order of events
        QMetaObject::invokeMethod(this, [guard, callback, addresses]()
        {
            if (guard)
            {
                callback(addresses, QString());
            }
        }, Qt::QueuedConnection);

        return;
    }

    const bool running = m_pending.contains(key);
    m_pending[key].waiters.append({ QPointer<QObject>(context_ptr), callback });

    if (running)
    {
        return;
    }

    m_pending[key].outstanding = 2;
    sendQuery(key, TYPE_A);
    sendQuery(key, TYPE_AAAA);
}

/*
 * Sends one query.
 *
 * Parameters:
 * - host: Host name.
 * - type: DNS record type (1 = A, 28 = AAAA).
 */
void DohResolver::sendQuery(const QString &host, quint16 type)
{
    QByteArray query = buildQuery(host, type);

    if (query.isEmpty())
    {
        Pending &pending = m_pending[host];
        pending.error = tr("invalid host name");
        --pending.outstanding;

        if (pending.outstanding == 0)
        {
            finish(host);
        }

        return;
    }

    QUrl url = m_endpoint;
    QUrlQuery urlQuery;
    urlQuery.addQueryItem(QStringLiteral("dns"),
        QString::fromLatin1(query.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    url.setQuery(urlQuery);
    SecureMemory::wipe(query);

    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/dns-message");
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(QUERY_TIMEOUT_MS);

    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setProtocol(QSsl::TlsV1_3OrLater);
    ssl.setPeerVerifyMode(QSslSocket::VerifyPeer);
    request.setSslConfiguration(ssl);

    QNetworkReply *reply_ptr = m_network.get(request);

    connect(reply_ptr, &QNetworkReply::finished, this, [this, reply_ptr, host]()
    {
        reply_ptr->deleteLater();

        if (!m_pending.contains(host))
        {
            return;
        }

        Pending &pending = m_pending[host];
        QByteArray body = reply_ptr->readAll();

        if (reply_ptr->error() != QNetworkReply::NoError)
        {
            pending.error = reply_ptr->errorString();
        }
        else
        {
            QList<QHostAddress> addresses;
            const QString error = parseResponse(body, addresses, pending.ttl);

            if (!error.isEmpty())
            {
                pending.error = error;
            }

            for (const QHostAddress &address : addresses)
            {
                if (address.protocol() == QAbstractSocket::IPv4Protocol)
                {
                    pending.v4.append(address);
                }
                else
                {
                    pending.v6.append(address);
                }
            }
        }

        SecureMemory::wipe(body);
        --pending.outstanding;

        if (pending.outstanding == 0)
        {
            finish(host);
        }
    });
}

/*
 * Completes a host lookup and notifies the waiting callers.
 *
 * Parameters:
 * - host: Host name.
 */
void DohResolver::finish(const QString &host)
{
    Pending pending = m_pending.take(host);
    QList<QHostAddress> addresses = pending.v4 + pending.v6;
    QString error;

    if (addresses.isEmpty())
    {
        error = pending.error.isEmpty() ? tr("no address found") : pending.error;
    }
    else
    {
        m_cache.insert(host, { addresses, QDateTime::currentDateTimeUtc().addSecs(qMin(pending.ttl, MAX_TTL)) });
    }

    for (const Waiter &waiter : std::as_const(pending.waiters))
    {
        if (waiter.context)
        {
            waiter.callback(addresses, error);
        }
    }
}

/*
 * Builds a DNS query message.
 *
 * Parameters:
 * - host: Host name.
 * - type: DNS record type.
 *
 * Returns: Wire format query or empty when the name is invalid.
 */
QByteArray DohResolver::buildQuery(const QString &host, quint16 type)
{
    const QByteArray ace = QUrl::toAce(host);

    if (ace.isEmpty() || ace.size() > 253)
    {
        return QByteArray();
    }

    QByteArray query;
    append16(query, 0);        // ID 0, as recommended for DNS over HTTPS
    append16(query, 0x0100);   // Recursion desired
    append16(query, 1);        // One question
    append16(query, 0);
    append16(query, 0);
    append16(query, 0);

    const QList<QByteArray> labels = ace.split('.');

    for (const QByteArray &label : labels)
    {
        if (label.isEmpty())
        {
            continue;
        }

        if (label.size() > 63)
        {
            return QByteArray();
        }

        query.append(static_cast<char>(label.size()));
        query.append(label);
    }

    query.append('\0');
    append16(query, type);
    append16(query, 1);        // Class IN

    return query;
}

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
QString DohResolver::parseResponse(const QByteArray &message, QList<QHostAddress> &addresses, quint32 &ttl)
{
    if (message.size() < 12)
    {
        return tr("truncated DNS answer");
    }

    const quint16 flags = read16(message, 2);
    const int rcode = flags & 0x000F;

    if (rcode == 3)
    {
        return tr("domain does not exist");
    }

    if (rcode != 0)
    {
        return tr("DNS error %1").arg(rcode);
    }

    const int questions = read16(message, 4);
    const int answers = read16(message, 6);
    int offset = 12;

    for (int i = 0; i < questions; ++i)
    {
        if (!skipName(message, offset))
        {
            return tr("malformed DNS answer");
        }

        offset += 4;
    }

    for (int i = 0; i < answers; ++i)
    {
        if (!skipName(message, offset) || offset + 10 > message.size())
        {
            return tr("malformed DNS answer");
        }

        const quint16 type = read16(message, offset);
        const quint32 recordTtl = (static_cast<quint32>(read16(message, offset + 4)) << 16) | read16(message, offset + 6);
        const int length = read16(message, offset + 8);
        offset += 10;

        if (offset + length > message.size())
        {
            return tr("malformed DNS answer");
        }

        if (type == TYPE_A && length == 4)
        {
            const quint32 ip = (static_cast<quint32>(read16(message, offset)) << 16) | read16(message, offset + 2);
            addresses.append(QHostAddress(ip));
            ttl = qMin(ttl, recordTtl);
        }
        else if (type == TYPE_AAAA && length == 16)
        {
            addresses.append(QHostAddress(reinterpret_cast<const quint8 *>(message.constData() + offset)));
            ttl = qMin(ttl, recordTtl);
        }

        offset += length;
    }

    return QString();
}
