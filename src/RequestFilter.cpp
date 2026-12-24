#include "RequestFilter.h"

#include <QFile>
#include <QTextStream>

// Built-in block list
static const char *const BLOCKLIST_PATH = ":/qt/qml/Vapr/resources/filters/blocklist.txt";
// Built-in decoy (analytics) list
static const char *const DECOYLIST_PATH = ":/qt/qml/Vapr/resources/filters/decoy.txt";

/*
 * Loads the built-in filter lists.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
RequestFilter::RequestFilter(QObject *parent_ptr)
    : QObject(parent_ptr)
{
    load(QString::fromLatin1(BLOCKLIST_PATH), m_blocked);
    load(QString::fromLatin1(DECOYLIST_PATH), m_decoys);
}

/*
 * Classifies a host. Sub-domains match their listed parent domain.
 *
 * Parameters:
 * - host: Host name (lower case).
 * - decoyEnabled: True when decoy trackers are let through (with decoy cookies).
 *
 * Returns: Verdict for the host.
 */
FilterVerdict RequestFilter::classify(const QString &host, bool decoyEnabled) const
{
    FilterVerdict verdict;
    QString match;

    if (lookup(m_decoys, host, &match))
    {
        verdict.category = m_decoys.value(match);
        verdict.rule = match;
        verdict.decoy = decoyEnabled;
        verdict.block = !decoyEnabled;

        return verdict;
    }

    if (lookup(m_blocked, host, &match))
    {
        verdict.category = m_blocked.value(match);
        verdict.rule = match;
        verdict.block = true;
    }

    return verdict;
}

/*
 * Returns: Domains that receive decoy cookies (comma separated for the engine).
 */
QString RequestFilter::decoyDomains() const
{
    QStringList domains = m_decoys.keys();
    domains.sort();

    return domains.join(QLatin1Char(','));
}

/*
 * Returns: Number of block and decoy rules.
 */
int RequestFilter::ruleCount() const
{
    return static_cast<int>(m_blocked.size() + m_decoys.size());
}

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
bool RequestFilter::lookup(const QHash<QString, QString> &table, const QString &host, QString *match_ptr)
{
    QString candidate = host;

    while (!candidate.isEmpty())
    {
        if (table.contains(candidate))
        {
            *match_ptr = candidate;

            return true;
        }

        const qsizetype dot = candidate.indexOf(QLatin1Char('.'));

        if (dot < 0)
        {
            break;
        }

        candidate = candidate.mid(dot + 1);
    }

    return false;
}

/*
 * Parses a list file with [category] sections.
 *
 * Parameters:
 * - path: Resource path.
 * - table: Receives domain to category entries.
 */
void RequestFilter::load(const QString &path, QHash<QString, QString> &table)
{
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return;
    }

    QTextStream stream(&file);
    QString category = QStringLiteral("tracker");

    while (!stream.atEnd())
    {
        const QString line = stream.readLine().trimmed().toLower();

        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
        {
            continue;
        }

        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']')))
        {
            category = line.mid(1, line.size() - 2);

            continue;
        }

        table.insert(line, category);
    }
}
