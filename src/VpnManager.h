#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class DohResolver;
class EventLog;
class Settings;
struct VaprWgTunnel;

// One VPN profile: a WireGuard configuration of the user's VPN provider
struct VpnProfile
{
    // Number of the profile (unique, never 0)
    int id = 0;
    // Name shown to the user
    QString name;
    // Provider (index into the provider list)
    int provider = 0;
    // WireGuard configuration text (contains the private key)
    QByteArray config;
};

// Built-in VPN: keeps the VPN profiles (encrypted for the Windows account, like
// the bookmarks) and runs the WireGuard tunnel (engine/vapr_wireguard) while the
// VPN route is selected. The tunnel lives inside Vapr's process and only carries
// Vapr's traffic. The interceptor reaches it through a SOCKS5 server on
// 127.0.0.1 whose password is new for every start. There is no way around the
// tunnel: without it the VPN route connects to nothing.
class VpnManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList providers READ providers NOTIFY providersChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(int activeId READ activeId WRITE setActiveId NOTIFY profilesChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)

public:
    // State of the VPN
    enum class State
    {
        Off,          // Another route is selected
        NoProfile,    // The VPN route is selected, but no profile
        Resolving,    // The name of the VPN server is looked up
        Connecting,   // The first handshake is running
        Connected,    // The VPN server answered
        NoAnswer,     // The VPN server cannot be found or does not answer
        Failed        // The tunnel could not be started
    };

    /*
     * Loads the profiles. The tunnel starts with start().
     *
     * Parameters:
     * - settings_ptr: Settings (route and storage).
     * - resolver_ptr: DNS-over-HTTPS resolver (finds the VPN server).
     * - log_ptr: Event log.
     * - parent_ptr: Owning QObject.
     */
    VpnManager(Settings *settings_ptr, DohResolver *resolver_ptr, EventLog *log_ptr, QObject *parent_ptr = nullptr);

    /*
     * Stops the tunnel and wipes the profiles from memory.
     */
    ~VpnManager() override;

    /*
     * Starts the tunnel when the VPN route is selected, and follows the settings from now on.
     */
    void start();

    /*
     * Stops the tunnel (used when Vapr exits).
     */
    void stop();

    /*
     * Announces the texts again after the language changed.
     */
    void retranslate();

    /*
     * Returns: Known VPN providers (name, supported, steps, address, template).
     */
    QVariantList providers() const;

    /*
     * Returns: Profiles without their keys (id, name, provider, server).
     */
    QVariantList profiles() const;

    /*
     * Returns: Number of the profile in use (0 = none).
     */
    int activeId() const;

    /*
     * Selects the profile in use; a running tunnel is replaced.
     *
     * Parameters:
     * - id: Number of the profile.
     */
    void setActiveId(int id);

    /*
     * Returns: Current state.
     */
    State state() const;

    /*
     * Returns: True when the VPN server answered.
     */
    bool connected() const;

    /*
     * Returns: State as text for the user.
     */
    QString statusText() const;

    /*
     * Returns: Port of the tunnel's SOCKS5 server, or 0 while there is no tunnel.
     */
    quint16 port() const;

    /*
     * Returns: SOCKS5 login message of the tunnel (RFC 1929).
     */
    QByteArray socksLogin() const;

    /*
     * Checks a WireGuard configuration.
     *
     * Parameters:
     * - text: Configuration text.
     *
     * Returns: Map with error (empty when it can be used), server, addresses and dns.
     */
    Q_INVOKABLE QVariantMap check(const QString &text) const;

    /*
     * Reads a configuration file chosen by the user.
     *
     * Parameters:
     * - file: Local file.
     *
     * Returns: Map with text, name (from the file name) and error.
     */
    Q_INVOKABLE QVariantMap readFile(const QUrl &file) const;

    /*
     * Returns: Profile for the editor (id, name, provider, config), empty when unknown.
     *
     * Parameters:
     * - id: Number of the profile.
     */
    Q_INVOKABLE QVariantMap profile(int id) const;

    /*
     * Adds or changes a profile. The first profile becomes the one in use.
     *
     * Parameters:
     * - id: Number of the profile (0 = new).
     * - name: Name (may be empty: the server name is used).
     * - provider: Index into the provider list.
     * - text: Configuration text.
     *
     * Returns: Empty string on success, otherwise an error message.
     */
    Q_INVOKABLE QString saveProfile(int id, const QString &name, int provider, const QString &text);

    /*
     * Removes a profile. When it was in use, no profile is in use any more.
     *
     * Parameters:
     * - id: Number of the profile.
     */
    Q_INVOKABLE void removeProfile(int id);

signals:
    // Emitted when the language of the provider texts changes
    void providersChanged();
    // Emitted when the profiles or the profile in use change
    void profilesChanged();
    // Emitted when the state or the tunnel changes
    void stateChanged();

private:
    /*
     * Finds a profile.
     *
     * Parameters:
     * - id: Number of the profile.
     *
     * Returns: Index into the list or -1.
     */
    qsizetype indexOf(int id) const;

    /*
     * Reads the profiles from the registry.
     */
    void load();

    /*
     * Writes the profiles to the registry, encrypted.
     *
     * Returns: True on success.
     */
    bool store();

    /*
     * Ends the tunnel and starts a new one when the VPN route is selected.
     */
    void restart();

    /*
     * Starts the tunnel to a resolved server.
     *
     * Parameters:
     * - address: Address of the VPN server.
     */
    void startTunnel(const QHostAddress &address);

    /*
     * Ends the tunnel, a running lookup and a planned retry.
     */
    void stopTunnel();

    /*
     * Reads the state of the running tunnel.
     */
    void pollTunnel();

    /*
     * Changes the state, tells everyone and logs it.
     *
     * Parameters:
     * - state: New state.
     */
    void setState(State state);

    // Settings (route and storage)
    Settings *m_settings_ptr;
    // DNS-over-HTTPS resolver
    DohResolver *m_resolver_ptr;
    // Event log
    EventLog *m_log_ptr;
    // Profiles
    QList<VpnProfile> m_profiles;
    // Profile in use (0 = none)
    int m_activeId;
    // Number of the next profile
    int m_nextId;
    // Current state
    State m_state;
    // Running tunnel (null = none)
    VaprWgTunnel *m_tunnel_ptr;
    // SOCKS5 login message of the running tunnel
    QByteArray m_login;
    // Server name of the profile in use
    QString m_server;
    // Number of the current start: answers of earlier lookups are ignored
    int m_generation;
    // Reads the state of the tunnel
    QTimer m_pollTimer;
    // Starts again after a failure
    QTimer m_retryTimer;
};
