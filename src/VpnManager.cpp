#include "VpnManager.h"

#include "AccountCrypto.h"
#include "DohResolver.h"
#include "EventLog.h"
#include "SecureMemory.h"
#include "Settings.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <vapr_wireguard.h>

// Registry value of the encrypted profiles (Base64)
static const char *const PROFILES_KEY = "VpnProfiles";

// Registry value that keeps profiles which could not be decrypted
static const char *const UNREADABLE_KEY = "VpnProfilesUnreadable";

// Registry value of the profile in use
static const char *const ACTIVE_KEY = "VpnActive";

// Largest number of profiles
static const int MAX_PROFILES = 100;

// Longest profile name in characters
static const int MAX_NAME = 80;

// Largest configuration file in bytes
static const qint64 MAX_CONFIG = 64 * 1024;

// Interval at which the state of the tunnel is read in milliseconds
static const int POLL_MS = 250;

// Pause before a new start after a failure in milliseconds
static const int RETRY_MS = 15000;

// A server that does not answer is looked up again after this time in milliseconds (its address may have changed)
static const int NEW_LOOKUP_MS = 60000;

// Provider of a WireGuard configuration. An unsupported one is listed to tell the user why
struct VpnProvider
{
    // Name
    const char *name_ptr;
    // True when the provider hands out standard WireGuard configurations
    bool supported;
    // Page of the provider (shown as text)
    const char *address_ptr;
    // How to get the configuration
    const char *steps_ptr;
    // Address inside the VPN for the template (null = differs per customer)
    const char *tunnelAddress_ptr;
    // DNS servers inside the VPN for the template
    const char *dns_ptr;
    // Server for the template
    const char *endpoint_ptr;
};

// Known providers. The template values are only a start for configurations typed by
// hand: the values in the file of the provider always win.
static const VpnProvider PROVIDERS[] =
{
    {
        "NordVPN", true, "https://my.nordaccount.com",
        QT_TRANSLATE_NOOP("VpnManager",
            "1. Sign in to Nord Account and open NordVPN.\n"
            "2. In the manual setup, choose WireGuard (NordLynx) and a server, and download the configuration file.\n"
            "3. Import the file here."),
        "10.5.0.2/32", "103.86.96.100, 103.86.99.100", "<server>.nordvpn.com:51820"
    },
    {
        "Proton VPN", true, "https://account.protonvpn.com",
        QT_TRANSLATE_NOOP("VpnManager",
            "1. Sign in and open Downloads > WireGuard configuration.\n"
            "2. Enter a name, choose Windows and a server, and press Create, then Download.\n"
            "3. Import the file here. This works with free accounts too."),
        "10.2.0.2/32", "10.2.0.1", "<server address>:51820"
    },
    {
        "ExpressVPN", false, "https://www.expressvpn.com/support",
        QT_TRANSLATE_NOOP("VpnManager",
            "ExpressVPN does not offer standard WireGuard configuration files: its WireGuard works only in its own app, "
            "and its manual setup uses OpenVPN, which Vapr does not support.\n\n"
            "To use ExpressVPN with Vapr, connect the ExpressVPN app and leave Vapr's route on Direct. "
            "Turn on Network Lock in the app: Vapr cannot notice when the app loses its connection."),
        nullptr, nullptr, nullptr
    },
    {
        "Surfshark", true, "https://my.surfshark.com",
        QT_TRANSLATE_NOOP("VpnManager",
            "1. Sign in and open VPN > Manual setup > Desktop or mobile > WireGuard.\n"
            "2. Choose \"I don't have a key pair\" and generate one first: without it the file has no private key.\n"
            "3. Choose a location, download the file and import it here."),
        "10.14.0.2/16", "162.252.172.57, 149.154.159.92", "<location>.prod.surfshark.com:51820"
    },
    {
        "Mullvad", true, "https://mullvad.net/account/wireguard-config",
        QT_TRANSLATE_NOOP("VpnManager",
            "1. Sign in with your account number and choose Windows.\n"
            "2. Press Generate key (every key counts as a device), then choose a country, city and server.\n"
            "3. Download the file and import it here."),
        nullptr, "10.64.0.1", "<server address>:51820"
    },
    {
        QT_TRANSLATE_NOOP("VpnManager", "Other (WireGuard)"), true, "",
        QT_TRANSLATE_NOOP("VpnManager",
            "Import or paste the WireGuard configuration of your provider, company or own server. "
            "It needs one server ([Peer])."),
        nullptr, nullptr, "<server>:51820"
    }
};

// Number of providers
static const int PROVIDER_COUNT = static_cast<int>(sizeof(PROVIDERS) / sizeof(PROVIDERS[0]));

// Errors of the WireGuard library, listed here for the translation (%1 = info.argument)
static const char *const CONFIG_ERRORS[] =
{
    QT_TRANSLATE_NOOP("VpnManager", "The configuration is empty or too large."),
    QT_TRANSLATE_NOOP("VpnManager", "This is not a WireGuard configuration."),
    QT_TRANSLATE_NOOP("VpnManager", "%1 is missing."),
    QT_TRANSLATE_NOOP("VpnManager", "%1 is not a WireGuard key (44 characters ending with =)."),
    QT_TRANSLATE_NOOP("VpnManager", "PrivateKey is missing. Create a key pair at your provider first."),
    QT_TRANSLATE_NOOP("VpnManager", "\"%1\" is not an IP address."),
    QT_TRANSLATE_NOOP("VpnManager", "Endpoint must be a server name or address with a port."),
    QT_TRANSLATE_NOOP("VpnManager", "MTU must be between 1200 and 1500."),
    QT_TRANSLATE_NOOP("VpnManager", "Only configurations with one server ([Peer]) are supported."),
    QT_TRANSLATE_NOOP("VpnManager", "The DNS server is not reachable through the tunnel (check Address and AllowedIPs).")
};

/*
 * Marks a value the user has to fill in.
 *
 * Parameters:
 * - text: Description of the value.
 *
 * Returns: "<text>".
 */
static QString placeholder(const QString &text)
{
    return QLatin1Char('<') + text + QLatin1Char('>');
}

/*
 * Builds the configuration template of a provider.
 *
 * Parameters:
 * - provider: Provider.
 *
 * Returns: Configuration with placeholders in angle brackets.
 */
static QString configTemplate(const VpnProvider &provider)
{
    if (!provider.supported)
    {
        return QString();
    }

    const QString address = provider.tunnelAddress_ptr != nullptr ? QString::fromLatin1(provider.tunnelAddress_ptr)
                                                                  : placeholder(VpnManager::tr("your address in the VPN"));
    const QString dns = provider.dns_ptr != nullptr ? QString::fromLatin1(provider.dns_ptr)
                                                    : placeholder(VpnManager::tr("DNS server in the VPN"));

    return QStringLiteral("[Interface]\nPrivateKey = %4\nAddress = %1\nDNS = %2\n\n"
                          "[Peer]\nPublicKey = %5\nAllowedIPs = 0.0.0.0/0\n"
                          "Endpoint = %3\nPersistentKeepalive = 25\n")
        .arg(address, dns, QString::fromLatin1(provider.endpoint_ptr), placeholder(VpnManager::tr("your private key")), placeholder(VpnManager::tr("public key of the server")));
}

/*
 * Checks a configuration with the WireGuard library.
 *
 * Parameters:
 * - config: Configuration text (UTF-8).
 * - info: Receives the values or the error.
 *
 * Returns: True when it can be used.
 */
static bool checkConfig(const QByteArray &config, VaprWgInfo &info)
{
    info = {};

    return vapr_wg_check(config.constData(), static_cast<size_t>(config.size()), &info) != 0;
}

/*
 * Translates the error of a configuration.
 *
 * Parameters:
 * - info: Result of the check.
 *
 * Returns: Text for the user, empty without an error.
 */
static QString configError(const VaprWgInfo &info)
{
    for (const char *const error_ptr : CONFIG_ERRORS)
    {
        if (qstrcmp(info.error, error_ptr) == 0)
        {
            const QString text = VpnManager::tr(error_ptr);

            return text.contains(QStringLiteral("%1")) ? text.arg(QString::fromUtf8(info.argument)) : text;
        }
    }

    return QString::fromUtf8(info.error);
}

/*
 * Loads the profiles. The tunnel starts with start().
 *
 * Parameters:
 * - settings_ptr: Settings (route and storage).
 * - resolver_ptr: DNS-over-HTTPS resolver (finds the VPN server).
 * - log_ptr: Event log.
 * - parent_ptr: Owning QObject.
 */
VpnManager::VpnManager(Settings *settings_ptr, DohResolver *resolver_ptr, EventLog *log_ptr, QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_resolver_ptr(resolver_ptr)
    , m_log_ptr(log_ptr)
    , m_activeId(0)
    , m_nextId(1)
    , m_state(State::Off)
    , m_tunnel_ptr(nullptr)
    , m_generation(0)
{
    load();

    m_pollTimer.setInterval(POLL_MS);
    connect(&m_pollTimer, &QTimer::timeout, this, &VpnManager::pollTunnel);
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &VpnManager::restart);
}

/*
 * Stops the tunnel and wipes the profiles from memory.
 */
VpnManager::~VpnManager()
{
    stopTunnel();

    for (VpnProfile &profile : m_profiles)
    {
        SecureMemory::wipe(profile.config);
    }
}

/*
 * Starts the tunnel when the VPN route is selected, and follows the settings from now on.
 */
void VpnManager::start()
{
    connect(m_settings_ptr, &Settings::routeChanged, this, &VpnManager::restart);
    restart();
}

/*
 * Stops the tunnel (used when Vapr exits).
 */
void VpnManager::stop()
{
    disconnect(m_settings_ptr, nullptr, this, nullptr);
    stopTunnel();
    setState(State::Off);
}

/*
 * Announces the texts again after the language changed.
 */
void VpnManager::retranslate()
{
    emit providersChanged();
    emit profilesChanged();
    emit stateChanged();
}

/*
 * Returns: Known VPN providers (name, supported, steps, address, template).
 */
QVariantList VpnManager::providers() const
{
    QVariantList list;

    for (const VpnProvider &provider : PROVIDERS)
    {
        list.append(QVariantMap{ { QStringLiteral("name"), tr(provider.name_ptr) },
                                 { QStringLiteral("supported"), provider.supported },
                                 { QStringLiteral("steps"), tr(provider.steps_ptr) },
                                 { QStringLiteral("address"), QString::fromLatin1(provider.address_ptr) },
                                 { QStringLiteral("template"), configTemplate(provider) } });
    }

    return list;
}

/*
 * Returns: Profiles without their keys (id, name, provider, server).
 */
QVariantList VpnManager::profiles() const
{
    QVariantList list;

    for (const VpnProfile &profile : m_profiles)
    {
        VaprWgInfo info;
        checkConfig(profile.config, info);
        list.append(QVariantMap{ { QStringLiteral("id"), profile.id },
                                 { QStringLiteral("name"), profile.name },
                                 { QStringLiteral("provider"), tr(PROVIDERS[profile.provider].name_ptr) },
                                 { QStringLiteral("server"), QString::fromUtf8(info.endpoint_host) } });
    }

    return list;
}

/*
 * Returns: Number of the profile in use (0 = none).
 */
int VpnManager::activeId() const
{
    return m_activeId;
}

/*
 * Selects the profile in use; a running tunnel is replaced.
 *
 * Parameters:
 * - id: Number of the profile.
 */
void VpnManager::setActiveId(int id)
{
    if (id == m_activeId || indexOf(id) < 0)
    {
        return;
    }

    m_activeId = id;
    m_settings_ptr->writeValue(QString::fromLatin1(ACTIVE_KEY), id);
    emit profilesChanged();
    restart();
}

/*
 * Returns: Current state.
 */
VpnManager::State VpnManager::state() const
{
    return m_state;
}

/*
 * Returns: True when the VPN server answered.
 */
bool VpnManager::connected() const
{
    return m_state == State::Connected;
}

/*
 * Returns: State as text for the user.
 */
QString VpnManager::statusText() const
{
    switch (m_state)
    {
    case State::NoProfile:
        return tr("No VPN profile is selected, nothing connects");

    case State::Resolving:
    case State::Connecting:
        return tr("VPN: connecting to %1").arg(m_server);

    case State::Connected:
        return tr("VPN: connected to %1").arg(m_server);

    case State::NoAnswer:
        return tr("VPN: %1 does not answer, nothing connects").arg(m_server);

    case State::Failed:
        return tr("VPN: the tunnel could not start, nothing connects");

    default:
        return tr("VPN: off");
    }
}

/*
 * Returns: Port of the tunnel's SOCKS5 server, or 0 while there is no tunnel.
 */
quint16 VpnManager::port() const
{
    return m_tunnel_ptr != nullptr ? vapr_wg_port(m_tunnel_ptr) : 0;
}

/*
 * Returns: SOCKS5 login message of the tunnel (RFC 1929).
 */
QByteArray VpnManager::socksLogin() const
{
    return m_login;
}

/*
 * Checks a WireGuard configuration.
 *
 * Parameters:
 * - text: Configuration text.
 *
 * Returns: Map with error (empty when it can be used), server, addresses and dns.
 */
QVariantMap VpnManager::check(const QString &text) const
{
    VaprWgInfo info;
    QByteArray config = text.toUtf8();
    checkConfig(config, info);
    SecureMemory::wipe(config);

    return { { QStringLiteral("error"), configError(info) },
             { QStringLiteral("server"), QStringLiteral("%1:%2").arg(QString::fromUtf8(info.endpoint_host)).arg(info.endpoint_port) },
             { QStringLiteral("addresses"), QString::fromUtf8(info.addresses) },
             { QStringLiteral("dns"), QString::fromUtf8(info.dns) } };
}

/*
 * Reads a configuration file chosen by the user.
 *
 * Parameters:
 * - file: Local file.
 *
 * Returns: Map with text, name (from the file name) and error.
 */
QVariantMap VpnManager::readFile(const QUrl &file) const
{
    QFile source(file.toLocalFile());

    if (!source.open(QIODevice::ReadOnly))
    {
        return { { QStringLiteral("error"), tr("The file could not be read.") } };
    }

    if (source.size() > MAX_CONFIG)
    {
        return { { QStringLiteral("error"), tr("The file is too large for a WireGuard configuration.") } };
    }

    QByteArray data = source.readAll();
    const QString text = QString::fromUtf8(data);
    SecureMemory::wipe(data);

    return { { QStringLiteral("error"), QString() },
             { QStringLiteral("text"), text },
             { QStringLiteral("name"), QFileInfo(source).completeBaseName() } };
}

/*
 * Returns: Profile for the editor (id, name, provider, config), empty when unknown.
 *
 * Parameters:
 * - id: Number of the profile.
 */
QVariantMap VpnManager::profile(int id) const
{
    const qsizetype index = indexOf(id);

    if (index < 0)
    {
        return {};
    }

    const VpnProfile &profile = m_profiles.at(index);

    return { { QStringLiteral("id"), profile.id },
             { QStringLiteral("name"), profile.name },
             { QStringLiteral("provider"), profile.provider },
             { QStringLiteral("config"), QString::fromUtf8(profile.config) } };
}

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
QString VpnManager::saveProfile(int id, const QString &name, int provider, const QString &text)
{
    VaprWgInfo info;
    VpnProfile profile;
    profile.config = text.toUtf8();

    if (!checkConfig(profile.config, info))
    {
        return configError(info);
    }

    const qsizetype index = indexOf(id);

    if (index < 0 && m_profiles.size() >= MAX_PROFILES)
    {
        return tr("There are too many VPN profiles.");
    }

    profile.id = index < 0 ? m_nextId++ : id;
    profile.name = name.simplified().left(MAX_NAME);
    profile.provider = qBound(0, provider, PROVIDER_COUNT - 1);

    if (profile.name.isEmpty())
    {
        profile.name = QString::fromUtf8(info.endpoint_host).left(MAX_NAME);
    }

    const QList<VpnProfile> before = m_profiles;

    if (index < 0)
    {
        m_profiles.append(profile);
    }
    else
    {
        m_profiles[index] = profile;
    }

    if (!store())
    {
        m_profiles = before;

        return tr("The profile could not be encrypted and was not saved.");
    }

    const bool first = indexOf(m_activeId) < 0;

    if (first)
    {
        m_activeId = profile.id;
        m_settings_ptr->writeValue(QString::fromLatin1(ACTIVE_KEY), m_activeId);
    }

    emit profilesChanged();

    if (first || profile.id == m_activeId)
    {
        restart();
    }

    return QString();
}

/*
 * Removes a profile. When it was in use, no profile is in use any more.
 *
 * Parameters:
 * - id: Number of the profile.
 */
void VpnManager::removeProfile(int id)
{
    const qsizetype index = indexOf(id);

    if (index < 0)
    {
        return;
    }

    SecureMemory::wipe(m_profiles[index].config);
    m_profiles.removeAt(index);
    store();

    // Another profile is never chosen silently: it may lead to another provider or country
    const bool active = id == m_activeId;

    if (active)
    {
        m_activeId = 0;
        m_settings_ptr->removeValue(QString::fromLatin1(ACTIVE_KEY));
    }

    emit profilesChanged();

    if (active)
    {
        restart();
    }
}

/*
 * Finds a profile.
 *
 * Parameters:
 * - id: Number of the profile.
 *
 * Returns: Index into the list or -1.
 */
qsizetype VpnManager::indexOf(int id) const
{
    for (qsizetype i = 0; i < m_profiles.size(); ++i)
    {
        if (m_profiles.at(i).id == id)
        {
            return i;
        }
    }

    return -1;
}

/*
 * Reads the profiles from the registry.
 */
void VpnManager::load()
{
    const QString stored = m_settings_ptr->readValue(QString::fromLatin1(PROFILES_KEY), QString()).toString();

    if (stored.isEmpty())
    {
        return;
    }

    QByteArray plain = AccountCrypto::decrypt(QByteArray::fromBase64(stored.toLatin1()));
    const QJsonDocument document = QJsonDocument::fromJson(plain);
    SecureMemory::wipe(plain);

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
        VpnProfile profile;
        profile.id = object.value(QStringLiteral("id")).toInt();
        profile.name = object.value(QStringLiteral("name")).toString().left(MAX_NAME);
        profile.provider = qBound(0, object.value(QStringLiteral("provider")).toInt(), PROVIDER_COUNT - 1);
        profile.config = object.value(QStringLiteral("config")).toString().toUtf8();

        if (profile.id <= 0 || indexOf(profile.id) >= 0 || m_profiles.size() >= MAX_PROFILES)
        {
            continue;
        }

        m_nextId = qMax(m_nextId, profile.id + 1);
        m_profiles.append(profile);
    }

    const int active = m_settings_ptr->readValue(QString::fromLatin1(ACTIVE_KEY), 0).toInt();
    m_activeId = indexOf(active) >= 0 ? active : 0;
}

/*
 * Writes the profiles to the registry, encrypted.
 *
 * Returns: True on success.
 */
bool VpnManager::store()
{
    if (m_profiles.isEmpty())
    {
        m_settings_ptr->removeValue(QString::fromLatin1(PROFILES_KEY));

        return true;
    }

    QJsonArray entries;

    for (const VpnProfile &profile : std::as_const(m_profiles))
    {
        entries.append(QJsonObject{ { QStringLiteral("id"), profile.id },
                                    { QStringLiteral("name"), profile.name },
                                    { QStringLiteral("provider"), profile.provider },
                                    { QStringLiteral("config"), QString::fromUtf8(profile.config) } });
    }

    QByteArray plain = QJsonDocument(entries).toJson(QJsonDocument::Compact);
    const QByteArray encrypted = AccountCrypto::encrypt(plain);
    SecureMemory::wipe(plain);

    if (encrypted.isEmpty())
    {
        return false;
    }

    m_settings_ptr->writeValue(QString::fromLatin1(PROFILES_KEY), QString::fromLatin1(encrypted.toBase64()));

    return true;
}

/*
 * Ends the tunnel and starts a new one when the VPN route is selected.
 */
void VpnManager::restart()
{
    stopTunnel();

    if (!m_settings_ptr->useVpn())
    {
        setState(State::Off);

        return;
    }

    const qsizetype index = indexOf(m_activeId);

    if (index < 0)
    {
        setState(State::NoProfile);

        return;
    }

    VaprWgInfo info;

    if (!checkConfig(m_profiles.at(index).config, info))
    {
        setState(State::Failed);

        return;
    }

    m_server = QString::fromUtf8(info.endpoint_host);
    const QHostAddress literal(m_server);

    if (!literal.isNull())
    {
        startTunnel(literal);

        return;
    }

    // The name of the VPN server is the only name looked up outside the tunnel, over HTTPS
    setState(State::Resolving);
    const int generation = m_generation;
    m_resolver_ptr->resolve(m_server, this, [this, generation](const QList<QHostAddress> &addresses, const QString &)
    {
        if (generation != m_generation)
        {
            return;
        }

        if (addresses.isEmpty())
        {
            setState(State::NoAnswer);
            m_retryTimer.start(RETRY_MS);

            return;
        }

        startTunnel(addresses.first());
    });
}

/*
 * Starts the tunnel to a resolved server.
 *
 * Parameters:
 * - address: Address of the VPN server.
 */
void VpnManager::startTunnel(const QHostAddress &address)
{
    const qsizetype index = indexOf(m_activeId);

    if (index < 0)
    {
        setState(State::NoProfile);

        return;
    }

    const QByteArray &config = m_profiles.at(index).config;
    const QByteArray user = SecureMemory::randomToken(16).toLatin1();
    QByteArray password = SecureMemory::randomToken(32).toLatin1();
    m_tunnel_ptr = vapr_wg_start(config.constData(), static_cast<size_t>(config.size()),
                                 address.toString().toLatin1().constData(), user.constData(), password.constData());

    if (m_tunnel_ptr == nullptr)
    {
        SecureMemory::wipe(password);
        setState(State::Failed);
        m_retryTimer.start(RETRY_MS);

        return;
    }

    m_login = QByteArray(1, '\x01');
    m_login.append(static_cast<char>(user.size()));
    m_login.append(user);
    m_login.append(static_cast<char>(password.size()));
    m_login.append(password);
    SecureMemory::wipe(password);
    m_pollTimer.start();
    setState(State::Connecting);
}

/*
 * Ends the tunnel, a running lookup and a planned retry.
 */
void VpnManager::stopTunnel()
{
    ++m_generation;
    m_pollTimer.stop();
    m_retryTimer.stop();
    vapr_wg_stop(m_tunnel_ptr);
    m_tunnel_ptr = nullptr;
    SecureMemory::wipe(m_login);
}

/*
 * Reads the state of the running tunnel.
 */
void VpnManager::pollTunnel()
{
    VaprWgStatus status = {};
    vapr_wg_status(m_tunnel_ptr, &status);

    switch (status.state)
    {
    case VAPR_WG_CONNECTED:
        m_retryTimer.stop();
        setState(State::Connected);
        break;

    case VAPR_WG_NO_ANSWER:
        setState(State::NoAnswer);

        if (!m_retryTimer.isActive())
        {
            m_retryTimer.start(NEW_LOOKUP_MS);
        }

        break;

    case VAPR_WG_STOPPED:
        stopTunnel();
        setState(State::Failed);
        m_retryTimer.start(RETRY_MS);
        break;

    default:
        break;
    }
}

/*
 * Changes the state, tells everyone and logs it.
 *
 * Parameters:
 * - state: New state.
 */
void VpnManager::setState(State state)
{
    if (state == m_state && state != State::Connecting && state != State::Resolving)
    {
        return;
    }

    m_state = state;

    if (state == State::Connected)
    {
        m_log_ptr->append(QStringLiteral("session"), m_server, tr("VPN connected"));
    }
    else if (state == State::NoProfile || state == State::NoAnswer || state == State::Failed)
    {
        m_log_ptr->append(QStringLiteral("error"), m_server, statusText());
    }

    emit stateChanged();
}
