# Vapr - Private Browser

*Everything disappears the moment you close an app.*

Vapr is a zero-trace, high-security private browser for Windows 11, made by
**Pronic Apps, Roman Verhovšek s.p.** It is written in Qt (C++ and QML,
Material style) and has its own browser windows: tabs, address bar and
navigation are Vapr's own user interface. Pages are rendered by
**[Servo](https://servo.org)**, an open-source web engine written in Rust,
embedded through Vapr's own bridge library (`vapr_servo.dll`). No history,
cookies or site data are stored on disk.

![Vapr screenshot 1](screen1.png)

![Vapr screenshot 2](screen2.png)

Version: **0.4** (`VAPR_VERSION_MAJOR` / `VAPR_VERSION_MINOR` in `CMakeLists.txt`;
the build number is in `buildrun.txt` and goes up by one on every build, it
never resets).

## What it does

- **Lives in the system tray.** At start-up Vapr shows a 2-second intro, moves
  to the tray and opens the private window. Tray notifications disappear after
  2 seconds. Only one Vapr
  with one main window runs at a time; starting it again shows that window.
- **One private window with tabs.** Everything opens in a tab of the same
  window, which can be burned at once from there or from the main window. Pages a page opens (`window.open`,
  `target="_blank"`, sign-in pop-ups) open in a new tab. A new empty tab
  puts the cursor in the address bar.
- **Zero storage.** Cookies, cache, `localStorage`, `sessionStorage` and
  IndexedDB live in memory only. No history, form data, passwords, service
  workers or crash reports. Leftovers (also from older Vapr versions) are
  shredded when Vapr exits and again at the next start.
- **Secure connections only.** HTTP page loads are upgraded to HTTPS, HTTP
  sub-resources and non-TLS data are dropped, TLS 1.2 or newer by default
  (strict TLS 1.3 only is an option, enforced by the interceptor).
- **Cookies.** Third-party cookies are always blocked. A site's own cookies
  live in memory only while one of your tabs shows the site; as soon as you
  close its last tab or browse elsewhere, its cookies and site storage are
  wiped. Sites on the trust list keep their cookies until the private
  window closes. **Block all cookies** in Settings refuses every cookie, also
  of trusted sites. Known analytics trackers can be fed random decoy cookies
  (cookie spoofing).
- **Cookie banners.** Common consent banners are answered automatically with
  *Reject all* / *Only necessary*.
- **Network interceptor.** Servo is locked to Vapr's local proxy: tracker,
  miner and malware domains are blocked before a connection opens; DNS goes
  over HTTPS (Cloudflare or Quad9) or through Tor / your own SOCKS5 proxy.
  The main window shows a live log of what was allowed, blocked, stripped,
  wiped or spoofed.
- **Anti-fingerprinting.** One uniform profile for every Vapr user
  (User-Agent, language, screen, hardware, platform), Tor-style letterboxing
  in 200 x 100 steps, canvas, WebGL and audio read-back noise, and WebRTC,
  Battery, Bluetooth, USB, HID, Serial and device lists removed. Permission
  requests (camera, microphone, location, notifications) are always refused.
- **Certificate details.** A click on the padlock shows the protocol, cipher and
  certificate chain Servo verified for the page.
- **Bookmarks.** Star button, folders, organizer and a bookmarks toolbar. They
  are the only browsing data Vapr keeps: added by you, encrypted for your
  Windows account (DPAPI).
- **Zoom.** Ctrl++, Ctrl+-, Ctrl+0 or Ctrl+wheel; the zoom percentage is shown
  for 2 seconds.
- **Mouse wheel.** Pages scroll in the usual Windows direction, vertically and
  (with a tilting wheel) sideways.
- **Audio and video** through GStreamer (shipped with Vapr), YouTube included.
  YouTube is the one site that is told Vapr's real engine (Servo) in the
  User-Agent: it stops videos when the browser claims to be Chrome.
- **Remembers window sizes only.** The size of the main window and of the
  private window are kept for next time (nothing about what was
  in them). Until a size is stored, windows open at 85% of the screen.
- **Talks to nobody.** No updates, telemetry, safe-browsing or other
  background traffic: only the pages you open.

Known gaps: all tabs share one memory-only cookie jar (Servo has no per-tab
jars; sites are wiped per site instead), no downloads, context menu or file
picker yet, the time zone and installed fonts are not hidden, the
fingerprint shield does not run inside web workers, and freed memory is not
zeroed.

## Settings

Settings are stored in the registry under `HKCU\Software\Vapr\Vapr` and
apply as soon as they change:

| Setting | Default |
|---|---|
| Dark mode | Off |
| Route (Direct, Tor Browser, Tor service, custom SOCKS5) | Direct |
| DNS over HTTPS resolver | Cloudflare |
| Strict TLS 1.3 only | Off |
| Block all cookies | Off |
| Decoy cookies for analytics trackers | On |

The same registry key holds the cookie trust list, the encrypted bookmarks and
the remembered window sizes.

## Project layout

| Path | Contents |
|---|---|
| `src/` | C++ core: browser engine (Servo start-up, cookie and request policy, session list), `ServoView` (native page window and input), request interceptor, settings, single instance, tray, interceptor proxy, DoH resolver, request filter, trust list, shredder, secure memory |
| `qml/` | User interface: intro, main window, private browser window and tab, Settings, Help, About and Exit dialogs |
| `engine/` | Servo bridge crate `vapr_servo` (Rust, C API in `include/vapr_servo.h`), Vapr's Servo patches, runtime copy script; see `engine/README.md` |
| `resources/` | Icons, splash image, Pronic Apps logo, built-in help (`help/help.html`), filter lists, fingerprint shield and consent helper (`engine/shield.js`, `engine/consent.js`) |
| `installer/` | Inno Setup script `Vapr.iss` |
| `installables/` | Released installers |
| `cmake/` | Build number bump script, Servo runtime copy script |
| `tools/` | Icon generator |

## Building

Requirements:

- Windows 11
- Qt 6.8 or newer, **MSVC 2022 64-bit** kit (Qt Quick Controls 2, Qt SVG).
  The Servo bridge is built for MSVC, so MinGW cannot link it; CMake stops
  with an error if it is used.
- Visual Studio 2022 or newer with the C++ workload, CMake 3.21 or newer
- Servo's build tools (`mach bootstrap`: Rust, LLVM, GStreamer and more)
- Inno Setup 6 for the installer

1. Build the Servo bridge (details in `engine/README.md`): clone Servo at the
   commit in `engine/servo-patches/SERVO_COMMIT` to `C:\servo`, apply the
   patches, link `engine/vapr_servo` as `C:\servo\ffi\vapr`, then run
   `C:\servo\vapr-build.ps1`. It builds `vapr_servo.dll` and copies ANGLE and
   the GStreamer libraries and plugins into `C:\servo\target\release`.

2. Configure and build Vapr from a *x64 Native Tools Command Prompt*:

   ```powershell
   cmake -S . -B build/msvc-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
   cmake --build build/msvc-release
   ```

   `VAPR_SERVO_DIR` (default `C:/servo/target/release`) points to the bridge.
   After linking, the Servo runtime is copied next to `Vapr.exe`.

3. Build the installer (needs `windeployqt` and `ISCC`):

   ```powershell
   cmake --build build/msvc-release --target installer
   ```

The installer puts Vapr in `C:\Program Files\Vapr` (with the Qt runtime,
`vapr_servo.dll`, ANGLE, GStreamer and its plugins), replaces any installed
version (keeping its settings and trust list), and can start Vapr when it
finishes.

## Testing for leaks

Check what still leaks with [Cover Your Tracks](https://coveryourtracks.eff.org/),
[BrowserLeaks](https://browserleaks.com/) and [AmIUnique](https://amiunique.org/).

## Coding standards

C/C++ follows the rules in [CODING_STANDARDS.md](CODING_STANDARDS.md): Allman style, `_ptr` suffix for
pointers, braces on every block, blank lines around `if` / `for` / `while`,
and documented functions, types and globals.

---

© Pronic Apps, Roman Verhovšek s.p. Built with Qt. Web engine: Servo.
