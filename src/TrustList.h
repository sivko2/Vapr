#pragma once

#include <QAbstractListModel>
#include <QStringList>

class Settings;

// Cookie trust list: the only sites that may use cookies. Their cookies are
// still ephemeral (memory only, per session, isolated per first party).
// The list itself is user configuration and is kept in the registry.
class TrustList : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    // Model roles
    enum Roles
    {
        DomainRole = Qt::UserRole + 1   // Trusted domain name
    };

    /*
     * Loads the trust list.
     *
     * Parameters:
     * - settings_ptr: Settings used as storage.
     * - parent_ptr: Owning QObject.
     */
    explicit TrustList(Settings *settings_ptr, QObject *parent_ptr = nullptr);

    /*
     * Parameters:
     * - parent: Unused for a flat list.
     *
     * Returns: Number of trusted domains.
     */
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    /*
     * Parameters:
     * - index: Row of the domain.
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
     * Returns: Number of trusted domains.
     */
    int count() const;

    /*
     * Adds a site. URLs and "www." prefixes are reduced to the domain name.
     *
     * Parameters:
     * - text: Domain or URL entered by the user.
     *
     * Returns: Empty string on success, otherwise an error message.
     */
    Q_INVOKABLE QString add(const QString &text);

    /*
     * Removes a site.
     *
     * Parameters:
     * - row: Row to remove.
     */
    Q_INVOKABLE void remove(int row);

    /*
     * Returns: All trusted domains.
     */
    QStringList domains() const;

    /*
     * Reduces user input to a normalized domain name.
     *
     * Parameters:
     * - text: Domain or URL.
     *
     * Returns: Domain name or empty string when invalid.
     */
    static QString normalize(const QString &text);

signals:
    // Emitted when the number of domains changes
    void countChanged();

private:
    /*
     * Writes the list to the settings storage.
     */
    void save();

    // Settings storage
    Settings *m_settings_ptr;
    // Trusted domains, sorted
    QStringList m_domains;
};
