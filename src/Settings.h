#pragma once

#include <QObject>
#include <QSettings>
#include <QSize>
#include <QStringList>
#include <QUrl>

// User settings stored in the registry under HKCU\Software\Vapr\Vapr.
// Settings are user configuration only: no browsing data is ever stored.
// Every change is written immediately and announced through a signal, so
// the background functionality (proxy, resolver, engine) picks it up at once.
class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(int dohProvider READ dohProvider WRITE setDohProvider NOTIFY dohProviderChanged)
    Q_PROPERTY(int route READ route WRITE setRoute NOTIFY routeChanged)
    Q_PROPERTY(QString socksHost READ socksHost WRITE setSocksHost NOTIFY socksHostChanged)
    Q_PROPERTY(int socksPort READ socksPort WRITE setSocksPort NOTIFY socksPortChanged)
    Q_PROPERTY(bool strictTls13 READ strictTls13 WRITE setStrictTls13 NOTIFY strictTls13Changed)
    Q_PROPERTY(bool blockAllCookies READ blockAllCookies WRITE setBlockAllCookies NOTIFY blockAllCookiesChanged)
    Q_PROPERTY(bool decoyCookies READ decoyCookies WRITE setDecoyCookies NOTIFY decoyCookiesChanged)
    Q_PROPERTY(QSize mainWindowSize READ mainWindowSize WRITE setMainWindowSize NOTIFY mainWindowSizeChanged)
    Q_PROPERTY(bool mainWindowMaximized READ mainWindowMaximized WRITE setMainWindowMaximized NOTIFY mainWindowMaximizedChanged)
    Q_PROPERTY(QSize browserWindowSize READ browserWindowSize NOTIFY browserWindowChanged)
    Q_PROPERTY(bool browserWindowMaximized READ browserWindowMaximized NOTIFY browserWindowChanged)
    Q_PROPERTY(QStringList dohProviderNames READ dohProviderNames CONSTANT)
    Q_PROPERTY(QStringList routeNames READ routeNames NOTIFY routeNamesChanged)
    Q_PROPERTY(QString routeDescription READ routeDescription NOTIFY routeDescriptionChanged)

public:
    // Network routes for the interceptor proxy
    enum Route
    {
        RouteDirect = 0,       // Direct connections, DNS over HTTPS
        RouteTorBrowser = 1,   // Tor Browser SOCKS5 port 127.0.0.1:9150
        RouteTorService = 2,   // Tor service SOCKS5 port 127.0.0.1:9050
        RouteCustomSocks = 3,  // User defined SOCKS5 proxy
        RouteVpn = 4           // Built-in WireGuard VPN (VpnManager)
    };
    Q_ENUM(Route)

    /*
     * Loads the settings from the registry.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit Settings(QObject *parent_ptr = nullptr);

    /*
     * Returns: True when the dark theme is used.
     */
    bool darkMode() const;

    /*
     * Switches the dark theme.
     *
     * Parameters:
     * - value: True for dark mode.
     */
    void setDarkMode(bool value);

    /*
     * Returns: Index of the DNS-over-HTTPS provider.
     */
    int dohProvider() const;

    /*
     * Selects the DNS-over-HTTPS provider.
     *
     * Parameters:
     * - value: Index into dohProviderNames.
     */
    void setDohProvider(int value);

    /*
     * Returns: Network route (see Route).
     */
    int route() const;

    /*
     * Selects the network route.
     *
     * Parameters:
     * - value: Route value.
     */
    void setRoute(int value);

    /*
     * Returns: Host of the custom SOCKS5 proxy.
     */
    QString socksHost() const;

    /*
     * Sets the host of the custom SOCKS5 proxy.
     *
     * Parameters:
     * - value: Host name or IP address.
     */
    void setSocksHost(const QString &value);

    /*
     * Returns: Port of the custom SOCKS5 proxy.
     */
    int socksPort() const;

    /*
     * Sets the port of the custom SOCKS5 proxy.
     *
     * Parameters:
     * - value: TCP port 1-65535.
     */
    void setSocksPort(int value);

    /*
     * Returns: True when only TLS 1.3 is accepted.
     */
    bool strictTls13() const;

    /*
     * Switches strict TLS 1.3.
     *
     * Parameters:
     * - value: True for TLS 1.3 only, false to allow TLS 1.2 too.
     */
    void setStrictTls13(bool value);

    /*
     * Returns: True when no site may use cookies.
     */
    bool blockAllCookies() const;

    /*
     * Switches the blocking of all cookies.
     *
     * Parameters:
     * - value: True to refuse every cookie, also of trusted sites.
     */
    void setBlockAllCookies(bool value);

    /*
     * Returns: True when decoy cookies are in use (switched on and cookies are not blocked).
     */
    bool useDecoys() const;

    /*
     * Returns: True when analytics trackers receive decoy cookies instead of being blocked.
     */
    bool decoyCookies() const;

    /*
     * Switches decoy cookies.
     *
     * Parameters:
     * - value: True to feed decoys, false to block those trackers.
     */
    void setDecoyCookies(bool value);

    /*
     * Returns: Size of the main window at the last start-up (invalid until it was once stored).
     */
    QSize mainWindowSize() const;

    /*
     * Remembers the size of the main window (normal, not maximized state).
     *
     * Parameters:
     * - value: Window size in device independent pixels.
     */
    void setMainWindowSize(const QSize &value);

    /*
     * Returns: True when the main window was maximized.
     */
    bool mainWindowMaximized() const;

    /*
     * Remembers whether the main window is maximized.
     *
     * Parameters:
     * - value: True when maximized.
     */
    void setMainWindowMaximized(bool value);

    /*
     * Returns: Size of the last closed private browsing window (invalid until one was closed).
     */
    QSize browserWindowSize() const;

    /*
     * Returns: True when the last closed private browsing window was maximized.
     */
    bool browserWindowMaximized() const;

    /*
     * Remembers the size of the last closed private browsing window.
     *
     * Parameters:
     * - size: Window size (normal, not maximized state) in device independent pixels.
     * - maximized: True when the window was maximized.
     */
    Q_INVOKABLE void setBrowserWindow(const QSize &size, bool maximized);

    /*
     * Returns: Display names of the DNS-over-HTTPS providers.
     */
    QStringList dohProviderNames() const;

    /*
     * Returns: Display names of the routes.
     */
    QStringList routeNames() const;

    /*
     * Returns: Short description of the active route.
     */
    QString routeDescription() const;

    /*
     * Announces the texts again after the language changed.
     */
    void retranslate();

    /*
     * Returns: RFC 8484 endpoint of the selected DNS-over-HTTPS provider.
     */
    QUrl dohUrl() const;

    /*
     * Returns: True when traffic goes through an upstream SOCKS5 proxy (also the one of the built-in VPN).
     */
    bool useSocks() const;

    /*
     * Returns: True when traffic goes through the built-in VPN.
     */
    bool useVpn() const;

    /*
     * Returns: Host of the upstream SOCKS5 proxy for the active route.
     */
    QString upstreamHost() const;

    /*
     * Returns: Port of the upstream SOCKS5 proxy for the active route.
     */
    quint16 upstreamPort() const;

    /*
     * Reads a string list value (used by the cookie trust list).
     *
     * Parameters:
     * - key: Registry value name.
     *
     * Returns: Stored list.
     */
    QStringList readList(const QString &key) const;

    /*
     * Writes a string list value (used by the cookie trust list).
     *
     * Parameters:
     * - key: Registry value name.
     * - list: List to store.
     */
    void writeList(const QString &key, const QStringList &list);

    /*
     * Reads a value (used by the bookmarks and VPN profiles).
     *
     * Parameters:
     * - key: Registry value name.
     * - fallback: Value used when none is stored.
     *
     * Returns: Stored value.
     */
    QVariant readValue(const QString &key, const QVariant &fallback) const;

    /*
     * Writes a value (used by the bookmarks and VPN profiles).
     *
     * Parameters:
     * - key: Registry value name.
     * - value: Value to store.
     */
    void writeValue(const QString &key, const QVariant &value);

    /*
     * Removes a value (used by the bookmarks and VPN profiles).
     *
     * Parameters:
     * - key: Registry value name.
     */
    void removeValue(const QString &key);

signals:
    // Emitted when the dark mode changes
    void darkModeChanged();
    // Emitted when the DNS-over-HTTPS provider changes
    void dohProviderChanged();
    // Emitted when the route changes
    void routeChanged();
    // Emitted when the SOCKS5 host changes
    void socksHostChanged();
    // Emitted when the SOCKS5 port changes
    void socksPortChanged();
    // Emitted when strict TLS 1.3 changes
    void strictTls13Changed();
    // All cookies are blocked or allowed again
    void blockAllCookiesChanged();
    // Emitted when decoy cookies change
    void decoyCookiesChanged();
    // Emitted when the remembered main window size changes
    void mainWindowSizeChanged();
    // Emitted when the remembered main window maximized state changes
    void mainWindowMaximizedChanged();
    // Emitted when the remembered browser window size changes
    void browserWindowChanged();
    // Emitted when anything that affects the network path changes
    void networkChanged();
    // Emitted when the language of the route names changes
    void routeNamesChanged();
    // Emitted when the route description changes
    void routeDescriptionChanged();

private:
    // Registry storage (HKCU\Software\Vapr\Vapr)
    QSettings m_store;
    // Cached values
    bool m_darkMode;
    int m_dohProvider;
    int m_route;
    QString m_socksHost;
    int m_socksPort;
    bool m_strictTls13;
    // True when no site may use cookies
    bool m_blockAllCookies;
    bool m_decoyCookies;
    QSize m_mainWindowSize;
    bool m_mainWindowMaximized;
    QSize m_browserWindowSize;
    bool m_browserWindowMaximized;
};
