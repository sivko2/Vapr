#include "EventLog.h"

#include "SecureMemory.h"

// Maximum number of events kept in memory
static const int MAX_EVENTS = 1500;

/*
 * Zeroes the text of an event.
 *
 * Parameters:
 * - event: Event to wipe.
 */
static void wipeEvent(InterceptorEvent &event)
{
    SecureMemory::wipe(event.kind);
    SecureMemory::wipe(event.host);
    SecureMemory::wipe(event.detail);
}

/*
 * Creates an empty log.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
EventLog::EventLog(QObject *parent_ptr)
    : QAbstractListModel(parent_ptr)
    , m_allowed(0)
    , m_blocked(0)
    , m_insecure(0)
    , m_cookiesStripped(0)
    , m_decoys(0)
{
}

/*
 * Wipes the log.
 */
EventLog::~EventLog()
{
    for (InterceptorEvent &event : m_events)
    {
        wipeEvent(event);
    }
}

/*
 * Parameters:
 * - parent: Unused for a flat list.
 *
 * Returns: Number of events.
 */
int EventLog::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
    {
        return 0;
    }

    return static_cast<int>(m_events.size());
}

/*
 * Parameters:
 * - index: Row of the event.
 * - role: Requested role.
 *
 * Returns: Data for the role.
 */
QVariant EventLog::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_events.size())
    {
        return QVariant();
    }

    const InterceptorEvent &event = m_events.at(index.row());

    switch (role)
    {
    case TimeRole:
        return event.time.toString(QStringLiteral("HH:mm:ss"));

    case KindRole:
        return event.kind;

    case HostRole:
        return event.host;

    case DetailRole:
        return event.repeat > 1 ? QStringLiteral("%1  \u00d7%2").arg(event.detail).arg(event.repeat) : event.detail;

    default:
        return QVariant();
    }
}

/*
 * Returns: Role names for QML.
 */
QHash<int, QByteArray> EventLog::roleNames() const
{
    return { { TimeRole, "time" }, { KindRole, "kind" }, { HostRole, "host" }, { DetailRole, "detail" } };
}

/*
 * Adds an event (newest first) and updates the counters.
 *
 * Parameters:
 * - kind: Event kind.
 * - host: Host name.
 * - detail: Detail text.
 */
void EventLog::append(const QString &kind, const QString &host, const QString &detail)
{
    if (kind == QLatin1String("allowed"))
    {
        ++m_allowed;
    }
    else if (kind == QLatin1String("blocked"))
    {
        ++m_blocked;
    }
    else if (kind == QLatin1String("insecure"))
    {
        ++m_insecure;
    }
    else if (kind == QLatin1String("cookie-stripped"))
    {
        ++m_cookiesStripped;
    }
    else if (kind == QLatin1String("decoy"))
    {
        ++m_decoys;
    }

    // A repeat of the newest event only raises its counter (engines retry blocked requests)
    if (!m_events.isEmpty())
    {
        InterceptorEvent &newest = m_events.first();

        if (newest.kind == kind && newest.host == host && newest.detail == detail)
        {
            ++newest.repeat;
            newest.time = QTime::currentTime();
            const QModelIndex first = index(0);
            emit dataChanged(first, first, { TimeRole, DetailRole });
            emit countersChanged();

            return;
        }
    }

    if (m_events.size() >= MAX_EVENTS)
    {
        const int last = static_cast<int>(m_events.size()) - 1;
        beginRemoveRows(QModelIndex(), last, last);
        wipeEvent(m_events.last());
        m_events.removeLast();
        endRemoveRows();
    }

    beginInsertRows(QModelIndex(), 0, 0);
    m_events.prepend({ QTime::currentTime(), kind, host, detail, 1 });
    endInsertRows();
    emit countersChanged();
}

/*
 * Zeroes and removes all events and counters.
 */
void EventLog::clear()
{
    beginResetModel();

    for (InterceptorEvent &event : m_events)
    {
        wipeEvent(event);
    }

    m_events.clear();
    m_events.squeeze();
    endResetModel();
    m_allowed = 0;
    m_blocked = 0;
    m_insecure = 0;
    m_cookiesStripped = 0;
    m_decoys = 0;
    emit countersChanged();
}

/*
 * Returns: Number of allowed connections.
 */
int EventLog::allowed() const
{
    return m_allowed;
}

/*
 * Returns: Number of blocked connections.
 */
int EventLog::blocked() const
{
    return m_blocked;
}

/*
 * Returns: Number of dropped insecure (non-TLS) connections.
 */
int EventLog::insecure() const
{
    return m_insecure;
}

/*
 * Returns: Number of stripped cookie headers.
 */
int EventLog::cookiesStripped() const
{
    return m_cookiesStripped;
}

/*
 * Returns: Number of decoy cookie headers sent to trackers.
 */
int EventLog::decoys() const
{
    return m_decoys;
}
