#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QList>

// One event of the network interceptor
struct InterceptorEvent
{
    // Time of the event (local clock)
    QTime time;
    // Kind: allowed, blocked, insecure, decoy, cookie-stripped, session, error, engine
    QString kind;
    // Host the event is about
    QString host;
    // Human readable detail
    QString detail;
    // Number of identical events folded into this one
    int repeat = 1;
};

// In-memory log of the network interceptor. Nothing is written to disk; the
// log is bounded and its text is zeroed when cleared or when Vapr exits.
class EventLog : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int allowed READ allowed NOTIFY countersChanged)
    Q_PROPERTY(int blocked READ blocked NOTIFY countersChanged)
    Q_PROPERTY(int insecure READ insecure NOTIFY countersChanged)
    Q_PROPERTY(int cookiesStripped READ cookiesStripped NOTIFY countersChanged)
    Q_PROPERTY(int decoys READ decoys NOTIFY countersChanged)

public:
    // Model roles
    enum Roles
    {
        TimeRole = Qt::UserRole + 1,   // Time text hh:mm:ss
        KindRole,                      // Event kind
        HostRole,                      // Host name
        DetailRole                     // Detail text
    };

    /*
     * Creates an empty log.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit EventLog(QObject *parent_ptr = nullptr);

    /*
     * Wipes the log.
     */
    ~EventLog() override;

    /*
     * Parameters:
     * - parent: Unused for a flat list.
     *
     * Returns: Number of events.
     */
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    /*
     * Parameters:
     * - index: Row of the event.
     * - role: Requested role.
     *
     * Returns: Data for the role.
     */
    QVariant data(const QModelIndex &index, int role) const override;

    /*
     * Returns: Role names for QML.
     */
    QHash<int, QByteArray> roleNames() const override;

    /*
     * Adds an event (newest first) and updates the counters.
     *
     * Parameters:
     * - kind: Event kind.
     * - host: Host name.
     * - detail: Detail text.
     */
    void append(const QString &kind, const QString &host, const QString &detail);

    /*
     * Zeroes and removes all events and counters.
     */
    Q_INVOKABLE void clear();

    /*
     * Returns: Number of allowed connections.
     */
    int allowed() const;

    /*
     * Returns: Number of blocked connections.
     */
    int blocked() const;

    /*
     * Returns: Number of dropped insecure (non-TLS) connections.
     */
    int insecure() const;

    /*
     * Returns: Number of stripped cookie headers.
     */
    int cookiesStripped() const;

    /*
     * Returns: Number of decoy cookie headers sent to trackers.
     */
    int decoys() const;

signals:
    // Emitted when a counter changes
    void countersChanged();

private:
    // Events, newest first
    QList<InterceptorEvent> m_events;
    // Counters
    int m_allowed;
    int m_blocked;
    int m_insecure;
    int m_cookiesStripped;
    int m_decoys;
};
