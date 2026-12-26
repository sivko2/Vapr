#include "Settings.h"

// Registry location of the settings
static const char *const SETTINGS_PATH = "HKEY_CURRENT_USER\\Software\\Vapr\\Vapr";

// DNS-over-HTTPS endpoints (IP literals: no plain DNS lookup is needed to reach them)
static const char *const DOH_URLS[] =
{
    "https://1.1.1.1/dns-query",
    "https://9.9.9.9/dns-query"
};

// Number of DNS-over-HTTPS providers
static const int DOH_COUNT = 2;

// Smallest window side that is remembered (smaller values are ignored)
static const int WINDOW_MIN_SIDE = 200;

// Largest window side that is remembered (larger values are ignored)
static const int WINDOW_MAX_SIDE = 16384;

// Generation of the stored window sizes: sizes of an older generation are dropped once,
// so the windows open at their default size (85% of the screen) again
static const int WINDOW_SIZE_GENERATION = 2;

/*
 * Checks a window size read from the registry or reported by a window.
 *
 * Parameters:
 * - size: Size to check.
 *
 * Returns: The size when it is plausible, otherwise an invalid size.
 */
static QSize plausibleWindowSize(const QSize &size)
{
    if (size.width() < WINDOW_MIN_SIDE || size.height() < WINDOW_MIN_SIDE
        || size.width() > WINDOW_MAX_SIDE || size.height() > WINDOW_MAX_SIDE)
    {
        return QSize();
    }

    return size;
}

/*
 * Loads the settings from the registry.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
Settings::Settings(QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_store(QString::fromLatin1(SETTINGS_PATH), QSettings::NativeFormat)
{
    m_darkMode = m_store.value(QStringLiteral("DarkMode"), false).toBool();
    m_dohProvider = qBound(0, m_store.value(QStringLiteral("DohProvider"), 0).toInt(), DOH_COUNT - 1);
    m_route = qBound(0, m_store.value(QStringLiteral("Route"), 0).toInt(), static_cast<int>(RouteVpn));
    m_socksHost = m_store.value(QStringLiteral("SocksHost"), QStringLiteral("127.0.0.1")).toString();
    m_socksPort = qBound(1, m_store.value(QStringLiteral("SocksPort"), 1080).toInt(), 65535);
    m_strictTls13 = m_store.value(QStringLiteral("StrictTls13"), false).toBool();
    m_blockAllCookies = m_store.value(QStringLiteral("BlockAllCookies"), false).toBool();
    m_decoyCookies = m_store.value(QStringLiteral("DecoyCookies"), true).toBool();

    if (m_store.value(QStringLiteral("WindowSizeGeneration"), 0).toInt() < WINDOW_SIZE_GENERATION)
    {
        const QStringList sizeKeys = { QStringLiteral("MainWindowWidth"), QStringLiteral("MainWindowHeight"),
                                       QStringLiteral("MainWindowMaximized"), QStringLiteral("BrowserWindowWidth"),
                                       QStringLiteral("BrowserWindowHeight"), QStringLiteral("BrowserWindowMaximized") };

        for (const QString &key : sizeKeys)
        {
            m_store.remove(key);
        }

        m_store.setValue(QStringLiteral("WindowSizeGeneration"), WINDOW_SIZE_GENERATION);
    }

    m_mainWindowSize = plausibleWindowSize(QSize(m_store.value(QStringLiteral("MainWindowWidth"), 0).toInt(),
                                                 m_store.value(QStringLiteral("MainWindowHeight"), 0).toInt()));
    m_mainWindowMaximized = m_store.value(QStringLiteral("MainWindowMaximized"), false).toBool();
    m_browserWindowSize = plausibleWindowSize(QSize(m_store.value(QStringLiteral("BrowserWindowWidth"), 0).toInt(),
                                                    m_store.value(QStringLiteral("BrowserWindowHeight"), 0).toInt()));
    m_browserWindowMaximized = m_store.value(QStringLiteral("BrowserWindowMaximized"), false).toBool();

    connect(this, &Settings::routeChanged, this, &Settings::routeDescriptionChanged);
    connect(this, &Settings::socksHostChanged, this, &Settings::routeDescriptionChanged);
    connect(this, &Settings::socksPortChanged, this, &Settings::routeDescriptionChanged);
    connect(this, &Settings::dohProviderChanged, this, &Settings::routeDescriptionChanged);
}

/*
 * Returns: True when the dark theme is used.
 */
bool Settings::darkMode() const
{
    return m_darkMode;
}

/*
 * Switches the dark theme.
 *
 * Parameters:
 * - value: True for dark mode.
 */
void Settings::setDarkMode(bool value)
{
    if (value == m_darkMode)
    {
        return;
    }

    m_darkMode = value;
    m_store.setValue(QStringLiteral("DarkMode"), value);
    emit darkModeChanged();
}

/*
 * Returns: Index of the DNS-over-HTTPS provider.
 */
int Settings::dohProvider() const
{
    return m_dohProvider;
}

/*
 * Selects the DNS-over-HTTPS provider.
 *
 * Parameters:
 * - value: Index into dohProviderNames.
 */
void Settings::setDohProvider(int value)
{
    value = qBound(0, value, DOH_COUNT - 1);

    if (value == m_dohProvider)
    {
        return;
    }

    m_dohProvider = value;
    m_store.setValue(QStringLiteral("DohProvider"), value);
    emit dohProviderChanged();
    emit networkChanged();
}

/*
 * Returns: Network route (see Route).
 */
int Settings::route() const
{
    return m_route;
}

/*
 * Selects the network route.
 *
 * Parameters:
 * - value: Route value.
 */
void Settings::setRoute(int value)
{
    value = qBound(0, value, static_cast<int>(RouteVpn));

    if (value == m_route)
    {
        return;
    }

    m_route = value;
    m_store.setValue(QStringLiteral("Route"), value);
    emit routeChanged();
    emit networkChanged();
}

/*
 * Returns: Host of the custom SOCKS5 proxy.
 */
QString Settings::socksHost() const
{
    return m_socksHost;
}

/*
 * Sets the host of the custom SOCKS5 proxy.
 *
 * Parameters:
 * - value: Host name or IP address.
 */
void Settings::setSocksHost(const QString &value)
{
    const QString host = value.trimmed();

    if (host == m_socksHost)
    {
        return;
    }

    m_socksHost = host;
    m_store.setValue(QStringLiteral("SocksHost"), host);
    emit socksHostChanged();
    emit networkChanged();
}

/*
 * Returns: Port of the custom SOCKS5 proxy.
 */
int Settings::socksPort() const
{
    return m_socksPort;
}

/*
 * Sets the port of the custom SOCKS5 proxy.
 *
 * Parameters:
 * - value: TCP port 1-65535.
 */
void Settings::setSocksPort(int value)
{
    value = qBound(1, value, 65535);

    if (value == m_socksPort)
    {
        return;
    }

    m_socksPort = value;
    m_store.setValue(QStringLiteral("SocksPort"), value);
    emit socksPortChanged();
    emit networkChanged();
}

/*
 * Returns: True when only TLS 1.3 is accepted.
 */
bool Settings::strictTls13() const
{
    return m_strictTls13;
}

/*
 * Switches strict TLS 1.3.
 *
 * Parameters:
 * - value: True for TLS 1.3 only, false to allow TLS 1.2 too.
 */
void Settings::setStrictTls13(bool value)
{
    if (value == m_strictTls13)
    {
        return;
    }

    m_strictTls13 = value;
    m_store.setValue(QStringLiteral("StrictTls13"), value);
    emit strictTls13Changed();
}

/*
 * Returns: True when no site may use cookies.
 */
bool Settings::blockAllCookies() const
{
    return m_blockAllCookies;
}

/*
 * Switches the blocking of all cookies.
 *
 * Parameters:
 * - value: True to refuse every cookie, also of trusted sites.
 */
void Settings::setBlockAllCookies(bool value)
{
    if (value == m_blockAllCookies)
    {
        return;
    }

    m_blockAllCookies = value;
    m_store.setValue(QStringLiteral("BlockAllCookies"), value);
    emit blockAllCookiesChanged();
}

/*
 * Returns: True when decoy cookies are in use (switched on and cookies are not blocked).
 */
bool Settings::useDecoys() const
{
    return m_decoyCookies && !m_blockAllCookies;
}

/*
 * Returns: True when analytics trackers receive decoy cookies instead of being blocked.
 */
bool Settings::decoyCookies() const
{
    return m_decoyCookies;
}

/*
 * Switches decoy cookies.
 *
 * Parameters:
 * - value: True to feed decoys, false to block those trackers.
 */
void Settings::setDecoyCookies(bool value)
{
    if (value == m_decoyCookies)
    {
        return;
    }

    m_decoyCookies = value;
    m_store.setValue(QStringLiteral("DecoyCookies"), value);
    emit decoyCookiesChanged();
}

/*
 * Returns: Size of the main window at the last start-up (invalid until it was once stored).
 */
QSize Settings::mainWindowSize() const
{
    return m_mainWindowSize;
}

/*
 * Remembers the size of the main window (normal, not maximized state).
 *
 * Parameters:
 * - value: Window size in device independent pixels.
 */
void Settings::setMainWindowSize(const QSize &value)
{
    const QSize size = plausibleWindowSize(value);

    if (!size.isValid() || size == m_mainWindowSize)
    {
        return;
    }

    m_mainWindowSize = size;
    m_store.setValue(QStringLiteral("MainWindowWidth"), size.width());
    m_store.setValue(QStringLiteral("MainWindowHeight"), size.height());
    emit mainWindowSizeChanged();
}

/*
 * Returns: True when the main window was maximized.
 */
bool Settings::mainWindowMaximized() const
{
    return m_mainWindowMaximized;
}

/*
 * Remembers whether the main window is maximized.
 *
 * Parameters:
 * - value: True when maximized.
 */
void Settings::setMainWindowMaximized(bool value)
{
    if (value == m_mainWindowMaximized)
    {
        return;
    }

    m_mainWindowMaximized = value;
    m_store.setValue(QStringLiteral("MainWindowMaximized"), value);
    emit mainWindowMaximizedChanged();
}

/*
 * Returns: Size of the last closed private browsing window (invalid until one was closed).
 */
QSize Settings::browserWindowSize() const
{
    return m_browserWindowSize;
}

/*
 * Returns: True when the last closed private browsing window was maximized.
 */
bool Settings::browserWindowMaximized() const
{
    return m_browserWindowMaximized;
}

/*
 * Remembers the size of the last closed private browsing window.
 *
 * Parameters:
 * - size: Window size (normal, not maximized state) in device independent pixels.
 * - maximized: True when the window was maximized.
 */
void Settings::setBrowserWindow(const QSize &size, bool maximized)
{
    const QSize checked = plausibleWindowSize(size);

    if (!checked.isValid())
    {
        return;
    }

    m_browserWindowSize = checked;
    m_browserWindowMaximized = maximized;
    m_store.setValue(QStringLiteral("BrowserWindowWidth"), checked.width());
    m_store.setValue(QStringLiteral("BrowserWindowHeight"), checked.height());
    m_store.setValue(QStringLiteral("BrowserWindowMaximized"), maximized);
    emit browserWindowChanged();
}

/*
 * Returns: Display names of the DNS-over-HTTPS providers.
 */
QStringList Settings::dohProviderNames() const
{
    return { QStringLiteral("Cloudflare (1.1.1.1)"), QStringLiteral("Quad9 (9.9.9.9)") };
}

/*
 * Returns: Display names of the routes.
 */
QStringList Settings::routeNames() const
{
    return { tr("Direct (DNS over HTTPS)"),
             tr("Tor Browser (SOCKS5 127.0.0.1:9150)"),
             tr("Tor service (SOCKS5 127.0.0.1:9050)"),
             tr("Custom SOCKS5 proxy"),
             tr("VPN (built-in WireGuard)") };
}

/*
 * Returns: Short description of the active route.
 */
QString Settings::routeDescription() const
{
    if (!useSocks())
    {
        return tr("Direct, DNS over HTTPS via %1").arg(dohProviderNames().value(m_dohProvider));
    }

    if (useVpn())
    {
        return tr("VPN (WireGuard), DNS inside the VPN");
    }

    return tr("SOCKS5 %1:%2, remote DNS").arg(upstreamHost()).arg(upstreamPort());
}

/*
 * Announces the texts again after the language changed.
 */
void Settings::retranslate()
{
    emit routeNamesChanged();
    emit routeDescriptionChanged();
}

/*
 * Returns: RFC 8484 endpoint of the selected DNS-over-HTTPS provider.
 */
QUrl Settings::dohUrl() const
{
    return QUrl(QString::fromLatin1(DOH_URLS[m_dohProvider]));
}

/*
 * Returns: True when traffic goes through an upstream SOCKS5 proxy (also the one of the built-in VPN).
 */
bool Settings::useSocks() const
{
    return m_route != RouteDirect;
}

/*
 * Returns: True when traffic goes through the built-in VPN.
 */
bool Settings::useVpn() const
{
    return m_route == RouteVpn;
}

/*
 * Returns: Host of the upstream SOCKS5 proxy for the active route.
 */
QString Settings::upstreamHost() const
{
    if (m_route == RouteCustomSocks)
    {
        return m_socksHost;
    }

    return QStringLiteral("127.0.0.1");
}

/*
 * Returns: Port of the upstream SOCKS5 proxy for the active route.
 */
quint16 Settings::upstreamPort() const
{
    switch (m_route)
    {
    case RouteTorBrowser:
        return 9150;

    case RouteTorService:
        return 9050;

    case RouteCustomSocks:
        return static_cast<quint16>(m_socksPort);

    default:
        return 0;
    }
}

/*
 * Reads a string list value (used by the cookie trust list).
 *
 * Parameters:
 * - key: Registry value name.
 *
 * Returns: Stored list.
 */
QStringList Settings::readList(const QString &key) const
{
    return m_store.value(key).toStringList();
}

/*
 * Writes a string list value (used by the cookie trust list).
 *
 * Parameters:
 * - key: Registry value name.
 * - list: List to store.
 */
void Settings::writeList(const QString &key, const QStringList &list)
{
    m_store.setValue(key, list);
}

/*
 * Reads a value (used by the bookmarks and VPN profiles).
 *
 * Parameters:
 * - key: Registry value name.
 * - fallback: Value used when none is stored.
 *
 * Returns: Stored value.
 */
QVariant Settings::readValue(const QString &key, const QVariant &fallback) const
{
    return m_store.value(key, fallback);
}

/*
 * Writes a value (used by the bookmarks and VPN profiles).
 *
 * Parameters:
 * - key: Registry value name.
 * - value: Value to store.
 */
void Settings::writeValue(const QString &key, const QVariant &value)
{
    m_store.setValue(key, value);
}

/*
 * Removes a value (used by the bookmarks and VPN profiles).
 *
 * Parameters:
 * - key: Registry value name.
 */
void Settings::removeValue(const QString &key)
{
    m_store.remove(key);
}
