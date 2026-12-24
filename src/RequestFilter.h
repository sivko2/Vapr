#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>

// Verdict of the request filter for one host
struct FilterVerdict
{
    // True when the connection must not be opened
    bool block = false;
    // True when the host is an analytics tracker that gets decoy cookies
    bool decoy = false;
    // Category of the matching list entry (tracker, ads, miner, malware, engine)
    QString category;
    // Matching list entry
    QString rule;
};

// Declarative request filter: blocks trackers, ad servers, crypto-miners,
// known malware domains and engine telemetry before a connection is opened.
// The lists are compiled into Vapr (resources/filters) and never downloaded.
class RequestFilter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int ruleCount READ ruleCount CONSTANT)

public:
    /*
     * Loads the built-in filter lists.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit RequestFilter(QObject *parent_ptr = nullptr);

    /*
     * Classifies a host. Sub-domains match their listed parent domain.
     *
     * Parameters:
     * - host: Host name (lower case).
     * - decoyEnabled: True when decoy trackers are let through (with decoy cookies).
     *
     * Returns: Verdict for the host.
     */
    FilterVerdict classify(const QString &host, bool decoyEnabled) const;

    /*
     * Returns: Domains that receive decoy cookies (comma separated for the engine).
     */
    QString decoyDomains() const;

    /*
     * Returns: Number of block and decoy rules.
     */
    int ruleCount() const;

private:
    /*
     * Finds the closest listed parent of a host.
     *
     * Parameters:
     * - table: Domain table.
     * - host: Host name.
     * - match_ptr: Receives the matching domain.
     *
     * Returns: True when found.
     */
    static bool lookup(const QHash<QString, QString> &table, const QString &host, QString *match_ptr);

    /*
     * Parses a list file with [category] sections.
     *
     * Parameters:
     * - path: Resource path.
     * - table: Receives domain to category entries.
     */
    static void load(const QString &path, QHash<QString, QString> &table);

    // Blocked domains mapped to their category
    QHash<QString, QString> m_blocked;
    // Decoy (analytics) domains mapped to their category
    QHash<QString, QString> m_decoys;
};
