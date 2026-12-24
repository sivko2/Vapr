#include "TrustList.h"

#include "Settings.h"

#include <QRegularExpression>
#include <QUrl>

// Registry value name of the trust list
static const char *const TRUST_KEY = "TrustedCookieSites";

/*
 * Loads the trust list.
 *
 * Parameters:
 * - settings_ptr: Settings used as storage.
 * - parent_ptr: Owning QObject.
 */
TrustList::TrustList(Settings *settings_ptr, QObject *parent_ptr)
    : QAbstractListModel(parent_ptr)
    , m_settings_ptr(settings_ptr)
{
    const QStringList stored = m_settings_ptr->readList(QString::fromLatin1(TRUST_KEY));

    for (const QString &entry : stored)
    {
        const QString domain = normalize(entry);

        if (!domain.isEmpty() && !m_domains.contains(domain))
        {
            m_domains.append(domain);
        }
    }

    m_domains.sort();
}

/*
 * Parameters:
 * - parent: Unused for a flat list.
 *
 * Returns: Number of trusted domains.
 */
int TrustList::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
    {
        return 0;
    }

    return static_cast<int>(m_domains.size());
}

/*
 * Parameters:
 * - index: Row of the domain.
 * - role: Requested role.
 *
 * Returns: Data for the role.
 */
QVariant TrustList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_domains.size())
    {
        return QVariant();
    }

    if (role == DomainRole || role == Qt::DisplayRole)
    {
        return m_domains.at(index.row());
    }

    return QVariant();
}

/*
 * Returns: Role names for QML.
 */
QHash<int, QByteArray> TrustList::roleNames() const
{
    return { { DomainRole, "domain" } };
}

/*
 * Returns: Number of trusted domains.
 */
int TrustList::count() const
{
    return static_cast<int>(m_domains.size());
}

/*
 * Adds a site. URLs and "www." prefixes are reduced to the domain name.
 *
 * Parameters:
 * - text: Domain or URL entered by the user.
 *
 * Returns: Empty string on success, otherwise an error message.
 */
QString TrustList::add(const QString &text)
{
    const QString domain = normalize(text);

    if (domain.isEmpty())
    {
        return tr("\"%1\" is not a valid domain name.").arg(text.trimmed());
    }

    if (m_domains.contains(domain))
    {
        return tr("%1 is already trusted.").arg(domain);
    }

    int row = 0;

    while (row < m_domains.size() && m_domains.at(row) < domain)
    {
        ++row;
    }

    beginInsertRows(QModelIndex(), row, row);
    m_domains.insert(row, domain);
    endInsertRows();
    save();
    emit countChanged();

    return QString();
}

/*
 * Removes a site.
 *
 * Parameters:
 * - row: Row to remove.
 */
void TrustList::remove(int row)
{
    if (row < 0 || row >= m_domains.size())
    {
        return;
    }

    beginRemoveRows(QModelIndex(), row, row);
    m_domains.removeAt(row);
    endRemoveRows();
    save();
    emit countChanged();
}

/*
 * Returns: All trusted domains.
 */
QStringList TrustList::domains() const
{
    return m_domains;
}

/*
 * Reduces user input to a normalized domain name.
 *
 * Parameters:
 * - text: Domain or URL.
 *
 * Returns: Domain name or empty string when invalid.
 */
QString TrustList::normalize(const QString &text)
{
    QString input = text.trimmed().toLower();

    if (input.isEmpty())
    {
        return QString();
    }

    if (!input.contains(QStringLiteral("://")))
    {
        input.prepend(QStringLiteral("https://"));
    }

    QString host = QUrl(input).host();

    while (host.endsWith(QLatin1Char('.')))
    {
        host.chop(1);
    }

    if (host.startsWith(QStringLiteral("www.")))
    {
        host.remove(0, 4);
    }

    static const QRegularExpression valid(
        QStringLiteral("^(?=.{1,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z0-9-]{2,63}$"));

    if (!valid.match(host).hasMatch())
    {
        return QString();
    }

    return host;
}

/*
 * Writes the list to the settings storage.
 */
void TrustList::save()
{
    m_settings_ptr->writeList(QString::fromLatin1(TRUST_KEY), m_domains);
}
