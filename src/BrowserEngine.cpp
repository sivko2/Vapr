#include "BrowserEngine.h"

#include "EventLog.h"
#include "InterceptorProxy.h"
#include "RequestInterceptor.h"
#include "SecureMemory.h"
#include "ServoView.h"
#include "Settings.h"
#include "TrustList.h"

#include "../engine/vapr_servo/include/vapr_servo.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QLocale>
#include <QMutexLocker>
#include <QSet>
#include <QSslCertificate>
#include <QSslKey>
#include <QUrl>

#include <cstring>

// Fingerprint shield injected into every frame of every page
static const char *const SHIELD_RESOURCE = ":/qt/qml/Vapr/resources/engine/shield.js";

// Placeholder in the shield script replaced by the noise seed
static const char *const SHIELD_SEED = "__VAPR_SEED__";

// Consent helper that answers cookie banners with the least consent ("Reject all")
static const char *const CONSENT_RESOURCE = ":/qt/qml/Vapr/resources/engine/consent.js";

// Folder (next to Vapr.exe) with the GStreamer plugins that play audio and video
static const char *const GSTREAMER_PLUGINS_FOLDER = "gstreamer-plugins";

// Major version of the Chrome User-Agent Vapr reports (a common, current desktop Chrome)
static const int UNIFORM_CHROME_MAJOR = 143;

// Port of an https address without one
static const int HTTPS_PORT = 443;

// The engine of this process (set by the constructor)
static BrowserEngine *s_instance_ptr = nullptr;

// True when the browser window used the last key a page offered as a shortcut
static bool s_shortcutHandled = false;

/*
 * Returns: True when the host equals one of the domains or is a sub-domain of one.
 *
 * Parameters:
 * - host: Host name (lower case).
 * - domains: Domain list (lower case).
 */
static bool inDomainList(const QString &host, const QStringList &domains)
{
    for (const QString &domain : domains)
    {
        if (host == domain || host.endsWith(QLatin1Char('.') + domain))
        {
            return true;
        }
    }

    return false;
}

// Cookie rules shared with the cookie callback. It runs on Servo's network
// threads, so every member is guarded by the mutex.
class CookiePolicy
{
public:
    // Guards the members below
    QMutex mutex;
    // True when every cookie is refused, also those of trusted sites
    bool blockAll = false;
    // Sites that may use (in-memory, first-party) cookies
    QStringList trusted;
    // Already reported "kind|host" pairs (keeps the log readable)
    QSet<QString> reported;
};

/*
 * Returns: The engine of the callback's user data.
 *
 * Parameters:
 * - user_data_ptr: Engine user data.
 */
static BrowserEngine *engineOf(void *user_data_ptr)
{
    return static_cast<BrowserEngine *>(user_data_ptr);
}

/*
 * Returns: The view of the callback's user data.
 *
 * Parameters:
 * - view_ptr: View user data.
 */
static ServoView *viewOf(void *view_ptr)
{
    return static_cast<ServoView *>(view_ptr);
}

/*
 * Servo has work (any thread).
 *
 * Parameters:
 * - user_data_ptr: Engine user data.
 */
static void onWake(void *user_data_ptr)
{
    engineOf(user_data_ptr)->wake();
}

/*
 * Returns: VaprRequestAction for a request about to be sent.
 *
 * Parameters:
 * - user_data_ptr: Engine user data.
 * - view_ptr: View user data (unused).
 * - url_ptr: Address.
 * - mainFrame: 1 for a page load.
 * - redirect_ptr: Buffer for a redirect address.
 * - redirectSize: Size of the buffer.
 */
static int onRequest(void *user_data_ptr, void *view_ptr, const char *url_ptr, int mainFrame, char *redirect_ptr, int redirectSize)
{
    Q_UNUSED(view_ptr);
    QString redirect;
    const int action = engineOf(user_data_ptr)->decideRequest(QString::fromUtf8(url_ptr), mainFrame != 0, redirect);

    if (action == VAPR_REQUEST_REDIRECT)
    {
        const QByteArray target = redirect.toUtf8();

        if (target.size() >= redirectSize)
        {
            return VAPR_REQUEST_BLOCK;
        }

        std::memcpy(redirect_ptr, target.constData(), static_cast<size_t>(target.size()) + 1);
    }

    return action;
}

/*
 * Returns: 1 when a cookie is stored (network thread).
 *
 * Parameters:
 * - user_data_ptr: Engine user data.
 * - url_ptr: Address the cookie is for.
 * - initiator_ptr: Host of the page that caused it.
 * - name_ptr: Cookie name.
 * - thirdParty: 1 for a third-party cookie.
 * - fromHttp: 1 when it came from an HTTP response.
 */
static int onCookie(void *user_data_ptr, const char *url_ptr, const char *initiator_ptr, const char *name_ptr, int thirdParty, int fromHttp)
{
    Q_UNUSED(fromHttp);

    return engineOf(user_data_ptr)->decideCookie(QString::fromUtf8(url_ptr), QString::fromUtf8(initiator_ptr),
                                                 QString::fromUtf8(name_ptr), thirdParty != 0) ? 1 : 0;
}

/*
 * A page was loaded over TLS (network thread).
 *
 * Parameters:
 * - user_data_ptr: Engine user data.
 * - info_ptr: Details, valid only during the call.
 */
static void onCertificate(void *user_data_ptr, const VaprTlsInfo *info_ptr)
{
    BrowserEngine *engine_ptr = engineOf(user_data_ptr);
    const QString url = QString::fromUtf8(info_ptr->url);
    PageConnection connection;
    connection.protocol = QString::fromUtf8(info_ptr->protocol);
    connection.cipher = QString::fromUtf8(info_ptr->cipher);
    connection.keyExchange = QString::fromUtf8(info_ptr->key_exchange);

    for (int i = 0; i < info_ptr->certificate_count; ++i)
    {
        connection.certificates.append(QByteArray(reinterpret_cast<const char *>(info_ptr->certificates[i]),
                                                  static_cast<qsizetype>(info_ptr->certificate_sizes[i])));
    }

    // The list lives on the main thread
    QMetaObject::invokeMethod(engine_ptr, [engine_ptr, url, connection]()
    {
        engine_ptr->rememberConnection(url, connection);
    }, Qt::QueuedConnection);
}

/*
 * The page's address changed.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - url_ptr: New address.
 */
static void onUrlChanged(void *view_ptr, const char *url_ptr)
{
    const QString url = QString::fromUtf8(url_ptr);

    if (BrowserEngine::instance() != nullptr)
    {
        BrowserEngine::instance()->viewSiteChanged(viewOf(view_ptr), url);
    }

    viewOf(view_ptr)->engineUrlChanged(url);
}

/*
 * The page's title changed.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - title_ptr: New title.
 */
static void onTitleChanged(void *view_ptr, const char *title_ptr)
{
    viewOf(view_ptr)->engineTitleChanged(QString::fromUtf8(title_ptr));
}

/*
 * The load status changed.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - status: VaprLoadStatus.
 */
static void onLoadStatus(void *view_ptr, int status)
{
    viewOf(view_ptr)->engineLoadStatus(status);
}

/*
 * The history changed.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - canGoBack: 1 when there is a page to go back to.
 * - canGoForward: 1 when there is a page to go forward to.
 */
static void onHistoryChanged(void *view_ptr, int canGoBack, int canGoForward)
{
    viewOf(view_ptr)->engineHistoryChanged(canGoBack != 0, canGoForward != 0);
}

/*
 * The page wants another cursor.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - cursor: Servo cursor number.
 */
static void onCursorChanged(void *view_ptr, int cursor)
{
    viewOf(view_ptr)->engineCursorChanged(cursor);
}

/*
 * The page entered or left full screen.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - fullscreen: 1 for full screen.
 */
static void onFullscreenChanged(void *view_ptr, int fullscreen)
{
    viewOf(view_ptr)->engineFullscreenChanged(fullscreen != 0);
}

/*
 * The page's process stopped.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - reason_ptr: Reason.
 */
static void onCrashed(void *view_ptr, const char *reason_ptr)
{
    viewOf(view_ptr)->engineCrashed(QString::fromUtf8(reason_ptr));
}

/*
 * A new frame is ready.
 *
 * Parameters:
 * - view_ptr: View user data.
 */
static void onNewFrame(void *view_ptr)
{
    viewOf(view_ptr)->engineNewFrame();
}

/*
 * Returns: 1 when a tab for a popup was created.
 *
 * Parameters:
 * - view_ptr: View user data of the page that opens the popup.
 * - target_ptr: Receives the new tab's native window and user data.
 */
static int onCreatePopup(void *view_ptr, VaprPopupTarget *target_ptr)
{
    ServoView *popup_ptr = viewOf(view_ptr)->requestPopup();

    if (popup_ptr == nullptr)
    {
        return 0;
    }

    void *window_ptr = popup_ptr->nativeWindow();

    if (window_ptr == nullptr)
    {
        return 0;
    }

    const QSize size = popup_ptr->physicalSize();
    target_ptr->window = window_ptr;
    target_ptr->width = static_cast<uint32_t>(size.width());
    target_ptr->height = static_cast<uint32_t>(size.height());
    target_ptr->scale = static_cast<float>(popup_ptr->scale());
    target_ptr->user_data = popup_ptr;

    return 1;
}

/*
 * The web view of a popup exists.
 *
 * Parameters:
 * - new_view_ptr: View user data of the popup's tab.
 * - handle_ptr: Web view.
 */
static void onPopupCreated(void *new_view_ptr, VaprView *handle_ptr)
{
    viewOf(new_view_ptr)->adopt(handle_ptr);
}

/*
 * The page opened alert(), confirm() or prompt().
 *
 * Parameters:
 * - view_ptr: View user data.
 * - dialogId: Dialog number.
 * - kind: VaprDialogKind.
 * - message_ptr: Text of the page.
 * - default_ptr: Default answer of a prompt().
 */
static void onDialog(void *view_ptr, int dialogId, int kind, const char *message_ptr, const char *default_ptr)
{
    viewOf(view_ptr)->engineDialog(dialogId, kind, QString::fromUtf8(message_ptr), QString::fromUtf8(default_ptr));
}

/*
 * The page opened a <select> list.
 *
 * Parameters:
 * - view_ptr: View user data.
 * - selectId: List number.
 * - options_ptr: One line per option.
 * - selected: Selected line or -1.
 * - x, y: Position below the element in physical pixels.
 */
static void onSelect(void *view_ptr, int selectId, const char *options_ptr, int selected, int x, int y)
{
    viewOf(view_ptr)->engineSelect(selectId, QString::fromUtf8(options_ptr), selected, x, y);
}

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
BrowserEngine::BrowserEngine(Settings *settings_ptr, TrustList *trust_ptr, RequestFilter *filter_ptr,
                             InterceptorProxy *proxy_ptr, EventLog *log_ptr, QObject *parent_ptr)
    : QAbstractListModel(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_trust_ptr(trust_ptr)
    , m_proxy_ptr(proxy_ptr)
    , m_log_ptr(log_ptr)
    , m_interceptor_ptr(new RequestInterceptor(settings_ptr, filter_ptr, log_ptr, this))
    , m_cookies_ptr(std::make_shared<CookiePolicy>())
    , m_engine_ptr(nullptr)
    , m_spinQueued(false)
    , m_nextId(1)
{
    s_instance_ptr = this;
    m_cookies_ptr->trusted = m_trust_ptr->domains();

    // Trust list changes reach the cookie callback at once
    connect(m_trust_ptr, &TrustList::countChanged, this, [this]()
    {
        QMutexLocker lock(&m_cookies_ptr->mutex);
        m_cookies_ptr->trusted = m_trust_ptr->domains();
        m_cookies_ptr->reported.clear();
    });

    // Blocking all cookies applies at once; cookies already in memory are wiped
    m_cookies_ptr->blockAll = m_settings_ptr->blockAllCookies();
    connect(m_settings_ptr, &Settings::blockAllCookiesChanged, this, [this]()
    {
        const bool block = m_settings_ptr->blockAllCookies();

        {
            QMutexLocker lock(&m_cookies_ptr->mutex);
            m_cookies_ptr->blockAll = block;
            m_cookies_ptr->reported.clear();
        }

        if (block && m_engine_ptr != nullptr)
        {
            vapr_engine_clear_cookies(m_engine_ptr);
            m_log_ptr->append(QStringLiteral("cookie-stripped"), QString(), tr("All cookies are blocked: the cookies in memory were wiped"));
        }
    });
}

/*
 * Shuts Servo down.
 */
BrowserEngine::~BrowserEngine()
{
    if (m_engine_ptr != nullptr)
    {
        vapr_engine_destroy(m_engine_ptr);
        m_engine_ptr = nullptr;
    }

    s_instance_ptr = nullptr;
}

/*
 * Returns: The engine (one per process), or null before it exists.
 */
BrowserEngine *BrowserEngine::instance()
{
    return s_instance_ptr;
}

/*
 * Starts Servo, locked to the interceptor proxy.
 *
 * Parameters:
 * - proxyPort: Port of the interceptor proxy on 127.0.0.1.
 *
 * Returns: True when Servo started.
 */
bool BrowserEngine::start(int proxyPort)
{
    if (m_engine_ptr != nullptr)
    {
        return true;
    }

    const QByteArray proxy = QStringLiteral("http://127.0.0.1:%1").arg(proxyPort).toUtf8();
    const QByteArray userAgent = uniformUserAgent().toUtf8();
    const QByteArray plugins = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + QLatin1Char('/') +
                                                        QLatin1String(GSTREAMER_PLUGINS_FOLDER)).toUtf8();

    VaprEngineOptions options = {};
    options.proxy = proxy.constData();
    options.user_agent = userAgent.constData();
    options.gstreamer_plugins = plugins.constData();

    VaprCallbacks callbacks = {};
    callbacks.user_data = this;
    callbacks.wake = onWake;
    callbacks.request = onRequest;
    callbacks.cookie = onCookie;
    callbacks.certificate = onCertificate;
    callbacks.url_changed = onUrlChanged;
    callbacks.title_changed = onTitleChanged;
    callbacks.load_status = onLoadStatus;
    callbacks.history_changed = onHistoryChanged;
    callbacks.cursor_changed = onCursorChanged;
    callbacks.fullscreen_changed = onFullscreenChanged;
    callbacks.crashed = onCrashed;
    callbacks.new_frame = onNewFrame;
    callbacks.create_popup = onCreatePopup;
    callbacks.popup_created = onPopupCreated;
    callbacks.dialog = onDialog;
    callbacks.select = onSelect;

    m_engine_ptr = vapr_engine_create(&options, &callbacks);

    if (m_engine_ptr == nullptr)
    {
        return false;
    }

    // Fingerprint shield: uniform navigator and screen, canvas/WebGL/audio noise, no WebRTC
    QFile shield(QString::fromLatin1(SHIELD_RESOURCE));

    if (shield.open(QIODevice::ReadOnly))
    {
        const QString source = QString::fromUtf8(shield.readAll()).replace(QString::fromLatin1(SHIELD_SEED), SecureMemory::randomToken(8));
        vapr_engine_add_user_script(m_engine_ptr, source.toUtf8().constData());
    }

    // Consent helper: answers cookie banners with "Reject all"
    QFile consent(QString::fromLatin1(CONSENT_RESOURCE));

    if (consent.open(QIODevice::ReadOnly))
    {
        vapr_engine_add_user_script(m_engine_ptr, consent.readAll().constData());
    }

    return true;
}

/*
 * Parameters:
 * - parent: Unused for a flat list.
 *
 * Returns: Number of sessions.
 */
int BrowserEngine::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
    {
        return 0;
    }

    return static_cast<int>(m_sessions.size());
}

/*
 * Parameters:
 * - index: Row of the session.
 * - role: Requested role.
 *
 * Returns: Data for the role.
 */
QVariant BrowserEngine::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_sessions.size())
    {
        return QVariant();
    }

    const BrowserSession &session = m_sessions.at(index.row());

    switch (role)
    {
    case SessionIdRole:
        return session.id;

    case StartedRole:
        return session.started.toString(QStringLiteral("HH:mm:ss"));

    case TabsRole:
        return session.tabs;

    default:
        return QVariant();
    }
}

/*
 * Returns: Role names for QML.
 */
QHash<int, QByteArray> BrowserEngine::roleNames() const
{
    return
    {
        { SessionIdRole, "sessionId" },
        { StartedRole, "started" },
        { TabsRole, "tabs" }
    };
}

/*
 * Returns: Engine name and version.
 */
QString BrowserEngine::engineName() const
{
    return tr("Servo %1").arg(QStringLiteral("0.9"));
}

/*
 * Returns: Number of running sessions.
 */
int BrowserEngine::sessionCount() const
{
    return static_cast<int>(m_sessions.size());
}

/*
 * Opens an address in a new tab; opens the private window first when it is closed.
 *
 * Parameters:
 * - address: Address typed by the user (may be empty).
 *
 * Returns: Empty string on success, otherwise an error message.
 */
QString BrowserEngine::newSession(const QString &address)
{
    // Without the interceptor Servo would have no (filtered) network at all
    if (!m_proxy_ptr->running() || m_engine_ptr == nullptr)
    {
        return tr("The network interceptor or the web engine is not running.");
    }

    const QString url = secureAddress(address);

    if (!address.trimmed().isEmpty() && url.isEmpty())
    {
        return tr("Only secure (https://) addresses can be opened.");
    }

    // Only one private window exists: while it is open, everything else opens in a new tab of it
    if (!m_sessions.isEmpty())
    {
        emit tabRequested(m_sessions.constFirst().id, url);

        return QString();
    }

    BrowserSession session;
    session.id = m_nextId++;
    session.started = QDateTime::currentDateTime();

    const int row = static_cast<int>(m_sessions.size());
    beginInsertRows(QModelIndex(), row, row);
    m_sessions.append(session);
    endInsertRows();
    emit sessionCountChanged();

    m_log_ptr->append(QStringLiteral("session"), url.isEmpty() ? QString() : QUrl(url).host(),
                      tr("Private session #%1 started").arg(session.id));
    emit sessionRequested(session.id, url);

    return QString();
}

/*
 * Called by a browser window when it closed.
 *
 * Parameters:
 * - sessionId: Session number.
 */
void BrowserEngine::sessionClosed(int sessionId)
{
    const int row = rowOf(sessionId);

    if (row < 0)
    {
        return;
    }

    beginRemoveRows(QModelIndex(), row, row);
    m_sessions.removeAt(row);
    endRemoveRows();
    emit sessionCountChanged();

    // Servo keeps one memory-only cookie jar: it is emptied when the last window closes
    if (m_sessions.isEmpty() && m_engine_ptr != nullptr)
    {
        vapr_engine_clear_cookies(m_engine_ptr);
        m_connections.clear();
        QMutexLocker lock(&m_cookies_ptr->mutex);
        m_cookies_ptr->reported.clear();
    }

    m_log_ptr->append(QStringLiteral("session"), QString(), tr("Private session #%1 ended").arg(sessionId));
}

/*
 * Called by a browser window when its number of tabs changed.
 *
 * Parameters:
 * - sessionId: Session number.
 * - tabs: Number of open tabs.
 */
void BrowserEngine::setTabCount(int sessionId, int tabs)
{
    const int row = rowOf(sessionId);

    if (row < 0 || m_sessions.at(row).tabs == tabs)
    {
        return;
    }

    m_sessions[row].tabs = tabs;
    const QModelIndex changed = index(row);
    emit dataChanged(changed, changed, { TabsRole });
}

/*
 * Closes a session: its window and its tabs.
 *
 * Parameters:
 * - sessionId: Session number.
 */
void BrowserEngine::burnSession(int sessionId)
{
    if (rowOf(sessionId) >= 0)
    {
        emit burnRequested(sessionId);
    }
}

/*
 * Closes every session.
 */
void BrowserEngine::burnAll()
{
    const QList<BrowserSession> sessions = m_sessions;

    for (const BrowserSession &session : sessions)
    {
        emit burnRequested(session.id);
    }
}

/*
 * Brings the window of a session to the front.
 *
 * Parameters:
 * - sessionId: Session number.
 */
void BrowserEngine::showSession(int sessionId)
{
    if (rowOf(sessionId) >= 0)
    {
        emit showRequested(sessionId);
    }
}

/*
 * Turns address bar input into an HTTPS address or a search.
 *
 * Parameters:
 * - text: Address typed by the user.
 *
 * Returns: https:// URL, or empty when the input cannot be opened securely.
 */
QString BrowserEngine::addressFor(const QString &text) const
{
    return secureAddress(text);
}

/*
 * Writes an entry to the event log (used by the browser windows).
 *
 * Parameters:
 * - kind: Event kind.
 * - host: Host name (may be empty).
 * - detail: Event text.
 */
void BrowserEngine::log(const QString &kind, const QString &host, const QString &detail)
{
    m_log_ptr->append(kind, host, detail);
}

/*
 * Tells the page that sent a key that a browser shortcut used it.
 */
void BrowserEngine::markShortcutHandled()
{
    s_shortcutHandled = true;
}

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
VaprView *BrowserEngine::createView(ServoView *view_ptr, void *window_ptr, const QSize &size, qreal scale, const QString &url)
{
    if (m_engine_ptr == nullptr)
    {
        return nullptr;
    }

    return vapr_view_create(m_engine_ptr, window_ptr, static_cast<uint32_t>(size.width()), static_cast<uint32_t>(size.height()),
                            static_cast<float>(scale), url.isEmpty() ? nullptr : url.toUtf8().constData(), view_ptr);
}

/*
 * Destroys a web view; the site it showed is wiped when no other tab shows it.
 *
 * Parameters:
 * - view_ptr: Item that owned the view.
 * - handle_ptr: Web view.
 */
void BrowserEngine::destroyView(ServoView *view_ptr, VaprView *handle_ptr)
{
    if (handle_ptr != nullptr)
    {
        vapr_view_destroy(handle_ptr);
    }

    const QString site = m_viewSites.take(view_ptr);
    releaseSite(site);
}

/*
 * Records the site a view shows and wipes the site it left when no other tab shows it.
 *
 * Parameters:
 * - view_ptr: View.
 * - url: New address of the view.
 */
void BrowserEngine::viewSiteChanged(ServoView *view_ptr, const QString &url)
{
    const QString site = siteOf(QUrl(url).host());
    const QString previous = m_viewSites.value(view_ptr);
    m_viewSites.insert(view_ptr, site);

    if (previous != site)
    {
        releaseSite(previous);
    }
}

/*
 * Wipes the cookies and storage of a site that no tab shows any more (trusted sites keep theirs).
 *
 * Parameters:
 * - site: Registrable domain.
 */
void BrowserEngine::releaseSite(const QString &site)
{
    if (site.isEmpty() || m_engine_ptr == nullptr)
    {
        return;
    }

    for (auto it = m_viewSites.constBegin(); it != m_viewSites.constEnd(); ++it)
    {
        if (it.value() == site)
        {
            return;
        }
    }

    {
        QMutexLocker lock(&m_cookies_ptr->mutex);

        if (inDomainList(site, m_cookies_ptr->trusted))
        {
            return;
        }

        m_cookies_ptr->reported.remove(QStringLiteral("cookie-stripped|") + site);
    }

    vapr_engine_clear_site(m_engine_ptr, site.toUtf8().constData());
    m_log_ptr->append(QStringLiteral("cookie-stripped"), site, tr("Cookies and site storage wiped: no tab shows the site any more"));
}

/*
 * Returns: Registrable domain (eTLD+1) of a host, or the host itself.
 *
 * Parameters:
 * - host: Host name.
 */
QString BrowserEngine::siteOf(const QString &host)
{
    if (host.isEmpty())
    {
        return QString();
    }

    char buffer[256];
    const int length = vapr_site_of(host.toUtf8().constData(), buffer, static_cast<int>(sizeof(buffer)));

    return length > 0 ? QString::fromUtf8(buffer, length) : host.toLower();
}

/*
 * Loads an address in a web view.
 *
 * Parameters:
 * - handle_ptr: Web view.
 * - url: Address.
 */
void BrowserEngine::loadView(VaprView *handle_ptr, const QString &url)
{
    if (handle_ptr != nullptr)
    {
        vapr_view_load(handle_ptr, url.toUtf8().constData());
    }
}

/*
 * Closes every session (exit path).
 */
void BrowserEngine::shutdown()
{
    burnAll();
}

/*
 * Turns user input into an HTTPS address.
 *
 * Parameters:
 * - address: Address typed by the user.
 *
 * Returns: https:// URL or empty when the input is empty or not secure.
 */
QString BrowserEngine::secureAddress(const QString &address)
{
    QString text = address.trimmed();

    if (text.isEmpty())
    {
        return QString();
    }

    if (text.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive))
    {
        text = QStringLiteral("https://") + text.mid(7);
    }
    else if (!text.contains(QStringLiteral("://")))
    {
        // Words without a dot become a search
        if (!text.contains(QLatin1Char('.')) || text.contains(QLatin1Char(' ')))
        {
            return QStringLiteral("https://duckduckgo.com/?q=") + QString::fromLatin1(QUrl::toPercentEncoding(text));
        }

        text.prepend(QStringLiteral("https://"));
    }

    const QUrl url(text);

    if (!url.isValid() || url.scheme().toLower() != QLatin1String("https"))
    {
        return QString();
    }

    return url.toString(QUrl::FullyEncoded);
}

/*
 * Resets the "shortcut used" flag before a key is offered to the browser window.
 *
 * Parameters:
 * - handled: New value.
 */
void BrowserEngine::setShortcutHandled(bool handled)
{
    s_shortcutHandled = handled;
}

/*
 * Returns: True when the browser window used the last offered key.
 */
bool BrowserEngine::shortcutHandled()
{
    return s_shortcutHandled;
}

/*
 * Lets Servo do its pending work (queued by the wake callback).
 */
void BrowserEngine::spin()
{
    m_spinQueued.store(false);

    if (m_engine_ptr != nullptr)
    {
        vapr_engine_spin(m_engine_ptr);
    }
}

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
int BrowserEngine::decideRequest(const QString &url, bool mainFrame, QString &redirect)
{
    const RequestDecision decision = m_interceptor_ptr->decide(url, mainFrame);

    if (decision.action == RequestAction::Block)
    {
        return VAPR_REQUEST_BLOCK;
    }

    if (decision.action == RequestAction::Redirect)
    {
        redirect = decision.redirect;

        return VAPR_REQUEST_REDIRECT;
    }

    // Analytics trackers get fresh random decoy cookies before the request is sent
    if (decision.decoy && m_engine_ptr != nullptr)
    {
        const QUrl address(url);
        const QByteArray origin = (QStringLiteral("https://") + address.host() + QLatin1Char('/')).toUtf8();
        const QList<QByteArray> cookies = RequestInterceptor::decoySetCookies();

        for (const QByteArray &cookie : cookies)
        {
            vapr_engine_set_cookie(m_engine_ptr, origin.constData(), cookie.constData());
        }
    }

    return VAPR_REQUEST_ALLOW;
}

/*
 * Describes one certificate for the user interface.
 *
 * Parameters:
 * - der: Certificate in DER form.
 *
 * Returns: subject, organization, issuer, issuerOrganization, validFrom, validUntil, key, serial,
 * sha256 and names, all as text.
 */
static QVariantMap describeCertificate(const QByteArray &der)
{
    const QSslCertificate certificate(der, QSsl::Der);
    const QLocale locale;

    // First usable name of the subject or issuer
    const auto firstOf = [](const QStringList &common, const QStringList &organization)
    {
        return common.isEmpty() ? organization.join(QStringLiteral(", ")) : common.join(QStringLiteral(", "));
    };

    const QStringList organization = certificate.subjectInfo(QSslCertificate::Organization);
    const QStringList issuerOrganization = certificate.issuerInfo(QSslCertificate::Organization);
    const QStringList names = certificate.subjectAlternativeNames().values(QSsl::DnsEntry);
    QString subject = firstOf(certificate.subjectInfo(QSslCertificate::CommonName), organization);

    // Some certificates name the site only in the list of alternative names
    if (subject.isEmpty() && !names.isEmpty())
    {
        subject = names.last();
    }

    if (subject.isEmpty())
    {
        subject = BrowserEngine::tr("(no name)");
    }

    const qint64 daysLeft = QDateTime::currentDateTime().daysTo(certificate.expiryDate());
    const QSslKey key = certificate.publicKey();
    QString keyText;

    if (!key.isNull())
    {
        QString algorithm;

        switch (key.algorithm())
        {
        case QSsl::Rsa:
            algorithm = QStringLiteral("RSA");
            break;

        case QSsl::Ec:
            algorithm = QStringLiteral("ECC");
            break;

        default:
            algorithm = BrowserEngine::tr("Other");
            break;
        }

        keyText = key.length() > 0 ? BrowserEngine::tr("%1, %2 bits").arg(algorithm).arg(key.length()) : algorithm;
    }

    QStringList sortedNames = names;
    sortedNames.sort();
    const QByteArray fingerprint = QCryptographicHash::hash(der, QCryptographicHash::Sha256).toHex(':').toUpper();

    return { { QStringLiteral("subject"), subject },
             { QStringLiteral("organization"), organization.join(QStringLiteral(", ")) },
             { QStringLiteral("issuer"), firstOf(certificate.issuerInfo(QSslCertificate::CommonName), issuerOrganization) },
             { QStringLiteral("issuerOrganization"), issuerOrganization.join(QStringLiteral(", ")) },
             { QStringLiteral("validFrom"), locale.toString(certificate.effectiveDate().toLocalTime(), QLocale::ShortFormat) },
             { QStringLiteral("validUntil"), BrowserEngine::tr("%1 (%2 days left)")
                   .arg(locale.toString(certificate.expiryDate().toLocalTime(), QLocale::ShortFormat)).arg(daysLeft) },
             { QStringLiteral("key"), keyText },
             { QStringLiteral("serial"), QString::fromLatin1(certificate.serialNumber()).toUpper() },
             { QStringLiteral("sha256"), QString::fromLatin1(fingerprint) },
             { QStringLiteral("names"), sortedNames.join(QStringLiteral(", ")) } };
}

/*
 * Remembers the TLS connection of a loaded page (in memory, until the private window closes).
 *
 * Parameters:
 * - url: Address of the page.
 * - connection: Protocol and certificates.
 */
void BrowserEngine::rememberConnection(const QString &url, const PageConnection &connection)
{
    // A late answer after the window has closed is not kept
    if (m_sessions.isEmpty() || connection.certificates.isEmpty())
    {
        return;
    }

    m_connections.insert(serverOf(url), connection);
}

/*
 * Parameters:
 * - url: Address of a page.
 *
 * Returns: Connection and certificates of the page's server (host, available, protocol,
 * cipher, keyExchange, certificates).
 */
QVariantMap BrowserEngine::certificateOf(const QString &url) const
{
    const auto it = m_connections.constFind(serverOf(url));
    QVariantMap result;
    QVariantList certificates;
    result.insert(QStringLiteral("host"), QUrl(url).host());
    result.insert(QStringLiteral("available"), it != m_connections.constEnd());

    if (it != m_connections.constEnd())
    {
        for (const QByteArray &der : it->certificates)
        {
            certificates.append(describeCertificate(der));
        }

        // "TLS13_AES_128_GCM_SHA256" is Servo's spelling of the standard name
        QString cipher = it->cipher;
        cipher.replace(QStringLiteral("TLS13_"), QStringLiteral("TLS_"));
        result.insert(QStringLiteral("protocol"), it->protocol);
        result.insert(QStringLiteral("cipher"), cipher);
        result.insert(QStringLiteral("keyExchange"), it->keyExchange);
    }

    result.insert(QStringLiteral("certificates"), certificates);

    return result;
}

/*
 * Returns: "host:port" of an address.
 *
 * Parameters:
 * - url: Address.
 */
QString BrowserEngine::serverOf(const QString &url)
{
    const QUrl address(url);

    return address.host().toLower() + QLatin1Char(':') + QString::number(address.port(HTTPS_PORT));
}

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
bool BrowserEngine::decideCookie(const QString &url, const QString &initiator, const QString &name, bool thirdParty)
{
    Q_UNUSED(name);
    const QString host = QUrl(url).host().toLower();
    QString kind;
    QString detail;
    bool allow = false;

    {
        QMutexLocker lock(&m_cookies_ptr->mutex);

        // A site's own cookies live in memory while a tab shows the site (releaseSite wipes them)
        if (m_cookies_ptr->blockAll)
        {
            kind = QStringLiteral("cookie-stripped");
            detail = QStringLiteral("Cookies blocked (all cookies are blocked in Settings)");
        }
        else if (thirdParty)
        {
            kind = QStringLiteral("cookie-stripped");
            detail = QStringLiteral("Third-party cookies blocked (on %1)").arg(initiator);
        }
        else
        {
            allow = true;
        }

        const QString key = kind + QLatin1Char('|') + host;

        if (kind.isEmpty() || m_cookies_ptr->reported.contains(key))
        {
            kind.clear();
        }
        else
        {
            m_cookies_ptr->reported.insert(key);
        }
    }

    // The callback runs on a network thread: the log lives on the main thread
    if (!kind.isEmpty())
    {
        EventLog *log_ptr = m_log_ptr;
        QMetaObject::invokeMethod(log_ptr, [log_ptr, kind, host, detail]()
        {
            log_ptr->append(kind, host, detail);
        }, Qt::QueuedConnection);
    }

    return allow;
}

/*
 * Asks Servo to call spin() soon (any thread).
 */
void BrowserEngine::wake()
{
    if (m_spinQueued.exchange(true))
    {
        return;
    }

    QMetaObject::invokeMethod(this, &BrowserEngine::spin, Qt::QueuedConnection);
}

/*
 * Returns: Row of a session or -1.
 *
 * Parameters:
 * - sessionId: Session number.
 */
int BrowserEngine::rowOf(int sessionId) const
{
    for (int row = 0; row < m_sessions.size(); ++row)
    {
        if (m_sessions.at(row).id == sessionId)
        {
            return row;
        }
    }

    return -1;
}

/*
 * Returns: Uniform User-Agent string (the same for every Vapr user).
 */
QString BrowserEngine::uniformUserAgent()
{
    // Chrome's reduced User-Agent: the most common desktop browser, so Vapr blends in
    return QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
                          "Chrome/%1.0.0.0 Safari/537.36").arg(UNIFORM_CHROME_MAJOR);
}
