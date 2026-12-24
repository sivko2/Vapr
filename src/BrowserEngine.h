#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QSize>
#include <QString>

#include <atomic>
#include <memory>

class CookiePolicy;
class EventLog;
class InterceptorProxy;
class RequestFilter;
class RequestInterceptor;
class ServoView;
class Settings;
class TrustList;
struct VaprEngine;
struct VaprView;

// TLS connection of a loaded page
struct PageConnection
{
    // Protocol, cipher suite and key exchange group
    QString protocol;
    QString cipher;
    QString keyExchange;
    // Certificates in DER form, the one of the server first
    QList<QByteArray> certificates;
};

// One private browsing session: a Vapr browser window with its tabs.
struct BrowserSession
{
    // Session number shown to the user
    int id = 0;
    // Start time
    QDateTime started;
    // Number of open tabs
    int tabs = 0;
};

// The web engine of Vapr: Servo (vapr_servo.dll), drawn into native child
// windows inside Vapr's own QML browser windows. Locks Servo to the
// interceptor proxy, decides about every request and cookie, injects the
// fingerprint shield and the consent helper, and is the list model of the
// running sessions (browser windows). Nothing is stored on disk.
class BrowserEngine : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString engineName READ engineName CONSTANT)
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionCountChanged)

public:
    // Model roles
    enum Roles
    {
        SessionIdRole = Qt::UserRole + 1,   // Session number
        StartedRole,                        // Start time text
        TabsRole                            // Number of open tabs
    };

    /*
     * Creates the engine (Servo starts with start()).
     *
     * Parameters:
     * - settings_ptr: User settings.
     * - trust_ptr: Cookie trust list.
     * - filter_ptr: Request filter (blocked and decoy domains).
     * - proxy_ptr: Interceptor proxy Servo is locked to.
     * - log_ptr: Event log.
     * - parent_ptr: Owning QObject.
     */
    BrowserEngine(Settings *settings_ptr, TrustList *trust_ptr, RequestFilter *filter_ptr,
                  InterceptorProxy *proxy_ptr, EventLog *log_ptr, QObject *parent_ptr = nullptr);

    /*
     * Shuts Servo down.
     */
    ~BrowserEngine() override;

    /*
     * Returns: The engine (one per process), or null before it exists.
     */
    static BrowserEngine *instance();

    /*
     * Starts Servo, locked to the interceptor proxy.
     *
     * Parameters:
     * - proxyPort: Port of the interceptor proxy on 127.0.0.1.
     *
     * Returns: True when Servo started.
     */
    bool start(int proxyPort);

    /*
     * Parameters:
     * - parent: Unused for a flat list.
     *
     * Returns: Number of sessions.
     */
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    /*
     * Parameters:
     * - index: Row of the session.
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
     * Returns: Engine name and version.
     */
    QString engineName() const;

    /*
     * Returns: Number of running sessions.
     */
    int sessionCount() const;

    /*
     * Opens an address in a new tab; opens the private window first when it is closed.
     *
     * Parameters:
     * - address: Address typed by the user (may be empty).
     *
     * Returns: Empty string on success, otherwise an error message.
     */
    Q_INVOKABLE QString newSession(const QString &address = QString());

    /*
     * Called by a browser window when it closed.
     *
     * Parameters:
     * - sessionId: Session number.
     */
    Q_INVOKABLE void sessionClosed(int sessionId);

    /*
     * Called by a browser window when its number of tabs changed.
     *
     * Parameters:
     * - sessionId: Session number.
     * - tabs: Number of open tabs.
     */
    Q_INVOKABLE void setTabCount(int sessionId, int tabs);

    /*
     * Closes a session: its window and its tabs.
     *
     * Parameters:
     * - sessionId: Session number.
     */
    Q_INVOKABLE void burnSession(int sessionId);

    /*
     * Closes every session.
     */
    Q_INVOKABLE void burnAll();

    /*
     * Brings the window of a session to the front.
     *
     * Parameters:
     * - sessionId: Session number.
     */
    Q_INVOKABLE void showSession(int sessionId);

    /*
     * Turns address bar input into an HTTPS address or a search.
     *
     * Parameters:
     * - text: Address typed by the user.
     *
     * Returns: https:// URL, or empty when the input cannot be opened securely.
     */
    Q_INVOKABLE QString addressFor(const QString &text) const;

    /*
     * Writes an entry to the event log (used by the browser windows).
     *
     * Parameters:
     * - kind: Event kind.
     * - host: Host name (may be empty).
     * - detail: Event text.
     */
    Q_INVOKABLE void log(const QString &kind, const QString &host, const QString &detail);

    /*
     * Tells the page that sent a key that a browser shortcut used it
     * (called by BrowserWindow.qml while handling ServoView.shortcutPressed).
     */
    Q_INVOKABLE void markShortcutHandled();

    /*
     * Creates a web view drawn into a native child window.
     *
     * Parameters:
     * - view_ptr: Item that owns the view (receives its events).
     * - window_ptr: Native child window (HWND).
     * - size: Size of the window in physical pixels.
     * - scale: Device pixels per item pixel.
     * - url: Address to load (may be empty).
     *
     * Returns: The web view, or null.
     */
    VaprView *createView(ServoView *view_ptr, void *window_ptr, const QSize &size, qreal scale, const QString &url);

    /*
     * Destroys a web view; the site it showed is wiped when no other tab shows it.
     *
     * Parameters:
     * - view_ptr: Item that owned the view.
     * - handle_ptr: Web view.
     */
    void destroyView(ServoView *view_ptr, VaprView *handle_ptr);

    /*
     * Records the site a view shows and wipes the site it left when no other tab shows it.
     *
     * Parameters:
     * - view_ptr: View.
     * - url: New address of the view.
     */
    void viewSiteChanged(ServoView *view_ptr, const QString &url);

    /*
     * Loads an address in a web view.
     *
     * Parameters:
     * - handle_ptr: Web view.
     * - url: Address.
     */
    void loadView(VaprView *handle_ptr, const QString &url);

    /*
     * Closes every session (exit path).
     */
    void shutdown();

    /*
     * Turns user input into an HTTPS address.
     *
     * Parameters:
     * - address: Address typed by the user.
     *
     * Returns: https:// URL or empty when the input is empty or not secure.
     */
    static QString secureAddress(const QString &address);

    /*
     * Resets the "shortcut used" flag before a key is offered to the browser window.
     *
     * Parameters:
     * - handled: New value.
     */
    static void setShortcutHandled(bool handled);

    /*
     * Returns: True when the browser window used the last offered key.
     */
    static bool shortcutHandled();

    /*
     * Lets Servo do its pending work (queued by the wake callback).
     */
    void spin();

    /*
     * Decides about a request (Servo's request callback).
     *
     * Parameters:
     * - url: Address of the request.
     * - mainFrame: True for a page load.
     * - redirect: Receives the address to load instead.
     *
     * Returns: VaprRequestAction.
     */
    int decideRequest(const QString &url, bool mainFrame, QString &redirect);

    /*
     * Decides whether a cookie is stored (Servo's cookie callback, network thread).
     *
     * Parameters:
     * - url: Address the cookie is for.
     * - initiator: Host of the page that caused it.
     * - name: Cookie name.
     * - thirdParty: True for a third-party cookie.
     *
     * Returns: True to store it.
     */
    bool decideCookie(const QString &url, const QString &initiator, const QString &name, bool thirdParty);

    /*
     * Remembers the TLS connection of a loaded page (in memory, until the private window closes).
     *
     * Parameters:
     * - url: Address of the page.
     * - connection: Protocol and certificates.
     */
    void rememberConnection(const QString &url, const PageConnection &connection);

    /*
     * Parameters:
     * - url: Address of a page.
     *
     * Returns: Connection and certificates of the page's server (host, available, protocol,
     * cipher, keyExchange, certificates).
     */
    Q_INVOKABLE QVariantMap certificateOf(const QString &url) const;

    /*
     * Asks Servo to call spin() soon (any thread).
     */
    void wake();

signals:
    // Emitted when the number of sessions changes
    void sessionCountChanged();
    // Asks the user interface to open the window of a new session
    void sessionRequested(int sessionId, const QString &url);
    // Asks the open private window for a new tab ("" = start page)
    void tabRequested(int sessionId, const QString &url);
    // Asks the user interface to close the window of a session
    void burnRequested(int sessionId);
    // Asks the user interface to show the window of a session
    void showRequested(int sessionId);
    // Announces a download the user started (Servo has no downloads yet; kept for the user interface)
    void downloadStarted(const QString &fileName, const QString &folder);

private:
    /*
     * Returns: Row of a session or -1.
     *
     * Parameters:
     * - sessionId: Session number.
     */
    int rowOf(int sessionId) const;

    /*
     * Returns: Uniform User-Agent string (the same for every Vapr user).
     */
    static QString uniformUserAgent();

    /*
     * Wipes the cookies and storage of a site that no tab shows any more (trusted sites keep theirs).
     *
     * Parameters:
     * - site: Registrable domain.
     */
    void releaseSite(const QString &site);

    /*
     * Returns: Registrable domain (eTLD+1) of a host, or the host itself.
     *
     * Parameters:
     * - host: Host name.
     */
    static QString siteOf(const QString &host);

    /*
     * Returns: "host:port" of an address.
     *
     * Parameters:
     * - url: Address.
     */
    static QString serverOf(const QString &url);

    // User settings
    Settings *m_settings_ptr;
    // Cookie trust list
    TrustList *m_trust_ptr;
    // Interceptor proxy
    InterceptorProxy *m_proxy_ptr;
    // Event log
    EventLog *m_log_ptr;
    // Request policy
    RequestInterceptor *m_interceptor_ptr;
    // Cookie rules shared with the cookie callback (network thread)
    std::shared_ptr<CookiePolicy> m_cookies_ptr;
    // Servo (null until started)
    VaprEngine *m_engine_ptr;
    // True while a spin is queued
    std::atomic<bool> m_spinQueued;
    // Site (registrable domain) each view shows
    QHash<ServoView *, QString> m_viewSites;
    // TLS connection of every server that delivered a page ("host:port"), memory only
    QHash<QString, PageConnection> m_connections;
    // Running sessions
    QList<BrowserSession> m_sessions;
    // Number given to the next session
    int m_nextId;
};
