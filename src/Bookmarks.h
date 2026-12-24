#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class Settings;

// One bookmark or bookmark folder
struct BookmarkNode
{
    // Number of the entry (unique, never 0)
    int id = 0;
    // Folder that holds the entry (0 = bookmarks toolbar; folders are always there)
    int parentId = 0;
    // True for a folder
    bool folder = false;
    // Title shown to the user
    QString title;
    // Address (https only, empty for a folder)
    QString url;
};

// Bookmarks and bookmark folders. They are the only browsing data Vapr keeps:
// the user adds every entry, and the list is encrypted for the Windows account
// (DPAPI) before it is written to the registry.
class Bookmarks : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QVariantList toolbarItems READ toolbarItems NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(bool toolbarVisible READ toolbarVisible WRITE setToolbarVisible NOTIFY toolbarVisibleChanged)

public:
    /*
     * Loads the bookmarks.
     *
     * Parameters:
     * - settings_ptr: Settings used as storage.
     * - parent_ptr: Owning QObject.
     */
    explicit Bookmarks(Settings *settings_ptr, QObject *parent_ptr = nullptr);

    /*
     * Returns: Number that grows with every change (makes QML bindings update).
     */
    int revision() const;

    /*
     * Returns: Number of bookmarks and folders.
     */
    int count() const;

    /*
     * Returns: Entries of the bookmarks toolbar (id, folder, title, url).
     */
    QVariantList toolbarItems() const;

    /*
     * Returns: All entries in display order, each folder followed by its bookmarks
     * (id, parentId, folder, title, url, first, last, children).
     */
    QVariantList rows() const;

    /*
     * Returns: Places a bookmark can be in (id, title); the toolbar (0) comes first.
     */
    QVariantList folders() const;

    /*
     * Returns: True when the bookmarks toolbar is shown.
     */
    bool toolbarVisible() const;

    /*
     * Shows or hides the bookmarks toolbar.
     *
     * Parameters:
     * - value: True to show it.
     */
    void setToolbarVisible(bool value);

    /*
     * Parameters:
     * - folderId: Folder (0 = toolbar).
     *
     * Returns: Entries of the folder (id, folder, title, url).
     */
    Q_INVOKABLE QVariantList itemsOf(int folderId) const;

    /*
     * Parameters:
     * - id: Entry.
     *
     * Returns: The entry (id, parentId, folder, title, url) or an empty map.
     */
    Q_INVOKABLE QVariantMap entry(int id) const;

    /*
     * Parameters:
     * - url: Address.
     *
     * Returns: First bookmark with the address or 0.
     */
    Q_INVOKABLE int idOf(const QString &url) const;

    /*
     * Checks whether an address can be bookmarked.
     *
     * Parameters:
     * - url: Address.
     *
     * Returns: Empty string when it can, otherwise an error message.
     */
    Q_INVOKABLE QString checkAddress(const QString &url) const;

    /*
     * Adds or changes a bookmark.
     *
     * Parameters:
     * - id: Bookmark to change (0 = add a new one).
     * - title: Title (the host name is used when empty).
     * - url: Address (https only).
     * - folderId: Folder (0 = toolbar).
     *
     * Returns: Empty string on success, otherwise an error message.
     */
    Q_INVOKABLE QString saveBookmark(int id, const QString &title, const QString &url, int folderId);

    /*
     * Adds or renames a folder.
     *
     * Parameters:
     * - id: Folder to rename (0 = add a new one).
     * - title: Name of the folder.
     *
     * Returns: Number of the folder, or 0 when the name is empty or the list is full.
     */
    Q_INVOKABLE int saveFolder(int id, const QString &title);

    /*
     * Removes a bookmark, or a folder with its bookmarks.
     *
     * Parameters:
     * - id: Entry to remove.
     */
    Q_INVOKABLE void remove(int id);

    /*
     * Moves an entry one place among its neighbours.
     *
     * Parameters:
     * - id: Entry to move.
     * - up: True to move it towards the start.
     */
    Q_INVOKABLE void move(int id, bool up);

signals:
    // Emitted when the bookmarks change
    void changed();
    // Emitted when the toolbar is shown or hidden
    void toolbarVisibleChanged();

private:
    /*
     * Parameters:
     * - id: Entry.
     *
     * Returns: Position in the list or -1.
     */
    int indexOf(int id) const;

    /*
     * Parameters:
     * - index: Position in the list.
     * - up: Direction.
     *
     * Returns: Position of the next entry in the same folder or -1.
     */
    int neighbour(int index, bool up) const;

    /*
     * Parameters:
     * - node: Entry.
     *
     * Returns: The entry for QML.
     */
    static QVariantMap toMap(const BookmarkNode &node);

    /*
     * Checks an address.
     *
     * Parameters:
     * - text: Address typed by the user or taken from a page.
     *
     * Returns: Encoded https address without user name and password, or an empty string.
     */
    static QString normalizeUrl(const QString &text);

    /*
     * Makes a title fit for one line.
     *
     * Parameters:
     * - text: Title.
     *
     * Returns: The title without line breaks, shortened to the longest allowed length.
     */
    static QString normalizeTitle(const QString &text);

    /*
     * Reads and decrypts the bookmarks.
     */
    void load();

    /*
     * Encrypts and writes the bookmarks, then tells the user interface.
     */
    void commit();

    // Settings storage
    Settings *m_settings_ptr;
    // All entries; the order inside a folder is the display order
    QList<BookmarkNode> m_nodes;
    // Number given to the next entry
    int m_nextId;
    // Number of changes
    int m_revision;
    // True when the bookmarks toolbar is shown
    bool m_toolbarVisible;
};
