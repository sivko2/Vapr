// Vapr's C interface to the Servo web engine (vapr_servo.dll, built from
// engine/vapr_servo). Every function must be called on the thread that
// created the engine (Qt's main thread), except where noted.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

// The Servo engine (one per process)
typedef struct VaprEngine VaprEngine;

// One web view: a page drawn into a native child window (one per tab)
typedef struct VaprView VaprView;

// Load status reported by VaprCallbacks.load_status
enum VaprLoadStatus
{
    VAPR_LOAD_STARTED = 0,      // The load started
    VAPR_LOAD_HEAD_PARSED = 1,  // The <head> of the page was parsed
    VAPR_LOAD_COMPLETE = 2      // The page and its resources loaded
};

// Decision of VaprCallbacks.request
enum VaprRequestAction
{
    VAPR_REQUEST_ALLOW = 0,     // Send the request
    VAPR_REQUEST_BLOCK = 1,     // Fail the request (network error)
    VAPR_REQUEST_REDIRECT = 2   // Redirect to the address written to the buffer
};

// Simple dialogs a page opens (VaprCallbacks.dialog)
enum VaprDialogKind
{
    VAPR_DIALOG_ALERT = 0,      // alert()
    VAPR_DIALOG_CONFIRM = 1,    // confirm()
    VAPR_DIALOG_PROMPT = 2      // prompt()
};

// Mouse buttons (vapr_view_mouse_button)
enum VaprMouseButton
{
    VAPR_MOUSE_LEFT = 0,        // Primary button
    VAPR_MOUSE_MIDDLE = 1,      // Auxiliary button
    VAPR_MOUSE_RIGHT = 2,       // Secondary button
    VAPR_MOUSE_BACK = 3,        // Back button
    VAPR_MOUSE_FORWARD = 4      // Forward button
};

// Keyboard modifier flags (vapr_view_key)
enum VaprModifier
{
    VAPR_MOD_SHIFT = 1,         // Shift key
    VAPR_MOD_CONTROL = 2,       // Control key
    VAPR_MOD_ALT = 4,           // Alt key
    VAPR_MOD_META = 8           // Windows key
};

// Where a popup (window.open, target="_blank") is drawn; filled by VaprCallbacks.create_popup
typedef struct VaprPopupTarget
{
    // Native child window (HWND) of the new tab
    void *window;
    // Size of the window in physical pixels
    uint32_t width;
    uint32_t height;
    // Device pixels per CSS pixel
    float scale;
    // User data of the new view (passed to its callbacks)
    void *user_data;
} VaprPopupTarget;

// TLS details of a page load (VaprCallbacks.certificate); valid only during the call
typedef struct VaprTlsInfo
{
    // Address of the page
    const char *url;
    // Protocol ("TLS 1.3"), cipher suite and key exchange group ("" when unknown)
    const char *protocol;
    const char *cipher;
    const char *key_exchange;
    // Certificates in DER form, the one of the server first, with their sizes and number
    const uint8_t *const *certificates;
    const size_t *certificate_sizes;
    int certificate_count;
} VaprTlsInfo;

// Calls from the engine to Vapr. "view" is the user data given to
// vapr_view_create (or VaprPopupTarget.user_data). All callbacks run on the
// main thread, except wake, cookie and certificate.
typedef struct VaprCallbacks
{
    // Engine user data (first argument of wake, request, cookie and certificate)
    void *user_data;

    // Any thread: the engine has work; call vapr_engine_spin soon on the main thread
    void (*wake)(void *user_data);

    // A request is about to be sent. Write a redirect address (UTF-8, zero
    // terminated) to "redirect" for VAPR_REQUEST_REDIRECT.
    // Parameters: engine user data, view, address, 1 for a page load, redirect buffer and its size.
    // Returns: VaprRequestAction.
    int (*request)(void *user_data, void *view, const char *url, int main_frame, char *redirect, int redirect_size);

    // Network thread: a cookie is about to be stored.
    // Parameters: engine user data, address the cookie is for, host of the page that caused it
    // ("" when unknown), cookie name, 1 when it is third party, 1 when it came from an HTTP response.
    // Returns: 1 to store it, 0 to drop it.
    int (*cookie)(void *user_data, const char *url, const char *initiator, const char *name, int third_party, int from_http);

    // Network thread: a page was loaded over a verified TLS connection.
    // Parameters: engine user data, details (copy what is needed).
    void (*certificate)(void *user_data, const VaprTlsInfo *info);

    // Page events
    void (*url_changed)(void *view, const char *url);
    void (*title_changed)(void *view, const char *title);
    void (*load_status)(void *view, int status);
    void (*history_changed)(void *view, int can_go_back, int can_go_forward);
    void (*cursor_changed)(void *view, int cursor);
    void (*fullscreen_changed)(void *view, int fullscreen);
    void (*crashed)(void *view, const char *reason);

    // A new frame is ready: call vapr_view_paint (on the main thread)
    void (*new_frame)(void *view);

    // A page opens a popup. Create a new tab with a native child window and fill "target".
    // Returns: 1 when the popup was created (vapr_view_popup_created follows), 0 to refuse it.
    int (*create_popup)(void *view, VaprPopupTarget *target);

    // The popup created for "new_view" (VaprPopupTarget.user_data) exists
    void (*popup_created)(void *new_view, VaprView *handle);

    // A page opens alert(), confirm() or prompt(). Answer with vapr_view_dialog_respond.
    void (*dialog)(void *view, int dialog_id, int kind, const char *message, const char *default_text);

    // A page opens the list of a <select> element. "options" holds one label per line
    // (disabled options start with "-", group labels with "#"). Answer with vapr_view_select_respond.
    void (*select)(void *view, int select_id, const char *options, int selected, int x, int y);
} VaprCallbacks;

// Options of the engine (vapr_engine_create)
typedef struct VaprEngineOptions
{
    // Proxy every connection goes through ("http://127.0.0.1:port")
    const char *proxy;
    // Uniform User-Agent header
    const char *user_agent;
    // Folder with the GStreamer plugins (may be null)
    const char *gstreamer_plugins;
} VaprEngineOptions;

/*
 * Creates the engine. Nothing is stored on disk (no storage directory).
 *
 * Parameters:
 * - options: Engine options.
 * - callbacks: Callbacks (copied).
 *
 * Returns: The engine, or null when it could not start.
 */
VaprEngine *vapr_engine_create(const VaprEngineOptions *options, const VaprCallbacks *callbacks);

/*
 * Lets the engine do its pending work (call after VaprCallbacks.wake).
 *
 * Parameters:
 * - engine: Engine.
 */
void vapr_engine_spin(VaprEngine *engine);

/*
 * Adds a script that runs in every frame before the page's own scripts.
 *
 * Parameters:
 * - engine: Engine.
 * - source: JavaScript source (UTF-8).
 */
void vapr_engine_add_user_script(VaprEngine *engine, const char *source);

/*
 * Stores a cookie (used for decoy cookies of analytics trackers).
 *
 * Parameters:
 * - engine: Engine.
 * - url: Address the cookie is for.
 * - set_cookie: Cookie in Set-Cookie form ("name=value; Path=/").
 */
void vapr_engine_set_cookie(VaprEngine *engine, const char *url, const char *set_cookie);

/*
 * Deletes every cookie.
 *
 * Parameters:
 * - engine: Engine.
 */
void vapr_engine_clear_cookies(VaprEngine *engine);

/*
 * Deletes the cookies, localStorage and sessionStorage of one site.
 *
 * Parameters:
 * - engine: Engine.
 * - site: Registrable domain (vapr_site_of), e.g. "example.com".
 */
void vapr_engine_clear_site(VaprEngine *engine, const char *site);

/*
 * Writes the site (registrable domain, eTLD+1) of a host name.
 *
 * Parameters:
 * - host: Host name, e.g. "www.example.co.uk".
 * - out: Buffer for the site.
 * - size: Size of the buffer in bytes.
 *
 * Returns: Length written, or -1 when the buffer is too small.
 */
int vapr_site_of(const char *host, char *out, int size);

/*
 * Shuts the engine down. Destroy every view first.
 *
 * Parameters:
 * - engine: Engine.
 */
void vapr_engine_destroy(VaprEngine *engine);

/*
 * Creates a web view that draws into a native child window.
 *
 * Parameters:
 * - engine: Engine.
 * - window: Native child window (HWND).
 * - width, height: Size of the window in physical pixels.
 * - scale: Device pixels per CSS pixel.
 * - url: Address to load (may be null for an empty page).
 * - user_data: Passed to the view's callbacks.
 *
 * Returns: The view, or null when the window could not be used.
 */
VaprView *vapr_view_create(VaprEngine *engine, void *window, uint32_t width, uint32_t height, float scale,
                           const char *url, void *user_data);

/*
 * Closes a view and frees it.
 *
 * Parameters:
 * - view: View.
 */
void vapr_view_destroy(VaprView *view);

// Navigation
void vapr_view_load(VaprView *view, const char *url);
void vapr_view_reload(VaprView *view);
void vapr_view_go_back(VaprView *view);
void vapr_view_go_forward(VaprView *view);

// Size, painting, zoom and focus
void vapr_view_resize(VaprView *view, uint32_t width, uint32_t height);
void vapr_view_set_scale(VaprView *view, float scale);
void vapr_view_paint(VaprView *view);
void vapr_view_set_zoom(VaprView *view, float zoom);
void vapr_view_set_focus(VaprView *view, int focused);
void vapr_view_set_visible(VaprView *view, int visible);

// Input (coordinates in physical pixels of the view's window)
void vapr_view_mouse_move(VaprView *view, float x, float y);
void vapr_view_mouse_button(VaprView *view, int down, int button, float x, float y);
void vapr_view_mouse_leave(VaprView *view);
void vapr_view_wheel(VaprView *view, double dx, double dy, float x, float y, int line_mode);
// "key" is a W3C key value ("a", "Enter", "ArrowLeft"), "code" a W3C code ("KeyA", "Enter")
void vapr_view_key(VaprView *view, int down, const char *key, const char *code, uint32_t modifiers, int repeat);

// Answers of dialogs and <select> lists
void vapr_view_dialog_respond(VaprView *view, int dialog_id, int confirmed, const char *text);
void vapr_view_select_respond(VaprView *view, int select_id, int index);

// Runs a script in the page (find in page)
void vapr_view_run_script(VaprView *view, const char *source);

#ifdef __cplusplus
}
#endif
