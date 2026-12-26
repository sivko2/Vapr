//! Vapr's built-in WireGuard VPN client with a small C interface
//! (include/vapr_wireguard.h).

mod config;
mod tunnel;

use std::ffi::{CStr, c_char};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::Arc;
use std::sync::atomic::Ordering;
use std::thread::JoinHandle;

use mio::Waker;

use crate::config::Config;
use crate::tunnel::{STATE_STOPPED, Shared, Tunnel};

/// Size of the text fields of VaprWgInfo.
const TEXT: usize = 256;

/// Values of a configuration file that may be shown.
#[repr(C)]
pub struct VaprWgInfo {
    endpoint_host: [c_char; TEXT],
    addresses: [c_char; TEXT],
    dns: [c_char; TEXT],
    error: [c_char; TEXT],
    argument: [c_char; TEXT],
    endpoint_port: u16,
    mtu: u16,
}

/// State of a running tunnel.
#[repr(C)]
pub struct VaprWgStatus {
    received: u64,
    sent: u64,
    handshake_age: i64,
    state: i32,
}

/// Running tunnel.
pub struct VaprWgTunnel {
    shared: Arc<Shared>,
    waker: Waker,
    thread: Option<JoinHandle<()>>,
    port: u16,
}

impl Drop for VaprWgTunnel {
    fn drop(&mut self) {
        self.shared.stop.store(true, Ordering::Release);
        let _ = self.waker.wake();

        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

/// Copies a text into a terminated field; a longer text is cut between characters.
fn copy_text(target: &mut [c_char; TEXT], text: &str) {
    let mut end = text.len().min(TEXT - 1);

    while !text.is_char_boundary(end) {
        end -= 1;
    }

    for (place, byte) in target.iter_mut().zip(&text.as_bytes()[..end]) {
        *place = *byte as c_char;
    }

    target[end] = 0;
}

/// Reads the configuration text of the caller.
unsafe fn read_config(config: *const c_char, length: usize) -> Result<Config, config::Error> {
    if config.is_null() || length > config::MAX_CONFIG {
        return Err(config::TOO_LARGE.into());
    }

    let bytes = unsafe { std::slice::from_raw_parts(config.cast::<u8>(), length) };

    config::parse(std::str::from_utf8(bytes).map_err(|_| config::NOT_WIREGUARD)?)
}

/// Reads a terminated text of the caller.
unsafe fn read_text<'a>(text: *const c_char) -> Option<&'a str> {
    if text.is_null() { None } else { unsafe { CStr::from_ptr(text) }.to_str().ok() }
}

/// Joins values with commas.
fn join<T>(values: &[T], text: impl Fn(&T) -> String) -> String {
    values.iter().map(text).collect::<Vec<_>>().join(", ")
}

/// Checks a WireGuard configuration file (see the C header).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_wg_check(config: *const c_char, length: usize, info: *mut VaprWgInfo) -> i32 {
    let Some(info) = (unsafe { info.as_mut() }) else {
        return 0;
    };
    let result = catch_unwind(AssertUnwindSafe(|| unsafe { read_config(config, length) }))
        .unwrap_or_else(|_| Err(config::NOT_WIREGUARD.into()));

    for field in [&mut info.endpoint_host, &mut info.addresses, &mut info.dns, &mut info.error, &mut info.argument] {
        field[0] = 0;
    }

    match result {
        Ok(config) => {
            copy_text(&mut info.endpoint_host, &config.endpoint_host);
            copy_text(&mut info.addresses, &join(&config.addresses, |block| block.address.to_string()));
            copy_text(&mut info.dns, &join(&config.dns, |server| server.to_string()));
            info.endpoint_port = config.endpoint_port;
            info.mtu = config.mtu as u16;

            1
        },
        Err(error) => {
            copy_text(&mut info.error, error.text);
            copy_text(&mut info.argument, &error.argument);

            0
        },
    }
}

/// Starts a tunnel (see the C header).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_wg_start(
    config: *const c_char,
    length: usize,
    endpoint_ip: *const c_char,
    user: *const c_char,
    password: *const c_char,
) -> *mut VaprWgTunnel {
    let start = || -> Option<VaprWgTunnel> {
        let config = unsafe { read_config(config, length) }.ok()?;
        let endpoint = unsafe { read_text(endpoint_ip) }?.parse().ok()?;
        let (user, password) = unsafe { (read_text(user)?, read_text(password)?) };
        let shared = Arc::new(Shared::new());
        let (tunnel, port, waker) = Tunnel::new(config, endpoint, user, password, shared.clone()).ok()?;
        let state = shared.clone();
        let thread = std::thread::Builder::new()
            .name("vapr-wireguard".into())
            .spawn(move || {
                // However the tunnel ends: nothing is sent past it, Vapr only sees that it stopped
                let _ = catch_unwind(AssertUnwindSafe(|| tunnel.run()));
                state.state.store(STATE_STOPPED, Ordering::Release);
            })
            .ok()?;

        Some(VaprWgTunnel { shared, waker, thread: Some(thread), port })
    };

    match catch_unwind(AssertUnwindSafe(start)) {
        Ok(Some(tunnel)) => Box::into_raw(Box::new(tunnel)),
        _ => std::ptr::null_mut(),
    }
}

/// Returns the port of the SOCKS5 server (see the C header).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_wg_port(tunnel: *const VaprWgTunnel) -> u16 {
    unsafe { tunnel.as_ref() }.map_or(0, |tunnel| tunnel.port)
}

/// Reads the state of a tunnel (see the C header).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_wg_status(tunnel: *const VaprWgTunnel, status: *mut VaprWgStatus) {
    if let (Some(tunnel), Some(status)) = unsafe { (tunnel.as_ref(), status.as_mut()) } {
        status.received = tunnel.shared.received.load(Ordering::Relaxed);
        status.sent = tunnel.shared.sent.load(Ordering::Relaxed);
        status.handshake_age = tunnel.shared.handshake_age.load(Ordering::Relaxed);
        status.state = i32::from(tunnel.shared.state.load(Ordering::Acquire));
    }
}

/// Stops a tunnel (see the C header).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_wg_stop(tunnel: *mut VaprWgTunnel) {
    if !tunnel.is_null() {
        let tunnel = unsafe { Box::from_raw(tunnel) };
        let _ = catch_unwind(AssertUnwindSafe(|| drop(tunnel)));
    }
}
