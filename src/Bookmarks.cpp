#include "Bookmarks.h"

#include "Settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <windows.h>
#include <wincrypt.h>

// Registry value of the encrypted bookmarks (Base64)
static const char *const BOOKMARKS_KEY = "Bookmarks";

// Registry value that keeps bookmarks which could not be decrypted
static const char *const UNREADABLE_KEY = "BookmarksUnreadable";

// Registry value that tells whether the bookmarks toolbar is shown
static const char *const TOOLBAR_KEY = "BookmarksToolbar";

// Largest number of bookmarks and folders
static const int MAX_NODES = 2000;

// Longest title in characters
static const int MAX_TITLE = 200;

// Longest address in characters
static const int MAX_URL = 2048;

/*
 * Encrypts or decrypts data for the Windows account (DPAPI).
 *
 * Parameters:
 * - input: Data to convert.
 * - encrypt: True to encrypt, false to decrypt.
 *
 * Returns: The converted data, or an empty array on failure.
 */
static QByteArray protect(const QByteArray &input, bool encrypt)
{
    DATA_BLOB source;
    source.cbData = static_cast<DWORD>(input.size());
    source.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(input.constData()));
    DATA_BLOB target = { 0, nullptr };
    BOOL done = FALSE;

    if (encrypt)
    {
        done = CryptProtectData(&source, L"Vapr", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &target);
    }
    else
    {
        done = CryptUnprotectData(&source, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &target);
    }

    if (!done)
    {
        return QByteArray();
    }

    const QByteArray output(reinterpret_cast<const char *>(target.pbData), static_cast<qsizetype>(target.cbData));
    SecureZeroMemory(target.pbData, target.cbData);
    LocalFree(target.pbData);

    return output;
}

/*
 * Loads the bookmarks.
 *
 * Parameters:
 * - settings_ptr: Settings used as storage.
 * - parent_ptr: Owning QObject.
 */
Bookmarks::Bookmarks(Settings *settings_ptr, QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_nextId(1)
    , m_revision(0)
    , m_toolbarVisible(true)
{
    m_toolbarVisible = m_settings_ptr->readValue(QString::fromLatin1(TOOLBAR_KEY), true).toBool();
    load();
}

/*
 * Returns: Number that grows with every change (makes QML bindings update).
 */
int Bookmarks::revision() const
{
    return m_revision;
}

/*
 * Returns: Number of bookmarks and folders.
 */
int Bookmarks::count() const
{
    return static_cast<int>(m_nodes.size());
}

/*
 * Returns: Entries of the bookmarks toolbar (id, folder, title, url).
 */
QVariantList Bookmarks::toolbarItems() const
{
    return itemsOf(0);
}

/*
 * Returns: All entries in display order, each folder followed by its bookmarks
 * (id, parentId, folder, title, url, first, last, children).
 */
QVariantList Bookmarks::rows() const
{
    QVariantList result;

    // Adds one entry with its place among its neighbours
    const auto append = [this, &result](int index, int children)
    {
        QVariantMap map = toMap(m_nodes.at(index));
        map.insert(QStringLiteral("first"), neighbour(index, true) < 0);
        map.insert(QStringLiteral("last"), neighbour(index, false) < 0);
        map.insert(QStringLiteral("children"), children);
        result.append(map);
    };

    for (int i = 0; i < m_nodes.size(); ++i)
    {
        if (m_nodes.at(i).parentId != 0)
        {
            continue;
        }

        QList<int> children;

        for (int j = 0; j < m_nodes.size(); ++j)
        {
            if (m_nodes.at(j).parentId == m_nodes.at(i).id)
            {
                children.append(j);
            }
        }

        append(i, static_cast<int>(children.size()));

        for (const int child : children)
        {
            append(child, 0);
        }
    }

    return result;
}

/*
 * Returns: Places a bookmark can be in (id, title); the toolbar (0) comes first.
 */
QVariantList Bookmarks::folders() const
{
    QVariantList result;
    result.append(QVariantMap{ { QStringLiteral("id"), 0 }, { QStringLiteral("title"), tr("Bookmarks toolbar") } });

    for (const BookmarkNode &node : m_nodes)
    {
        if (node.folder)
        {
            result.append(QVariantMap{ { QStringLiteral("id"), node.id }, { QStringLiteral("title"), node.title } });
        }
    }

    return result;
}

/*
 * Returns: True when the bookmarks toolbar is shown.
 */
bool Bookmarks::toolbarVisible() const
{
    return m_toolbarVisible;
}

/*
 * Shows or hides the bookmarks toolbar.
 *
 * Parameters:
 * - value: True to show it.
 */
void Bookmarks::setToolbarVisible(bool value)
{
    if (value == m_toolbarVisible)
    {
        return;
    }

    m_toolbarVisible = value;
    m_settings_ptr->writeValue(QString::fromLatin1(TOOLBAR_KEY), value);
    emit toolbarVisibleChanged();
}

/*
 * Parameters:
 * - folderId: Folder (0 = toolbar).
 *
 * Returns: Entries of the folder (id, folder, title, url).
 */
QVariantList Bookmarks::itemsOf(int folderId) const
{
    QVariantList result;

    for (const BookmarkNode &node : m_nodes)
    {
        if (node.parentId == folderId)
        {
            result.append(toMap(node));
        }
    }

    return result;
}

/*
 * Parameters:
 * - id: Entry.
 *
 * Returns: The entry (id, parentId, folder, title, url) or an empty map.
 */
QVariantMap Bookmarks::entry(int id) const
{
    const int index = indexOf(id);

    if (index < 0)
    {
        return QVariantMap();
    }

    return toMap(m_nodes.at(index));
}

/*
 * Parameters:
 * - url: Address.
 *
 * Returns: First bookmark with the address or 0.
 */
int Bookmarks::idOf(const QString &url) const
{
    const QString address = normalizeUrl(url);

    if (address.isEmpty())
    {
        return 0;
    }

    for (const BookmarkNode &node : m_nodes)
    {
        if (!node.folder && node.url == address)
        {
            return node.id;
        }
    }

    return 0;
}

/*
 * Checks whether an address can be bookmarked.
 *
 * Parameters:
 * - url: Address.
 *
 * Returns: Empty string when it can, otherwise an error message.
 */
QString Bookmarks::checkAddress(const QString &url) const
{
    if (normalizeUrl(url).isEmpty())
    {
        return tr("Only secure (https://) addresses can be bookmarked.");
    }

    return QString();
}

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
QString Bookmarks::saveBookmark(int id, const QString &title, const QString &url, int folderId)
{
    const QString address = normalizeUrl(url);

    if (address.isEmpty())
    {
        return checkAddress(url);
    }

    const int folderIndex = indexOf(folderId);
    BookmarkNode node;
    node.parentId = folderIndex >= 0 && m_nodes.at(folderIndex).folder ? folderId : 0;
    node.title = normalizeTitle(title);
    node.url = address;

    if (node.title.isEmpty())
    {
        node.title = QUrl(address).host();
    }

    const int index = indexOf(id);

    if (index < 0)
    {
        if (m_nodes.size() >= MAX_NODES)
        {
            return tr("There are too many bookmarks (at most %1).").arg(MAX_NODES);
        }

        node.id = m_nextId++;
        m_nodes.append(node);
    }
    else if (m_nodes.at(index).folder)
    {
        return tr("A folder has no address.");
    }
    else if (m_nodes.at(index).parentId == node.parentId)
    {
        node.id = id;
        m_nodes[index] = node;
    }
    else
    {
        // A bookmark that changes its folder goes to the end of the new one
        node.id = id;
        m_nodes.removeAt(index);
        m_nodes.append(node);
    }

    commit();

    return QString();
}

/*
 * Adds or renames a folder.
 *
 * Parameters:
 * - id: Folder to rename (0 = add a new one).
 * - title: Name of the folder.
 *
 * Returns: Number of the folder, or 0 when the name is empty or the list is full.
 */
int Bookmarks::saveFolder(int id, const QString &title)
{
    const QString name = normalizeTitle(title);
    const int index = indexOf(id);

    if (name.isEmpty())
    {
        return 0;
    }

    if (index >= 0)
    {
        if (!m_nodes.at(index).folder)
        {
            return 0;
        }

        m_nodes[index].title = name;
        commit();

        return id;
    }

    if (m_nodes.size() >= MAX_NODES)
    {
        return 0;
    }

    BookmarkNode node;
    node.id = m_nextId++;
    node.folder = true;
    node.title = name;
    m_nodes.append(node);
    commit();

    return node.id;
}

/*
 * Removes a bookmark, or a folder with its bookmarks.
 *
 * Parameters:
 * - id: Entry to remove.
 */
void Bookmarks::remove(int id)
{
    if (indexOf(id) < 0)
    {
        return;
    }

    m_nodes.removeIf([id](const BookmarkNode &node)
    {
        return node.id == id || node.parentId == id;
    });
    commit();
}

/*
 * Moves an entry one place among its neighbours.
 *
 * Parameters:
 * - id: Entry to move.
 * - up: True to move it towards the start.
 */
void Bookmarks::move(int id, bool up)
{
    const int index = indexOf(id);

    if (index < 0)
    {
        return;
    }

    const int other = neighbour(index, up);

    if (other < 0)
    {
        return;
    }

    m_nodes.swapItemsAt(index, other);
    commit();
}

/*
 * Parameters:
 * - id: Entry.
 *
 * Returns: Position in the list or -1.
 */
int Bookmarks::indexOf(int id) const
{
    for (int i = 0; i < m_nodes.size(); ++i)
    {
        if (m_nodes.at(i).id == id)
        {
            return i;
        }
    }

    return -1;
}

/*
 * Parameters:
 * - index: Position in the list.
 * - up: Direction.
 *
 * Returns: Position of the next entry in the same folder or -1.
 */
int Bookmarks::neighbour(int index, bool up) const
{
    const int step = up ? -1 : 1;

    for (int i = index + step; i >= 0 && i < m_nodes.size(); i += step)
    {
        if (m_nodes.at(i).parentId == m_nodes.at(index).parentId)
        {
            return i;
        }
    }

    return -1;
}

/*
 * Parameters:
 * - node: Entry.
 *
 * Returns: The entry for QML.
 */
QVariantMap Bookmarks::toMap(const BookmarkNode &node)
{
    return { { QStringLiteral("id"), node.id }, { QStringLiteral("parentId"), node.parentId },
             { QStringLiteral("folder"), node.folder }, { QStringLiteral("title"), node.title },
             { QStringLiteral("url"), node.url } };
}

/*
 * Checks an address.
 *
 * Parameters:
 * - text: Address typed by the user or taken from a page.
 *
 * Returns: Encoded https address without user name and password, or an empty string.
 */
QString Bookmarks::normalizeUrl(const QString &text)
{
    QString input = text.trimmed();

    if (input.isEmpty())
    {
        return QString();
    }

    if (!input.contains(QStringLiteral("://")))
    {
        input.prepend(QStringLiteral("https://"));
    }

    const QUrl url(input);

    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty())
    {
        return QString();
    }

    const QString address = url.adjusted(QUrl::RemoveUserInfo).toString(QUrl::FullyEncoded);

    if (address.size() > MAX_URL)
    {
        return QString();
    }

    return address;
}

/*
 * Makes a title fit for one line.
 *
 * Parameters:
 * - text: Title.
 *
 * Returns: The title without line breaks, shortened to the longest allowed length.
 */
QString Bookmarks::normalizeTitle(const QString &text)
{
    return text.simplified().left(MAX_TITLE);
}

/*
 * Reads and decrypts the bookmarks.
 */
void Bookmarks::load()
{
    const QString stored = m_settings_ptr->readValue(QString::fromLatin1(BOOKMARKS_KEY), QString()).toString();

    if (stored.isEmpty())
    {
        return;
    }

    QByteArray plain = protect(QByteArray::fromBase64(stored.toLatin1()), false);
    const QJsonDocument document = QJsonDocument::fromJson(plain);
    SecureZeroMemory(plain.data(), static_cast<SIZE_T>(plain.size()));

    if (!document.isArray())
    {
        // Another Windows account or damaged data: kept aside instead of being overwritten
        m_settings_ptr->writeValue(QString::fromLatin1(UNREADABLE_KEY), stored);

        return;
    }

    const QJsonArray entries = document.array();

    for (const QJsonValue &value : entries)
    {
        const QJsonObject object = value.toObject();
        BookmarkNode node;
        node.id = object.value(QStringLiteral("id")).toInt();
        node.parentId = object.value(QStringLiteral("parent")).toInt();
        node.folder = object.value(QStringLiteral("folder")).toBool();
        node.title = normalizeTitle(object.value(QStringLiteral("title")).toString());
        node.url = node.folder ? QString() : normalizeUrl(object.value(QStringLiteral("url")).toString());

        if (node.id <= 0 || indexOf(node.id) >= 0 || (!node.folder && node.url.isEmpty()) || m_nodes.size() >= MAX_NODES)
        {
            continue;
        }

        m_nextId = qMax(m_nextId, node.id + 1);
        m_nodes.append(node);
    }

    // Entries whose folder is missing, and folders, belong to the toolbar
    for (BookmarkNode &node : m_nodes)
    {
        const int parent = indexOf(node.parentId);

        if (node.folder || parent < 0 || !m_nodes.at(parent).folder)
        {
            node.parentId = 0;
        }
    }
}

/*
 * Encrypts and writes the bookmarks, then tells the user interface.
 */
void Bookmarks::commit()
{
    QJsonArray entries;

    for (const BookmarkNode &node : m_nodes)
    {
        QJsonObject object;
        object.insert(QStringLiteral("id"), node.id);
        object.insert(QStringLiteral("parent"), node.parentId);
        object.insert(QStringLiteral("folder"), node.folder);
        object.insert(QStringLiteral("title"), node.title);
        object.insert(QStringLiteral("url"), node.url);
        entries.append(object);
    }

    if (m_nodes.isEmpty())
    {
        m_settings_ptr->removeValue(QString::fromLatin1(BOOKMARKS_KEY));
    }
    else
    {
        QByteArray plain = QJsonDocument(entries).toJson(QJsonDocument::Compact);
        const QByteArray encrypted = protect(plain, true);
        SecureZeroMemory(plain.data(), static_cast<SIZE_T>(plain.size()));

        // Never written unencrypted: on failure the last stored list stays
        if (!encrypted.isEmpty())
        {
            m_settings_ptr->writeValue(QString::fromLatin1(BOOKMARKS_KEY), QString::fromLatin1(encrypted.toBase64()));
        }
        else
        {
            qWarning("Vapr: the bookmarks could not be encrypted and were not stored");
        }
    }

    ++m_revision;
    emit changed();
}
