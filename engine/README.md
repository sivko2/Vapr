# Vapr web engine: Servo

Vapr draws web pages with [Servo](https://servo.org) (Rust). `vapr_servo` is
Vapr's own bridge library: a Rust `cdylib` with a small C API
(`vapr_servo/include/vapr_servo.h`) that the Qt application links against
(`src/BrowserEngine.cpp`, `src/ServoView.cpp`).

The built-in VPN is a separate library, `vapr_wireguard`, described at the end.

## Folders

* `vapr_servo/`: the bridge crate (Cargo.toml, src/lib.rs, include/vapr_servo.h).
* `servo-patches/`: Vapr's changes to Servo, applied on top of the commit in `SERVO_COMMIT`.
  * `0001-cookie-policy.patch`: a cookie policy hook in Servo's `net` crate
    (`net::cookie_policy`). Every cookie a page or a response tries to store is
    offered to Vapr first (third-party cookies are refused there).
  * `0002-workspace-member.patch`: adds `ffi/vapr` to Servo's Cargo workspace.
  * `0003-certificate-info.patch`: reports the TLS details and certificate chain of
    every page load (`net::tls_observer`), shown when the padlock is clicked.
  * `0004-media-source.patch`: Media Source Extensions (`MediaSource`, `SourceBuffer`)
    for H.264 and AAC in MP4, which YouTube and many other players need. The MP4
    demuxer and the track buffers are in `components/media/player/media_source.rs`
    (with unit tests), the GStreamer source in
    `components/media/backends/gstreamer/media_source_src.rs`. The DOM classes
    started from Servo pull request 47269. WebM, VP9 and AV1 are reported as not
    supported, so sites send H.264.
  * `0005-document-all.patch`: `document.all`. YouTube hides its search results
    without it.
  * `0006-native-user-agent.patch`: the preference `user_agent_native_domains`, the
    domains that get Servo's own User-Agent (header and `navigator.userAgent`).
    Vapr sets YouTube's: it stops a video after about half a minute when Servo
    says it is Chrome.

## Building the bridge

1. Clone Servo at the commit in `servo-patches/SERVO_COMMIT` into `C:\servo`
   and run `.\mach bootstrap` (Rust, LLVM, GStreamer MSVC, ...).
2. Apply the patches: `git apply <vapr>\engine\servo-patches\*.patch`.
3. Link the bridge into the workspace:
   `mklink /J C:\servo\ffi\vapr <vapr>\engine\vapr_servo`.
4. Build: `.\mach build --release --manifest-path ffi\vapr\Cargo.toml`
   (`C:\servo\vapr-build.ps1` does this, logs to `vapr-build.log` and runs
   `engine/tools/copy_gstreamer.py`, which copies the GStreamer DLLs and plugins
   Servo needs into `target\release` and `target\release\lib`).

The result is in `C:\servo\target\release`: `vapr_servo.dll` and
`vapr_servo.dll.lib`. CMake (`VAPR_SERVO_DIR`) links the import library and
copies every DLL of that folder, plus the GStreamer plugins from its `lib`
folder (into `gstreamer-plugins`), next to `Vapr.exe`.

## What Servo does not offer (yet)

* One memory-only cookie jar for all tabs (no per-tab jars). Vapr clears it
  when the last browser window closes.
* No request header changes: decoy cookies for trackers are put into the jar
  just before the request (`vapr_engine_set_cookie`).
* No downloads, no context menu, no file picker.

## Built-in VPN: vapr_wireguard

A Rust `cdylib` (`vapr_wireguard/include/vapr_wireguard.h`), used by
`src/VpnManager.cpp`. CMake builds it with cargo (a normal Rust toolchain from
https://rustup.rs, not Servo's) and copies the DLL next to `Vapr.exe`.

* `src/config.rs`: reads WireGuard configuration files. Commands in them
  (`PostUp`, ...) are never run. Tests: `cargo test`.
* `src/tunnel.rs`: WireGuard ([boringtun](https://github.com/cloudflare/boringtun))
  below a TCP/IP stack ([smoltcp](https://github.com/smoltcp-rs/smoltcp)), with a
  SOCKS5 server on 127.0.0.1 in front. Its password is new for every start, so no
  other program can use the tunnel.

Limits: TCP only (all Vapr needs), one server per configuration, and a connection
that is slowed down while it sends and receives at full speed at the same time can
pause for a few seconds (smoltcp's ACKs while the other side's window is closed).
