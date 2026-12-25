/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/. */

//! Vapr's bridge to the Servo web engine. Exposes the small C interface of
//! include/vapr_servo.h: one engine per process, one web view per tab, each
//! drawn by Servo (GPU, through ANGLE) straight into a native child window
//! that Vapr's Qt code owns.

#![allow(clippy::missing_safety_doc)]

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::num::NonZeroIsize;
use std::rc::{Rc, Weak};
use std::str::FromStr;

use dpi::PhysicalSize;
use euclid::Scale;
use keyboard_types::{Code, Key, KeyState, Location, Modifiers, NamedKey};
use raw_window_handle::{
    DisplayHandle, RawDisplayHandle, RawWindowHandle, Win32WindowHandle, WindowHandle,
    WindowsDisplayHandle,
};
use servo::{
    AllowOrDenyRequest, CreateNewWebViewRequest, Cursor, DevicePoint, EmbedderControl,
    EmbedderControlId, EventLoopWaker, InputEvent, KeyboardEvent, LoadStatus, MouseButton,
    MouseButtonAction, MouseButtonEvent, MouseLeftViewportEvent, MouseMoveEvent,
    PermissionRequest, Preferences, RenderingContext, SelectElement,
    SelectElementOptionOrOptgroup, Servo, ServoBuilder, SimpleDialog, UserContentManager,
    UserScript, WebResourceLoad, WebResourceResponse, WebView, WebViewBuilder, WebViewDelegate,
    WebViewId, WebViewPoint, WheelDelta, WheelEvent, WheelMode, WindowRenderingContext,
};
use url::Url;

// ---------------------------------------------------------------------------
// C types (must match include/vapr_servo.h)
// ---------------------------------------------------------------------------

/// Where a popup is drawn (VaprPopupTarget).
#[repr(C)]
pub struct VaprPopupTarget {
    pub window: *mut c_void,
    pub width: u32,
    pub height: u32,
    pub scale: f32,
    pub user_data: *mut c_void,
}

/// Calls from the engine to Vapr (VaprCallbacks).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct VaprCallbacks {
    pub user_data: *mut c_void,
    pub wake: Option<unsafe extern "C" fn(*mut c_void)>,
    pub request: Option<
        unsafe extern "C" fn(*mut c_void, *mut c_void, *const c_char, c_int, *mut c_char, c_int) -> c_int,
    >,
    pub cookie: Option<
        unsafe extern "C" fn(*mut c_void, *const c_char, *const c_char, *const c_char, c_int, c_int) -> c_int,
    >,
    pub certificate: Option<unsafe extern "C" fn(*mut c_void, *const VaprTlsInfo)>,
    pub url_changed: Option<unsafe extern "C" fn(*mut c_void, *const c_char)>,
    pub title_changed: Option<unsafe extern "C" fn(*mut c_void, *const c_char)>,
    pub load_status: Option<unsafe extern "C" fn(*mut c_void, c_int)>,
    pub history_changed: Option<unsafe extern "C" fn(*mut c_void, c_int, c_int)>,
    pub cursor_changed: Option<unsafe extern "C" fn(*mut c_void, c_int)>,
    pub fullscreen_changed: Option<unsafe extern "C" fn(*mut c_void, c_int)>,
    pub crashed: Option<unsafe extern "C" fn(*mut c_void, *const c_char)>,
    pub new_frame: Option<unsafe extern "C" fn(*mut c_void)>,
    pub create_popup: Option<unsafe extern "C" fn(*mut c_void, *mut VaprPopupTarget) -> c_int>,
    pub popup_created: Option<unsafe extern "C" fn(*mut c_void, *mut VaprView)>,
    pub dialog: Option<unsafe extern "C" fn(*mut c_void, c_int, c_int, *const c_char, *const c_char)>,
    pub select: Option<unsafe extern "C" fn(*mut c_void, c_int, *const c_char, c_int, c_int, c_int)>,
}

/// TLS details of a page load (VaprTlsInfo).
#[repr(C)]
pub struct VaprTlsInfo {
    pub url: *const c_char,
    pub protocol: *const c_char,
    pub cipher: *const c_char,
    pub key_exchange: *const c_char,
    pub certificates: *const *const u8,
    pub certificate_sizes: *const usize,
    pub certificate_count: c_int,
}

/// Engine options (VaprEngineOptions).
#[repr(C)]
pub struct VaprEngineOptions {
    pub proxy: *const c_char,
    pub user_agent: *const c_char,
    pub gstreamer_plugins: *const c_char,
}

// Load status values (VaprLoadStatus)
const LOAD_STARTED: c_int = 0;
const LOAD_HEAD_PARSED: c_int = 1;
const LOAD_COMPLETE: c_int = 2;

// Request decisions (VaprRequestAction)
const REQUEST_BLOCK: c_int = 1;
const REQUEST_REDIRECT: c_int = 2;

// Size of the redirect buffer handed to VaprCallbacks.request
const REDIRECT_BUFFER: usize = 4096;

// Dialog kinds (VaprDialogKind)
const DIALOG_ALERT: c_int = 0;
const DIALOG_CONFIRM: c_int = 1;
const DIALOG_PROMPT: c_int = 2;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Copies a C string (null or invalid UTF-8 gives an empty string).
unsafe fn from_c(text: *const c_char) -> String {
    if text.is_null() {
        return String::new();
    }

    unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned()
}

/// Makes a C string (inner zero bytes are removed).
fn to_c(text: &str) -> CString {
    CString::new(text.replace('\0', "")).unwrap_or_default()
}

/// Registrable domain (eTLD+1) of a host, used to tell third-party cookies apart.
fn site_of(host: &str) -> String {
    net_traits::pub_domains::reg_suffix(host.trim_start_matches('.')).to_ascii_lowercase()
}

/// Physical position inside a view.
fn point(x: f32, y: f32) -> WebViewPoint {
    WebViewPoint::Device(DevicePoint::new(x, y))
}

/// Wakes Qt's event loop from any thread (VaprCallbacks.wake).
#[derive(Clone)]
struct Waker {
    callback: Option<unsafe extern "C" fn(*mut c_void)>,
    user_data: usize,
}

// SAFETY: Vapr's wake callback may be called from any thread (documented in vapr_servo.h).
unsafe impl Send for Waker {}
unsafe impl Sync for Waker {}

impl EventLoopWaker for Waker {
    fn clone_box(&self) -> Box<dyn EventLoopWaker> {
        Box::new(self.clone())
    }

    fn wake(&self) {
        if let Some(callback) = self.callback {
            unsafe { callback(self.user_data as *mut c_void) };
        }
    }
}

// ---------------------------------------------------------------------------
// Engine and views
// ---------------------------------------------------------------------------

/// A view's entry in the engine: its Vapr user data.
struct ViewRecord {
    user_data: *mut c_void,
}

/// State shared by the engine handle, the views and the delegate.
struct Shared {
    servo: Servo,
    callbacks: VaprCallbacks,
    user_content: Rc<UserContentManager>,
    delegate: RefCell<Option<Rc<Delegate>>>,
    views: RefCell<HashMap<WebViewId, ViewRecord>>,
    next_control: Cell<c_int>,
    dialogs: RefCell<HashMap<c_int, SimpleDialog>>,
    selects: RefCell<HashMap<c_int, SelectElement>>,
}

impl Shared {
    /// Vapr user data of a web view (null when unknown).
    fn user_data(&self, webview: &WebView) -> *mut c_void {
        self.views
            .borrow()
            .get(&webview.id())
            .map_or(std::ptr::null_mut(), |record| record.user_data)
    }

    /// Number for a new dialog or <select> list.
    fn next_control_id(&self) -> c_int {
        let id = self.next_control.get().wrapping_add(1).max(1);
        self.next_control.set(id);
        id
    }
}

/// The engine handle given to Vapr.
pub struct VaprEngine {
    shared: Rc<Shared>,
}

/// A view handle given to Vapr.
pub struct VaprView {
    shared: Rc<Shared>,
    webview: WebView,
    rendering_context: Rc<WindowRenderingContext>,
}

/// Creates the rendering context of a native child window.
fn window_context(window: *mut c_void, width: u32, height: u32) -> Option<Rc<WindowRenderingContext>> {
    let hwnd = NonZeroIsize::new(window as isize)?;
    let raw_window = RawWindowHandle::Win32(Win32WindowHandle::new(hwnd));
    let raw_display = RawDisplayHandle::Windows(WindowsDisplayHandle::new());

    // SAFETY: Vapr keeps the window alive until the view is destroyed.
    let window_handle = unsafe { WindowHandle::borrow_raw(raw_window) };
    let display_handle = unsafe { DisplayHandle::borrow_raw(raw_display) };
    let size = PhysicalSize::new(width.max(1), height.max(1));

    match WindowRenderingContext::new(display_handle, window_handle, size) {
        Ok(context) => Some(Rc::new(context)),
        Err(error) => {
            log::error!("Vapr: no rendering context for the window: {error:?}");
            None
        },
    }
}

/// Receives Servo's calls for every web view and passes them on to Vapr.
struct Delegate {
    shared: Weak<Shared>,
}

impl Delegate {
    /// Runs "call" with the shared state and the view's user data, when both exist.
    fn with(&self, webview: &WebView, call: impl FnOnce(&Shared, *mut c_void)) {
        if let Some(shared) = self.shared.upgrade() {
            let user_data = shared.user_data(webview);

            if !user_data.is_null() {
                call(&shared, user_data);
            }
        }
    }
}

impl WebViewDelegate for Delegate {
    fn notify_url_changed(&self, webview: WebView, url: Url) {
        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.url_changed {
                let text = to_c(url.as_str());
                unsafe { callback(view, text.as_ptr()) };
            }
        });
    }

    fn notify_page_title_changed(&self, webview: WebView, title: Option<String>) {
        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.title_changed {
                let text = to_c(title.as_deref().unwrap_or(""));
                unsafe { callback(view, text.as_ptr()) };
            }
        });
    }

    fn notify_load_status_changed(&self, webview: WebView, status: LoadStatus) {
        let value = match status {
            LoadStatus::Started => LOAD_STARTED,
            LoadStatus::HeadParsed => LOAD_HEAD_PARSED,
            LoadStatus::Complete | LoadStatus::Stopped => LOAD_COMPLETE,
        };

        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.load_status {
                unsafe { callback(view, value) };
            }
        });
    }

    fn notify_history_changed(&self, webview: WebView, entries: Vec<Url>, current: usize) {
        let back = (current > 0) as c_int;
        let forward = (current + 1 < entries.len()) as c_int;

        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.history_changed {
                unsafe { callback(view, back, forward) };
            }
        });
    }

    fn notify_cursor_changed(&self, webview: WebView, cursor: Cursor) {
        let value = match cursor {
            Cursor::Named(named) => named as c_int,
            Cursor::Image(_) => 1,
        };

        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.cursor_changed {
                unsafe { callback(view, value) };
            }
        });
    }

    fn notify_fullscreen_state_changed(&self, webview: WebView, fullscreen: bool) {
        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.fullscreen_changed {
                unsafe { callback(view, fullscreen as c_int) };
            }
        });
    }

    fn notify_crashed(&self, webview: WebView, reason: String, _backtrace: Option<String>) {
        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.crashed {
                let text = to_c(&reason);
                unsafe { callback(view, text.as_ptr()) };
            }
        });
    }

    fn notify_new_frame_ready(&self, webview: WebView) {
        self.with(&webview, |shared, view| {
            if let Some(callback) = shared.callbacks.new_frame {
                unsafe { callback(view) };
            }
        });
    }

    fn request_create_new(&self, parent: WebView, request: CreateNewWebViewRequest) {
        let Some(shared) = self.shared.upgrade() else {
            return;
        };
        let parent_data = shared.user_data(&parent);
        let Some(create) = shared.callbacks.create_popup else {
            return;
        };

        if parent_data.is_null() {
            return;
        }

        let mut target = VaprPopupTarget {
            window: std::ptr::null_mut(),
            width: 0,
            height: 0,
            scale: 1.0,
            user_data: std::ptr::null_mut(),
        };

        // Refused popups: dropping the request answers "no new web view"
        if unsafe { create(parent_data, &mut target) } == 0 || target.window.is_null() {
            return;
        }

        let Some(rendering_context) = window_context(target.window, target.width, target.height) else {
            return;
        };
        let Some(delegate) = shared.delegate.borrow().clone() else {
            return;
        };
        let webview = request
            .builder(rendering_context.clone())
            .hidpi_scale_factor(Scale::new(target.scale))
            .user_content_manager(shared.user_content.clone())
            .delegate(delegate)
            .build();

        shared
            .views
            .borrow_mut()
            .insert(webview.id(), ViewRecord { user_data: target.user_data });

        let handle = Box::into_raw(Box::new(VaprView {
            shared: shared.clone(),
            webview,
            rendering_context,
        }));

        if let Some(created) = shared.callbacks.popup_created {
            unsafe { created(target.user_data, handle) };
        }
    }

    fn request_permission(&self, _webview: WebView, request: PermissionRequest) {
        // Camera, microphone, location, notifications and the like are always refused
        request.deny();
    }

    fn request_protocol_handler(
        &self,
        _webview: WebView,
        _registration: servo::protocol_handler::ProtocolHandlerRegistration,
        request: AllowOrDenyRequest,
    ) {
        request.deny();
    }

    fn load_web_resource(&self, webview: WebView, load: WebResourceLoad) {
        let Some(shared) = self.shared.upgrade() else {
            return;
        };
        let Some(callback) = shared.callbacks.request else {
            return;
        };
        let view = shared.user_data(&webview);
        let url = to_c(load.request().url.as_str());
        let mut redirect = vec![0 as c_char; REDIRECT_BUFFER];
        let action = unsafe {
            callback(
                shared.callbacks.user_data,
                view,
                url.as_ptr(),
                load.request().is_for_main_frame as c_int,
                redirect.as_mut_ptr(),
                REDIRECT_BUFFER as c_int,
            )
        };

        if action == REQUEST_BLOCK {
            let response = WebResourceResponse::new(load.request().url.clone().into_url());
            load.intercept(response).cancel();
        } else if action == REQUEST_REDIRECT {
            let target = unsafe { from_c(redirect.as_ptr()) };

            if let Ok(location) = http::HeaderValue::from_str(&target) {
                let mut headers = http::HeaderMap::new();
                headers.insert(http::header::LOCATION, location);
                let response = WebResourceResponse::new(load.request().url.clone().into_url())
                    .status_code(http::StatusCode::TEMPORARY_REDIRECT)
                    .headers(headers);
                load.intercept(response).finish();
            }
        }
    }

    fn show_embedder_control(&self, webview: WebView, control: EmbedderControl) {
        let Some(shared) = self.shared.upgrade() else {
            return;
        };
        let view = shared.user_data(&webview);

        match control {
            EmbedderControl::SimpleDialog(dialog) => {
                let Some(callback) = shared.callbacks.dialog else {
                    return;
                };

                if view.is_null() {
                    return;
                }

                let (kind, message, default_text) = match &dialog {
                    SimpleDialog::Alert(alert) => (DIALOG_ALERT, alert.message().to_owned(), String::new()),
                    SimpleDialog::Confirm(confirm) => {
                        (DIALOG_CONFIRM, confirm.message().to_owned(), String::new())
                    },
                    SimpleDialog::Prompt(prompt) => (
                        DIALOG_PROMPT,
                        prompt.message().to_owned(),
                        prompt.current_value().to_owned(),
                    ),
                };
                let id = shared.next_control_id();
                shared.dialogs.borrow_mut().insert(id, dialog);
                let message = to_c(&message);
                let default_text = to_c(&default_text);
                unsafe { callback(view, id, kind, message.as_ptr(), default_text.as_ptr()) };
            },
            EmbedderControl::SelectElement(select) => {
                let Some(callback) = shared.callbacks.select else {
                    return;
                };

                if view.is_null() {
                    return;
                }

                // One line per option: "-" marks disabled options, "#" group labels
                let mut lines = Vec::new();
                let mut ids = Vec::new();
                let selected = select.selected_options().first().copied();
                let mut selected_index = -1;

                for item in select.options() {
                    match item {
                        SelectElementOptionOrOptgroup::Option(option) => {
                            if Some(option.id) == selected {
                                selected_index = lines.len() as c_int;
                            }

                            lines.push(format!("{}{}", if option.is_disabled { "-" } else { "" }, option.label));
                            ids.push(Some(option.id));
                        },
                        SelectElementOptionOrOptgroup::Optgroup { label, options } => {
                            lines.push(format!("#{label}"));
                            ids.push(None);

                            for option in options {
                                if Some(option.id) == selected {
                                    selected_index = lines.len() as c_int;
                                }

                                lines.push(format!("{}{}", if option.is_disabled { "-" } else { "" }, option.label));
                                ids.push(Some(option.id));
                            }
                        },
                    }
                }

                let position = select.position();
                let id = shared.next_control_id();
                shared.selects.borrow_mut().insert(id, select);
                SELECT_IDS.with(|map| map.borrow_mut().insert(id, ids));
                let text = to_c(&lines.join("\n").replace('\r', " "));
                unsafe {
                    callback(
                        view,
                        id,
                        text.as_ptr(),
                        selected_index,
                        position.min.x,
                        position.max.y,
                    )
                };
            },
            EmbedderControl::ContextMenu(menu) => menu.dismiss(),
            EmbedderControl::FilePicker(picker) => picker.dismiss(),
            EmbedderControl::ColorPicker(mut picker) => {
                picker.select(None);
                picker.submit();
            },
            _ => {},
        }
    }

    fn hide_embedder_control(&self, _webview: WebView, _control_id: EmbedderControlId) {}
}

thread_local! {
    // Servo option ids of each open <select> list, by line
    static SELECT_IDS: RefCell<HashMap<c_int, Vec<Option<usize>>>> = RefCell::new(HashMap::new());
}

// ---------------------------------------------------------------------------
// Engine functions
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_create(
    options: *const VaprEngineOptions,
    callbacks: *const VaprCallbacks,
) -> *mut VaprEngine {
    if options.is_null() || callbacks.is_null() {
        return std::ptr::null_mut();
    }

    let options = unsafe { &*options };
    let callbacks = unsafe { *callbacks };
    let plugins = unsafe { from_c(options.gstreamer_plugins) };

    if !plugins.is_empty() {
        // SAFETY: called before Servo starts any thread
        unsafe { std::env::set_var("GST_PLUGIN_PATH", plugins) };
    }

    let _ = rustls::crypto::aws_lc_rs::default_provider().install_default();

    // Memory only: no storage directory, no disk cache, HTTPS only, no risky APIs
    let mut preferences = Preferences::default();
    let proxy = unsafe { from_c(options.proxy) };
    preferences.network_http_proxy_uri = proxy.clone();
    preferences.network_https_proxy_uri = proxy;
    preferences.network_http_no_proxy = String::new();
    preferences.network_enforce_tls_enabled = true;
    preferences.user_agent = unsafe { from_c(options.user_agent) };
    preferences.devtools_server_enabled = false;
    preferences.dom_webgpu_enabled = false;
    preferences.dom_bluetooth_enabled = false;
    preferences.dom_gamepad_enabled = false;
    preferences.dom_geolocation_enabled = false;
    preferences.dom_notification_enabled = false;
    preferences.dom_serviceworker_enabled = false;
    preferences.dom_webrtc_enabled = false;
    preferences.dom_webxr_enabled = false;

    // Off by default in Servo, but sites such as YouTube stop with an error (blank page) without it
    preferences.dom_intersection_observer_enabled = true;

    // Media Source Extensions (Vapr patch of Servo): YouTube and other players need them
    preferences.dom_media_source_enabled = true;

    // YouTube checks that the browser is what it says it is and stops the video after about
    // half a minute when Servo says it is Chrome. It is told the truth: Servo's own User-Agent
    preferences.user_agent_native_domains = "youtube.com,youtube-nocookie.com".to_owned();

    // Cookies: Vapr decides for every cookie (Vapr patch of Servo's network code)
    let cookie_callback = callbacks.cookie;
    let cookie_user_data = callbacks.user_data as usize;
    net::cookie_policy::set_cookie_policy(Box::new(move |url, initiator, name, from_http| {
        let Some(callback) = cookie_callback else {
            return true;
        };
        let host = Url::parse(url)
            .ok()
            .and_then(|parsed| parsed.host_str().map(str::to_owned))
            .unwrap_or_default();
        let third_party = !initiator.is_empty() && site_of(&host) != site_of(initiator);
        let url = to_c(url);
        let initiator = to_c(initiator);
        let name = to_c(name);

        unsafe {
            callback(
                cookie_user_data as *mut c_void,
                url.as_ptr(),
                initiator.as_ptr(),
                name.as_ptr(),
                third_party as c_int,
                from_http as c_int,
            ) != 0
        }
    }));

    // Certificate of every loaded page (Vapr patch of Servo's network code)
    let certificate_callback = callbacks.certificate;
    net::tls_observer::set_tls_observer(Box::new(move |url, info| {
        let Some(callback) = certificate_callback else {
            return;
        };
        let url = to_c(url);
        let protocol = to_c(&info.protocol_version.as_ref().map(|v| format!("{v:?}")).unwrap_or_default());
        let cipher = to_c(&info.cipher_suite.as_ref().map(|v| format!("{v:?}")).unwrap_or_default());
        let key_exchange = to_c(&info.kea_group_name.as_ref().map(|v| format!("{v:?}")).unwrap_or_default());
        let certificates: Vec<*const u8> = info.certificate_chain_der.iter().map(|der| der.as_ptr()).collect();
        let sizes: Vec<usize> = info.certificate_chain_der.iter().map(Vec::len).collect();
        let details = VaprTlsInfo {
            url: url.as_ptr(),
            protocol: protocol.as_ptr(),
            cipher: cipher.as_ptr(),
            key_exchange: key_exchange.as_ptr(),
            certificates: certificates.as_ptr(),
            certificate_sizes: sizes.as_ptr(),
            certificate_count: certificates.len() as c_int,
        };

        // SAFETY: every pointer stays valid until the callback returns (it copies what it needs)
        unsafe { callback(cookie_user_data as *mut c_void, &details) };
    }));

    let waker = Waker {
        callback: callbacks.wake,
        user_data: callbacks.user_data as usize,
    };
    let servo = ServoBuilder::default()
        .preferences(preferences)
        .event_loop_waker(Box::new(waker))
        .build();
    let user_content = Rc::new(UserContentManager::new(&servo));
    let shared = Rc::new_cyclic(|weak: &Weak<Shared>| Shared {
        servo,
        callbacks,
        user_content,
        delegate: RefCell::new(Some(Rc::new(Delegate { shared: weak.clone() }))),
        views: RefCell::new(HashMap::new()),
        next_control: Cell::new(0),
        dialogs: RefCell::new(HashMap::new()),
        selects: RefCell::new(HashMap::new()),
    });

    Box::into_raw(Box::new(VaprEngine { shared }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_spin(engine: *mut VaprEngine) {
    if let Some(engine) = unsafe { engine.as_ref() } {
        engine.shared.servo.spin_event_loop();
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_add_user_script(engine: *mut VaprEngine, source: *const c_char) {
    if let Some(engine) = unsafe { engine.as_ref() } {
        let script = UserScript::new(unsafe { from_c(source) }, None);
        engine.shared.user_content.add_script(Rc::new(script));
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_set_cookie(
    engine: *mut VaprEngine,
    url: *const c_char,
    set_cookie: *const c_char,
) {
    let Some(engine) = (unsafe { engine.as_ref() }) else {
        return;
    };
    let Ok(url) = Url::parse(&unsafe { from_c(url) }) else {
        return;
    };

    if let Ok(cookie) = cookie::Cookie::parse(unsafe { from_c(set_cookie) }) {
        engine
            .shared
            .servo
            .site_data_manager()
            .set_cookie_for_url(url, cookie.into_owned(), None);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_clear_cookies(engine: *mut VaprEngine) {
    if let Some(engine) = unsafe { engine.as_ref() } {
        engine.shared.servo.site_data_manager().clear_cookies(None);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_clear_site(engine: *mut VaprEngine, site: *const c_char) {
    let Some(engine) = (unsafe { engine.as_ref() }) else {
        return;
    };
    let site = unsafe { from_c(site) };

    if site.is_empty() {
        return;
    }

    engine.shared.servo.site_data_manager().clear_site_data(
        &[site.as_str()],
        servo::StorageType::Cookies | servo::StorageType::Local | servo::StorageType::Session,
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_site_of(host: *const c_char, out: *mut c_char, size: c_int) -> c_int {
    let host = unsafe { from_c(host) };
    let site = site_of(&host);
    let bytes = site.as_bytes();

    if out.is_null() || bytes.len() + 1 > size.max(0) as usize {
        return -1;
    }

    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out as *mut u8, bytes.len());
        *out.add(bytes.len()) = 0;
    }

    bytes.len() as c_int
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_engine_destroy(engine: *mut VaprEngine) {
    if engine.is_null() {
        return;
    }

    let engine = unsafe { Box::from_raw(engine) };
    engine.shared.dialogs.borrow_mut().clear();
    engine.shared.selects.borrow_mut().clear();
    engine.shared.delegate.borrow_mut().take();
    engine.shared.servo.site_data_manager().clear_cookies(None);
    drop(engine);
}

// ---------------------------------------------------------------------------
// View functions
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_create(
    engine: *mut VaprEngine,
    window: *mut c_void,
    width: u32,
    height: u32,
    scale: f32,
    url: *const c_char,
    user_data: *mut c_void,
) -> *mut VaprView {
    let Some(engine) = (unsafe { engine.as_ref() }) else {
        return std::ptr::null_mut();
    };
    let Some(rendering_context) = window_context(window, width, height) else {
        return std::ptr::null_mut();
    };
    let Some(delegate) = engine.shared.delegate.borrow().clone() else {
        return std::ptr::null_mut();
    };
    let mut builder = WebViewBuilder::new(&engine.shared.servo, rendering_context.clone())
        .hidpi_scale_factor(Scale::new(scale))
        .user_content_manager(engine.shared.user_content.clone())
        .delegate(delegate);

    if let Ok(address) = Url::parse(&unsafe { from_c(url) }) {
        builder = builder.url(address);
    }

    let webview = builder.build();
    engine
        .shared
        .views
        .borrow_mut()
        .insert(webview.id(), ViewRecord { user_data });

    Box::into_raw(Box::new(VaprView {
        shared: engine.shared.clone(),
        webview,
        rendering_context,
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_destroy(view: *mut VaprView) {
    if view.is_null() {
        return;
    }

    let view = unsafe { Box::from_raw(view) };
    view.shared.views.borrow_mut().remove(&view.webview.id());
    drop(view);
}

/// Runs "call" with a view, when the handle is not null.
unsafe fn with_view(view: *mut VaprView, call: impl FnOnce(&VaprView)) {
    if let Some(view) = unsafe { view.as_ref() } {
        call(view);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_load(view: *mut VaprView, url: *const c_char) {
    unsafe {
        with_view(view, |view| {
            if let Ok(address) = Url::parse(&from_c(url)) {
                view.webview.load(address);
            }
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_reload(view: *mut VaprView) {
    unsafe { with_view(view, |view| view.webview.reload()) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_go_back(view: *mut VaprView) {
    unsafe {
        with_view(view, |view| {
            view.webview.go_back(1);
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_go_forward(view: *mut VaprView) {
    unsafe {
        with_view(view, |view| {
            view.webview.go_forward(1);
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_resize(view: *mut VaprView, width: u32, height: u32) {
    unsafe {
        with_view(view, |view| {
            view.webview.resize(PhysicalSize::new(width.max(1), height.max(1)));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_set_scale(view: *mut VaprView, scale: f32) {
    unsafe { with_view(view, |view| view.webview.set_hidpi_scale_factor(Scale::new(scale))) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_paint(view: *mut VaprView) {
    unsafe {
        with_view(view, |view| {
            let _ = view.rendering_context.make_current();
            view.webview.paint();
            view.rendering_context.present();
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_set_zoom(view: *mut VaprView, zoom: f32) {
    unsafe { with_view(view, |view| view.webview.set_page_zoom(zoom)) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_set_focus(view: *mut VaprView, focused: c_int) {
    unsafe { with_view(view, |view| view.webview.set_focused(focused != 0)) };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_set_visible(view: *mut VaprView, visible: c_int) {
    unsafe {
        with_view(view, |view| {
            if visible != 0 {
                view.webview.show();
            } else {
                view.webview.hide();
            }
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_mouse_move(view: *mut VaprView, x: f32, y: f32) {
    unsafe {
        with_view(view, |view| {
            view.webview
                .notify_input_event(InputEvent::MouseMove(MouseMoveEvent::new(point(x, y))));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_mouse_button(view: *mut VaprView, down: c_int, button: c_int, x: f32, y: f32) {
    let action = if down != 0 {
        MouseButtonAction::Down
    } else {
        MouseButtonAction::Up
    };
    let button = match button {
        0 => MouseButton::Primary,
        1 => MouseButton::Auxiliary,
        2 => MouseButton::Secondary,
        3 => MouseButton::Back,
        4 => MouseButton::Forward,
        other => MouseButton::Other(other as u16),
    };

    unsafe {
        with_view(view, |view| {
            view.webview.notify_input_event(InputEvent::MouseButton(MouseButtonEvent::new(
                action,
                button,
                point(x, y),
            )));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_mouse_leave(view: *mut VaprView) {
    unsafe {
        with_view(view, |view| {
            view.webview
                .notify_input_event(InputEvent::MouseLeftViewport(MouseLeftViewportEvent::default()));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_wheel(
    view: *mut VaprView,
    dx: f64,
    dy: f64,
    x: f32,
    y: f32,
    line_mode: c_int,
) {
    let mode = if line_mode != 0 {
        WheelMode::DeltaLine
    } else {
        WheelMode::DeltaPixel
    };

    unsafe {
        with_view(view, |view| {
            view.webview.notify_input_event(InputEvent::Wheel(WheelEvent::new(
                WheelDelta { x: dx, y: dy, z: 0.0, mode },
                point(x, y),
                Modifiers::default(),
            )));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_key(
    view: *mut VaprView,
    down: c_int,
    key: *const c_char,
    code: *const c_char,
    modifiers: u32,
    repeat: c_int,
) {
    let key_text = unsafe { from_c(key) };
    let code_text = unsafe { from_c(code) };
    let mut flags = Modifiers::empty();

    if modifiers & 1 != 0 {
        flags |= Modifiers::SHIFT;
    }

    if modifiers & 2 != 0 {
        flags |= Modifiers::CONTROL;
    }

    if modifiers & 4 != 0 {
        flags |= Modifiers::ALT;
    }

    if modifiers & 8 != 0 {
        flags |= Modifiers::META;
    }

    let event = keyboard_types::KeyboardEvent {
        state: if down != 0 { KeyState::Down } else { KeyState::Up },
        key: Key::from_str(&key_text).unwrap_or(Key::Named(NamedKey::Unidentified)),
        code: Code::from_str(&code_text).unwrap_or(Code::Unidentified),
        location: Location::Standard,
        modifiers: flags,
        repeat: repeat != 0,
        is_composing: false,
    };

    unsafe {
        with_view(view, |view| {
            view.webview
                .notify_input_event(InputEvent::Keyboard(KeyboardEvent::new(event)));
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_dialog_respond(
    view: *mut VaprView,
    dialog_id: c_int,
    confirmed: c_int,
    text: *const c_char,
) {
    let text = unsafe { from_c(text) };

    unsafe {
        with_view(view, |view| {
            let Some(dialog) = view.shared.dialogs.borrow_mut().remove(&dialog_id) else {
                return;
            };

            match dialog {
                SimpleDialog::Alert(alert) => alert.confirm(),
                SimpleDialog::Confirm(confirm) => {
                    if confirmed != 0 {
                        confirm.confirm();
                    } else {
                        confirm.dismiss();
                    }
                },
                SimpleDialog::Prompt(mut prompt) => {
                    if confirmed != 0 {
                        prompt.set_current_value(&text);
                        prompt.confirm();
                    } else {
                        prompt.dismiss();
                    }
                },
            }
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_select_respond(view: *mut VaprView, select_id: c_int, index: c_int) {
    unsafe {
        with_view(view, |view| {
            let Some(mut select) = view.shared.selects.borrow_mut().remove(&select_id) else {
                return;
            };
            let ids = SELECT_IDS.with(|map| map.borrow_mut().remove(&select_id)).unwrap_or_default();

            if index >= 0 {
                if let Some(Some(option)) = ids.get(index as usize) {
                    select.select(vec![*option]);
                }
            }

            select.submit();
        })
    };
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn vapr_view_run_script(view: *mut VaprView, source: *const c_char) {
    let source = unsafe { from_c(source) };

    unsafe {
        with_view(view, |view| {
            view.webview.evaluate_javascript(source, |_| {});
        })
    };
}
