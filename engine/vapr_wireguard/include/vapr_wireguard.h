#pragma once

#include <stddef.h>
#include <stdint.h>

// C interface of Vapr's built-in WireGuard VPN client (engine/vapr_wireguard).
// The tunnel runs in its own thread and is reached through a SOCKS5 server on
// 127.0.0.1 that needs the user name and password given at the start.

#ifdef __cplusplus
extern "C"
{
#endif

// Size of the text fields in bytes (UTF-8, always terminated)
#define VAPR_WG_TEXT 256

// States of a tunnel (VaprWgStatus::state)
#define VAPR_WG_CONNECTING 0   // The first handshake is running
#define VAPR_WG_CONNECTED 1    // The VPN server answered
#define VAPR_WG_NO_ANSWER 2    // The VPN server does not answer (retried until stopped)
#define VAPR_WG_STOPPED 3      // The tunnel ended with an error

// Running tunnel
typedef struct VaprWgTunnel VaprWgTunnel;

// Values of a configuration file that may be shown (no keys)
typedef struct VaprWgInfo
{
    char endpoint_host[VAPR_WG_TEXT];   // Name or address of the VPN server
    char addresses[VAPR_WG_TEXT];       // Addresses inside the VPN
    char dns[VAPR_WG_TEXT];             // DNS servers inside the VPN
    char error[VAPR_WG_TEXT];           // Why the file cannot be used (fixed texts, %1 = argument), empty when it can
    char argument[VAPR_WG_TEXT];        // Value the error is about
    uint16_t endpoint_port;             // UDP port of the VPN server
    uint16_t mtu;                       // Largest packet inside the tunnel
} VaprWgInfo;

// State of a running tunnel
typedef struct VaprWgStatus
{
    uint64_t received;         // Bytes received through the tunnel
    uint64_t sent;             // Bytes sent through the tunnel
    int64_t handshake_age;     // Seconds since the last handshake, -1 without one
    int32_t state;             // VAPR_WG_CONNECTING, ...
} VaprWgStatus;

/*
 * Checks a WireGuard configuration file.
 *
 * Parameters:
 * - config_ptr: Text of the file (UTF-8, need not be terminated).
 * - length: Length in bytes.
 * - info_ptr: Receives the values or the error.
 *
 * Returns: 1 when the configuration can be used, otherwise 0.
 */
int32_t vapr_wg_check(const char *config_ptr, size_t length, VaprWgInfo *info_ptr);

/*
 * Starts a tunnel.
 *
 * Parameters:
 * - config_ptr: Text of the configuration file (UTF-8, need not be terminated).
 * - length: Length in bytes.
 * - endpoint_ip_ptr: IP address of the VPN server (the caller resolves its name).
 * - user_ptr: User name of the SOCKS5 server (1 to 255 bytes).
 * - password_ptr: Password of the SOCKS5 server (1 to 255 bytes).
 *
 * Returns: The tunnel, or NULL when it could not be started.
 */
VaprWgTunnel *vapr_wg_start(const char *config_ptr, size_t length, const char *endpoint_ip_ptr,
                            const char *user_ptr, const char *password_ptr);

/*
 * Returns: Port of the SOCKS5 server on 127.0.0.1.
 *
 * Parameters:
 * - tunnel_ptr: Running tunnel.
 */
uint16_t vapr_wg_port(const VaprWgTunnel *tunnel_ptr);

/*
 * Reads the state of a tunnel.
 *
 * Parameters:
 * - tunnel_ptr: Running tunnel.
 * - status_ptr: Receives the state.
 */
void vapr_wg_status(const VaprWgTunnel *tunnel_ptr, VaprWgStatus *status_ptr);

/*
 * Stops a tunnel, cuts its connections and frees it.
 *
 * Parameters:
 * - tunnel_ptr: Tunnel (may be NULL).
 */
void vapr_wg_stop(VaprWgTunnel *tunnel_ptr);

#ifdef __cplusplus
}
#endif
