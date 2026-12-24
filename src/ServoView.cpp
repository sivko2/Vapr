#include "ServoView.h"

#include "BrowserEngine.h"

#include "../engine/vapr_servo/include/vapr_servo.h"

#include <QEvent>
#include <QHash>
#include <QKeySequence>
#include <QQuickWindow>
#include <QTimer>

#include <windows.h>
#include <windowsx.h>

// Window class of the native child windows Servo draws into
static const wchar_t *const VIEW_CLASS = L"VaprServoView";

// Pixels scrolled per mouse wheel notch (120 units)
static const double WHEEL_PIXELS_PER_NOTCH = 100.0;

// Size used until the item has one (physical pixels)
static const int FALLBACK_WIDTH = 800;
static const int FALLBACK_HEIGHT = 600;

/*
 * Returns: Current keyboard modifiers in the VaprModifier format.
 */
static quint32 currentModifiers()
{
    quint32 modifiers = 0;

    if (GetKeyState(VK_SHIFT) < 0)
    {
        modifiers |= VAPR_MOD_SHIFT;
    }

    if (GetKeyState(VK_CONTROL) < 0)
    {
        modifiers |= VAPR_MOD_CONTROL;
    }

    if (GetKeyState(VK_MENU) < 0)
    {
        modifiers |= VAPR_MOD_ALT;
    }

    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0)
    {
        modifiers |= VAPR_MOD_META;
    }

    return modifiers;
}

// W3C key values of keys that produce no text, by Windows virtual key
static const QHash<WPARAM, QString> NAMED_KEYS =
{
    { VK_RETURN, QStringLiteral("Enter") }, { VK_BACK, QStringLiteral("Backspace") },
    { VK_TAB, QStringLiteral("Tab") }, { VK_ESCAPE, QStringLiteral("Escape") },
    { VK_DELETE, QStringLiteral("Delete") }, { VK_INSERT, QStringLiteral("Insert") },
    { VK_HOME, QStringLiteral("Home") }, { VK_END, QStringLiteral("End") },
    { VK_PRIOR, QStringLiteral("PageUp") }, { VK_NEXT, QStringLiteral("PageDown") },
    { VK_LEFT, QStringLiteral("ArrowLeft") }, { VK_RIGHT, QStringLiteral("ArrowRight") },
    { VK_UP, QStringLiteral("ArrowUp") }, { VK_DOWN, QStringLiteral("ArrowDown") },
    { VK_SHIFT, QStringLiteral("Shift") }, { VK_CONTROL, QStringLiteral("Control") },
    { VK_MENU, QStringLiteral("Alt") }, { VK_CAPITAL, QStringLiteral("CapsLock") }
};

// W3C codes of keys whose code differs from their key value, by Windows virtual key
static const QHash<WPARAM, QString> KEY_CODES =
{
    { VK_SPACE, QStringLiteral("Space") }, { VK_OEM_MINUS, QStringLiteral("Minus") },
    { VK_OEM_PLUS, QStringLiteral("Equal") }, { VK_OEM_COMMA, QStringLiteral("Comma") },
    { VK_OEM_PERIOD, QStringLiteral("Period") }, { VK_SHIFT, QStringLiteral("ShiftLeft") },
    { VK_CONTROL, QStringLiteral("ControlLeft") }, { VK_MENU, QStringLiteral("AltLeft") }
};

// Qt keys of the virtual keys browser shortcuts use (besides letters, digits and F keys)
static const QHash<WPARAM, int> SHORTCUT_KEYS =
{
    { VK_LEFT, Qt::Key_Left }, { VK_RIGHT, Qt::Key_Right }, { VK_TAB, Qt::Key_Tab },
    { VK_ESCAPE, Qt::Key_Escape }, { VK_OEM_PLUS, Qt::Key_Equal }, { VK_OEM_MINUS, Qt::Key_Minus },
    { VK_ADD, Qt::Key_Plus }, { VK_SUBTRACT, Qt::Key_Minus }, { VK_NUMPAD0, Qt::Key_0 }
};

// Windows cursors of Servo's named cursors (NamedCursor order: None, Default, Pointer, ...)
static const LPCWSTR CURSOR_SHAPES[] =
{
    IDC_ARROW, IDC_ARROW, IDC_HAND, IDC_ARROW, IDC_HELP, IDC_APPSTARTING, IDC_WAIT, IDC_CROSS,
    IDC_CROSS, IDC_IBEAM, IDC_IBEAM, IDC_ARROW, IDC_ARROW, IDC_SIZEALL, IDC_NO, IDC_NO,
    IDC_SIZEALL, IDC_SIZEALL, IDC_SIZEWE, IDC_SIZENS, IDC_SIZENESW, IDC_SIZENWSE, IDC_SIZENS,
    IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEWE, IDC_SIZEWE, IDC_SIZENS, IDC_SIZENESW, IDC_SIZENWSE,
    IDC_SIZEWE, IDC_SIZENS, IDC_SIZEALL, IDC_ARROW, IDC_ARROW
};

/*
 * Returns: W3C key value of a key that produces no text ("" for character keys).
 *
 * Parameters:
 * - vk: Windows virtual key code.
 */
static QString namedKey(WPARAM vk)
{
    if (vk >= VK_F1 && vk <= VK_F12)
    {
        return QStringLiteral("F%1").arg(vk - VK_F1 + 1);
    }

    return NAMED_KEYS.value(vk);
}

/*
 * Returns: W3C code of a key ("KeyA", "Digit1", "Enter", ...).
 *
 * Parameters:
 * - vk: Windows virtual key code.
 */
static QString keyCode(WPARAM vk)
{
    if (vk >= 'A' && vk <= 'Z')
    {
        return QStringLiteral("Key") + QChar(static_cast<char16_t>(vk));
    }

    if (vk >= '0' && vk <= '9')
    {
        return QStringLiteral("Digit") + QChar(static_cast<char16_t>(vk));
    }

    if (KEY_CODES.contains(vk))
    {
        return KEY_CODES.value(vk);
    }

    const QString named = namedKey(vk);

    return named.isEmpty() ? QStringLiteral("Unidentified") : named;
}

/*
 * Returns: Qt key of a virtual key (for browser shortcuts), or 0.
 *
 * Parameters:
 * - vk: Windows virtual key code.
 */
static int qtKey(WPARAM vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
    {
        return static_cast<int>(vk);
    }

    if (vk >= VK_F1 && vk <= VK_F12)
    {
        return Qt::Key_F1 + static_cast<int>(vk - VK_F1);
    }

    return SHORTCUT_KEYS.value(vk, 0);
}

/*
 * Returns: Windows cursor of a Servo cursor (VaprCallbacks.cursor_changed).
 *
 * Parameters:
 * - cursor: Servo cursor number (NamedCursor order).
 */
static HCURSOR nativeCursor(int cursor)
{
    const int count = static_cast<int>(sizeof(CURSOR_SHAPES) / sizeof(CURSOR_SHAPES[0]));
    const LPCWSTR id = cursor >= 0 && cursor < count ? CURSOR_SHAPES[cursor] : IDC_ARROW;

    return LoadCursorW(nullptr, id);
}

// Cursor shown over each native window (by window)
static QHash<HWND, HCURSOR> s_cursors;

// High half of a UTF-16 surrogate pair typed with WM_CHAR (0 when none)
static wchar_t s_highSurrogate = 0;

// Wheel notches turned with Ctrl that have not zoomed yet
static double s_zoomNotches = 0.0;

// W3C code of the last key pressed (for the WM_CHAR that follows)
static QString s_lastCode;

/*
 * Handles the messages of a native view window: input goes to Servo.
 *
 * Parameters:
 * - hwnd: Window.
 * - message: Message.
 * - wParam: Message parameter.
 * - lParam: Message parameter.
 *
 * Returns: Message result.
 */
static LRESULT CALLBACK viewWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    ServoView *view_ptr = reinterpret_cast<ServoView *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (view_ptr == nullptr)
    {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    const float x = static_cast<float>(GET_X_LPARAM(lParam));
    const float y = static_cast<float>(GET_Y_LPARAM(lParam));

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        ValidateRect(hwnd, nullptr);
        view_ptr->engineNewFrame();

        return 0;
    }

    case WM_SETCURSOR:
    {
        if (LOWORD(lParam) == HTCLIENT)
        {
            SetCursor(s_cursors.value(hwnd, LoadCursorW(nullptr, IDC_ARROW)));

            return TRUE;
        }

        break;
    }

    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT track = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&track);
        view_ptr->nativeMouseMove(x, y);

        return 0;
    }

    case WM_MOUSELEAVE:
        view_ptr->nativeMouseLeave();

        return 0;

    case WM_LBUTTONDOWN:

    case WM_MBUTTONDOWN:

    case WM_RBUTTONDOWN:
    {
        SetFocus(hwnd);
        SetCapture(hwnd);
        const int button = message == WM_LBUTTONDOWN ? VAPR_MOUSE_LEFT : (message == WM_MBUTTONDOWN ? VAPR_MOUSE_MIDDLE : VAPR_MOUSE_RIGHT);
        view_ptr->nativeMouseButton(true, button, x, y);

        return 0;
    }

    case WM_LBUTTONUP:

    case WM_MBUTTONUP:

    case WM_RBUTTONUP:
    {
        ReleaseCapture();
        const int button = message == WM_LBUTTONUP ? VAPR_MOUSE_LEFT : (message == WM_MBUTTONUP ? VAPR_MOUSE_MIDDLE : VAPR_MOUSE_RIGHT);
        view_ptr->nativeMouseButton(false, button, x, y);

        return 0;
    }

    case WM_XBUTTONDOWN:

    case WM_XBUTTONUP:
    {
        const int button = GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? VAPR_MOUSE_BACK : VAPR_MOUSE_FORWARD;
        view_ptr->nativeMouseButton(message == WM_XBUTTONDOWN, button, x, y);

        return TRUE;
    }

    case WM_MOUSEWHEEL:

    case WM_MOUSEHWHEEL:
    {
        // Wheel positions are screen coordinates; Servo expects positive values for up/left (it inverts them for the DOM)
        POINT position = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(hwnd, &position);
        const double notches = GET_WHEEL_DELTA_WPARAM(wParam) / 120.0;

        // Ctrl + wheel zooms; touch pads send many small steps, which are added up to whole notches
        if (message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0)
        {
            s_zoomNotches += notches;

            if (qAbs(s_zoomNotches) >= 1.0)
            {
                view_ptr->nativeShortcut(s_zoomNotches > 0 ? Qt::Key_Plus : Qt::Key_Minus, Qt::ControlModifier);
                s_zoomNotches = 0.0;
            }

            return 0;
        }

        const double pixels = notches * WHEEL_PIXELS_PER_NOTCH;

        if (message == WM_MOUSEWHEEL)
        {
            view_ptr->nativeWheel(0.0, pixels, static_cast<float>(position.x), static_cast<float>(position.y), false);
        }
        else
        {
            view_ptr->nativeWheel(-pixels, 0.0, static_cast<float>(position.x), static_cast<float>(position.y), false);
        }

        return 0;
    }

    case WM_SETFOCUS:
        view_ptr->nativeFocus(true);

        return 0;

    case WM_KILLFOCUS:
        view_ptr->nativeFocus(false);

        return 0;

    case WM_KEYDOWN:

    case WM_SYSKEYDOWN:
    {
        const quint32 modifiers = currentModifiers();
        const bool control = (modifiers & VAPR_MOD_CONTROL) != 0;
        const bool alt = (modifiers & VAPR_MOD_ALT) != 0;
        const bool altGr = control && alt;
        s_lastCode = keyCode(wParam);

        // Browser shortcuts (Ctrl+T, Ctrl+W, F5, Alt+Left, ...) belong to the browser window
        if (!altGr && (control || alt || (wParam >= VK_F1 && wParam <= VK_F12)))
        {
            Qt::KeyboardModifiers qtModifiers = Qt::NoModifier;

            if (control)
            {
                qtModifiers |= Qt::ControlModifier;
            }

            if (alt)
            {
                qtModifiers |= Qt::AltModifier;
            }

            if ((modifiers & VAPR_MOD_SHIFT) != 0)
            {
                qtModifiers |= Qt::ShiftModifier;
            }

            const int key = qtKey(wParam);

            if (key != 0 && view_ptr->nativeShortcut(key, qtModifiers))
            {
                return 0;
            }
        }

        const QString named = namedKey(wParam);
        const bool repeat = (lParam & (1 << 30)) != 0;

        if (!named.isEmpty())
        {
            view_ptr->nativeKey(true, named, s_lastCode, modifiers, repeat);

            return 0;
        }

        // Ctrl+letter (copy, paste, select all): WM_CHAR would only bring a control character
        if (control && !altGr && ((wParam >= 'A' && wParam <= 'Z') || (wParam >= '0' && wParam <= '9')))
        {
            const QString letter = QString(QChar(static_cast<char16_t>(wParam))).toLower();
            view_ptr->nativeKey(true, letter, s_lastCode, modifiers, repeat);
            view_ptr->nativeKey(false, letter, s_lastCode, modifiers, false);

            return 0;
        }

        break;
    }

    case WM_KEYUP:

    case WM_SYSKEYUP:
    {
        const QString named = namedKey(wParam);

        if (!named.isEmpty())
        {
            view_ptr->nativeKey(false, named, keyCode(wParam), currentModifiers(), false);

            return 0;
        }

        break;
    }

    case WM_CHAR:

    case WM_SYSCHAR:
    {
        const wchar_t unit = static_cast<wchar_t>(wParam);

        // Control characters come from keys sent above
        if (unit < 0x20 || unit == 0x7f)
        {
            return 0;
        }

        if (IS_HIGH_SURROGATE(unit))
        {
            s_highSurrogate = unit;

            return 0;
        }

        QString text;

        if (IS_LOW_SURROGATE(unit) && s_highSurrogate != 0)
        {
            text = QString::fromWCharArray(&s_highSurrogate, 1) + QString::fromWCharArray(&unit, 1);
        }
        else
        {
            text = QString::fromWCharArray(&unit, 1);
        }

        s_highSurrogate = 0;
        const quint32 modifiers = currentModifiers() & ~static_cast<quint32>(VAPR_MOD_CONTROL | VAPR_MOD_ALT);
        view_ptr->nativeKey(true, text, s_lastCode, modifiers, false);
        view_ptr->nativeKey(false, text, s_lastCode, modifiers, false);

        return 0;
    }

    default:
        break;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}

/*
 * Registers the window class of the native view windows (once).
 */
static void registerViewClass()
{
    static bool registered = false;

    if (registered)
    {
        return;
    }

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(WNDCLASSEXW);
    windowClass.style = CS_OWNDC;
    windowClass.lpfnWndProc = viewWindowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = VIEW_CLASS;
    RegisterClassExW(&windowClass);
    registered = true;
}

/*
 * Creates the item (the web view follows when the item is in a window).
 *
 * Parameters:
 * - parent_ptr: Parent item.
 */
ServoView::ServoView(QQuickItem *parent_ptr)
    : QQuickItem(parent_ptr)
    , m_engine_ptr(BrowserEngine::instance())
    , m_view_ptr(nullptr)
    , m_window_ptr(nullptr)
    , m_parentWindow_ptr(nullptr)
    , m_loading(false)
    , m_progress(0)
    , m_canGoBack(false)
    , m_canGoForward(false)
    , m_zoom(1.0)
    , m_popup(false)
    , m_paintQueued(false)
    , m_complete(false)
{
    setFlag(ItemHasContents, false);
    registerViewClass();
}

/*
 * Destroys the web view and its native window.
 */
ServoView::~ServoView()
{
    if (m_view_ptr != nullptr && m_engine_ptr)
    {
        m_engine_ptr->destroyView(this, m_view_ptr);
    }

    m_view_ptr = nullptr;

    if (m_window_ptr != nullptr)
    {
        HWND hwnd = static_cast<HWND>(m_window_ptr);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        s_cursors.remove(hwnd);
        DestroyWindow(hwnd);
    }
}

/*
 * Returns: Address shown or requested.
 */
QUrl ServoView::url() const
{
    return m_url;
}

/*
 * Loads an address.
 *
 * Parameters:
 * - url: Address.
 */
void ServoView::setUrl(const QUrl &url)
{
    if (url.isEmpty())
    {
        return;
    }

    m_url = url;
    emit urlChanged();

    if (m_view_ptr != nullptr && m_engine_ptr)
    {
        m_engine_ptr->loadView(m_view_ptr, url.toString(QUrl::FullyEncoded));
    }
    else if (m_complete)
    {
        createView();
    }
}

/*
 * Returns: Page title.
 */
QString ServoView::title() const
{
    return m_title;
}

/*
 * Returns: True while a page loads.
 */
bool ServoView::loading() const
{
    return m_loading;
}

/*
 * Returns: Load progress in percent.
 */
int ServoView::loadProgress() const
{
    return m_progress;
}

/*
 * Returns: True when there is a page to go back to.
 */
bool ServoView::canGoBack() const
{
    return m_canGoBack;
}

/*
 * Returns: True when there is a page to go forward to.
 */
bool ServoView::canGoForward() const
{
    return m_canGoForward;
}

/*
 * Returns: Page zoom.
 */
qreal ServoView::zoomFactor() const
{
    return m_zoom;
}

/*
 * Sets the page zoom.
 *
 * Parameters:
 * - zoom: Page zoom (1.0 = 100%).
 */
void ServoView::setZoomFactor(qreal zoom)
{
    if (qFuzzyCompare(zoom, m_zoom))
    {
        return;
    }

    m_zoom = zoom;

    if (m_view_ptr != nullptr)
    {
        vapr_view_set_zoom(m_view_ptr, static_cast<float>(zoom));
    }

    emit zoomFactorChanged();
}

/*
 * Returns: True for a popup (Servo provides the web view).
 */
bool ServoView::popup() const
{
    return m_popup;
}

/*
 * Marks the item as a popup (set before the item is complete).
 *
 * Parameters:
 * - popup: True for a popup.
 */
void ServoView::setPopup(bool popup)
{
    if (m_popup != popup)
    {
        m_popup = popup;
        emit popupChanged();
    }
}

/*
 * Returns: View of the tab a popup opens in.
 */
ServoView *ServoView::popupTarget() const
{
    return m_popupTarget.data();
}

/*
 * Sets the view of the tab a popup opens in (during popupRequested).
 *
 * Parameters:
 * - target_ptr: View of the new tab.
 */
void ServoView::setPopupTarget(ServoView *target_ptr)
{
    m_popupTarget = target_ptr;
    emit popupTargetChanged();
}

/*
 * Goes back in the history.
 */
void ServoView::goBack()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_go_back(m_view_ptr);
    }
}

/*
 * Goes forward in the history.
 */
void ServoView::goForward()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_go_forward(m_view_ptr);
    }
}

/*
 * Reloads the page.
 */
void ServoView::reload()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_reload(m_view_ptr);
    }
}

/*
 * Stops loading (Servo has no stop: the page is left as it is).
 */
void ServoView::stop()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_run_script(m_view_ptr, "window.stop();");
    }
}

/*
 * Finds text in the page.
 *
 * Parameters:
 * - text: Text to find (empty clears the selection).
 * - backward: True to search backwards.
 */
void ServoView::findText(const QString &text, bool backward)
{
    if (m_view_ptr == nullptr)
    {
        return;
    }

    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('"'), QStringLiteral("\\\""));
    escaped.replace(QLatin1Char('\n'), QLatin1Char(' '));
    const QString script = text.isEmpty()
        ? QStringLiteral("window.getSelection && window.getSelection().removeAllRanges();")
        : QStringLiteral("window.find && window.find(\"%1\", false, %2, true);").arg(escaped, backward ? QStringLiteral("true") : QStringLiteral("false"));
    vapr_view_run_script(m_view_ptr, script.toUtf8().constData());
}

/*
 * Leaves the full screen mode a page entered.
 */
void ServoView::exitFullScreen()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_run_script(m_view_ptr, "document.fullscreenElement && document.exitFullscreen();");
    }
}

/*
 * Answers a dialog of the page.
 *
 * Parameters:
 * - dialogId: Dialog number (dialogRequested).
 * - confirmed: True for OK, false for Cancel.
 * - text: Text typed into a prompt().
 */
void ServoView::respondDialog(int dialogId, bool confirmed, const QString &text)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_dialog_respond(m_view_ptr, dialogId, confirmed ? 1 : 0, text.toUtf8().constData());
    }
}

/*
 * Answers a <select> list of the page.
 *
 * Parameters:
 * - selectId: List number (selectRequested).
 * - index: Chosen line, or -1 when the list was closed.
 */
void ServoView::respondSelect(int selectId, int index)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_select_respond(m_view_ptr, selectId, index);
    }
}

/*
 * Returns: Native child window (HWND) Servo draws into, created on demand.
 */
void *ServoView::nativeWindow()
{
    if (m_window_ptr == nullptr)
    {
        createWindow();
    }

    return m_window_ptr;
}

/*
 * Returns: Size of the native window in physical pixels.
 */
QSize ServoView::physicalSize() const
{
    const qreal dpr = scale();
    const int w = qRound(width() * dpr);
    const int h = qRound(height() * dpr);

    return QSize(w > 0 ? w : FALLBACK_WIDTH, h > 0 ? h : FALLBACK_HEIGHT);
}

/*
 * Returns: Device pixels per item pixel.
 */
qreal ServoView::scale() const
{
    return window() != nullptr ? window()->devicePixelRatio() : 1.0;
}

/*
 * Takes the web view Servo made for a popup that opens in this item.
 *
 * Parameters:
 * - handle_ptr: Web view of the popup.
 */
void ServoView::adopt(VaprView *handle_ptr)
{
    m_view_ptr = handle_ptr;

    if (!qFuzzyCompare(m_zoom, 1.0))
    {
        vapr_view_set_zoom(m_view_ptr, static_cast<float>(m_zoom));
    }

    syncWindow();
}

/*
 * The page's address changed.
 *
 * Parameters:
 * - url: New address.
 */
void ServoView::engineUrlChanged(const QString &url)
{
    m_url = QUrl(url);
    emit urlChanged();
}

/*
 * The page's title changed.
 *
 * Parameters:
 * - title: New title.
 */
void ServoView::engineTitleChanged(const QString &title)
{
    m_title = title;
    emit titleChanged();
}

/*
 * The load status changed.
 *
 * Parameters:
 * - status: VaprLoadStatus.
 */
void ServoView::engineLoadStatus(int status)
{
    m_loading = status != VAPR_LOAD_COMPLETE;
    m_progress = status == VAPR_LOAD_STARTED ? 10 : (status == VAPR_LOAD_HEAD_PARSED ? 60 : 100);
    emit loadingChanged();
}

/*
 * The history changed.
 *
 * Parameters:
 * - canGoBack: True when there is a page to go back to.
 * - canGoForward: True when there is a page to go forward to.
 */
void ServoView::engineHistoryChanged(bool canGoBack, bool canGoForward)
{
    m_canGoBack = canGoBack;
    m_canGoForward = canGoForward;
    emit historyChanged();
}

/*
 * The page wants another mouse cursor.
 *
 * Parameters:
 * - cursor: Servo cursor number.
 */
void ServoView::engineCursorChanged(int cursor)
{
    if (m_window_ptr == nullptr)
    {
        return;
    }

    HWND hwnd = static_cast<HWND>(m_window_ptr);
    HCURSOR shape = nativeCursor(cursor);
    s_cursors.insert(hwnd, shape);
    POINT position;

    if (GetCursorPos(&position) && WindowFromPoint(position) == hwnd)
    {
        SetCursor(shape);
    }
}

/*
 * The page entered or left full screen.
 *
 * Parameters:
 * - fullscreen: True for full screen.
 */
void ServoView::engineFullscreenChanged(bool fullscreen)
{
    emit fullScreenRequested(fullscreen);
}

/*
 * The page's process stopped.
 *
 * Parameters:
 * - reason: Reason given by Servo.
 */
void ServoView::engineCrashed(const QString &reason)
{
    emit crashed(reason);
}

/*
 * A new frame is ready: it is painted once per event loop round.
 */
void ServoView::engineNewFrame()
{
    paintSoon();
}

/*
 * The page opened alert(), confirm() or prompt().
 *
 * Parameters:
 * - dialogId: Dialog number.
 * - kind: VaprDialogKind.
 * - message: Text of the page.
 * - defaultText: Default answer of a prompt().
 */
void ServoView::engineDialog(int dialogId, int kind, const QString &message, const QString &defaultText)
{
    emit dialogRequested(dialogId, kind, message, defaultText);
}

/*
 * The page opened a <select> list.
 *
 * Parameters:
 * - selectId: List number.
 * - options: One line per option.
 * - selected: Line of the selected option or -1.
 * - x: Left edge of the element in physical pixels.
 * - y: Bottom edge of the element in physical pixels.
 */
void ServoView::engineSelect(int selectId, const QString &options, int selected, int x, int y)
{
    const qreal dpr = scale();
    emit selectRequested(selectId, options.split(QLatin1Char('\n')), selected, x / dpr, y / dpr);
}

/*
 * Asks the browser window for a tab that shows a popup of this page.
 *
 * Returns: The view of the new tab, or null when the popup is refused.
 */
ServoView *ServoView::requestPopup()
{
    m_popupTarget.clear();
    emit popupRequested();
    ServoView *target_ptr = m_popupTarget.data();
    m_popupTarget.clear();

    return target_ptr;
}

/*
 * Mouse moved over the page.
 *
 * Parameters:
 * - x, y: Position in physical pixels.
 */
void ServoView::nativeMouseMove(float x, float y)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_mouse_move(m_view_ptr, x, y);
    }
}

/*
 * Mouse button pressed or released over the page.
 *
 * Parameters:
 * - down: True when pressed.
 * - button: VaprMouseButton.
 * - x, y: Position in physical pixels.
 */
void ServoView::nativeMouseButton(bool down, int button, float x, float y)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_mouse_button(m_view_ptr, down ? 1 : 0, button, x, y);
    }
}

/*
 * Mouse left the page.
 */
void ServoView::nativeMouseLeave()
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_mouse_leave(m_view_ptr);
    }
}

/*
 * Mouse wheel turned over the page.
 *
 * Parameters:
 * - dx, dy: Scroll distance (positive is left/up, the opposite of the DOM).
 * - x, y: Position in physical pixels.
 * - lines: True when the distance is in lines.
 */
void ServoView::nativeWheel(double dx, double dy, float x, float y, bool lines)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_wheel(m_view_ptr, dx, dy, x, y, lines ? 1 : 0);
    }
}

/*
 * Key pressed or released while the page has the keyboard.
 *
 * Parameters:
 * - down: True when pressed.
 * - key: W3C key value.
 * - code: W3C code.
 * - modifiers: VaprModifier flags.
 * - repeat: True for an auto-repeat.
 */
void ServoView::nativeKey(bool down, const QString &key, const QString &code, quint32 modifiers, bool repeat)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_key(m_view_ptr, down ? 1 : 0, key.toUtf8().constData(), code.toUtf8().constData(), modifiers, repeat ? 1 : 0);
    }
}

/*
 * Hands a possible browser shortcut to the browser window.
 *
 * Parameters:
 * - key: Qt key.
 * - modifiers: Qt modifiers.
 *
 * Returns: True when the browser window used it.
 */
bool ServoView::nativeShortcut(int key, Qt::KeyboardModifiers modifiers)
{
    const QString sequence = QKeySequence(static_cast<int>(modifiers) | key).toString(QKeySequence::PortableText);

    if (sequence.isEmpty())
    {
        return false;
    }

    // Answered by BrowserWindow.qml (returns through the handled flag of the engine)
    BrowserEngine::setShortcutHandled(false);
    emit shortcutPressed(sequence);

    return BrowserEngine::shortcutHandled();
}

/*
 * The page gained or lost the keyboard.
 *
 * Parameters:
 * - focused: True when it gained it.
 */
void ServoView::nativeFocus(bool focused)
{
    if (m_view_ptr != nullptr)
    {
        vapr_view_set_focus(m_view_ptr, focused ? 1 : 0);
    }
}

/*
 * Gives the keyboard back to the browser window when a page has it, so a
 * QML text field can be typed into. The page can belong to another tab.
 */
void ServoView::releaseKeyboard()
{
    if (window() == nullptr)
    {
        return;
    }

    const HWND browser = reinterpret_cast<HWND>(window()->winId());

    // An inactive window gets the keyboard from Windows when it is activated
    if (GetActiveWindow() == browser && GetFocus() != browser)
    {
        SetFocus(browser);
    }
}

/*
 * Creates, moves or hides the native window when the item changes.
 *
 * Parameters:
 * - change: Kind of change.
 * - value: Changed value.
 */
void ServoView::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);

    if (change == ItemSceneChange && value.window != nullptr)
    {
        value.window->installEventFilter(this);
        connect(value.window, &QWindow::widthChanged, this, &ServoView::syncWindow);
        connect(value.window, &QWindow::heightChanged, this, &ServoView::syncWindow);
        connect(value.window, &QWindow::visibleChanged, this, &ServoView::syncWindow);

        // Layout changes around the item (find bar, full screen) move it without a geometry change
        connect(value.window, &QQuickWindow::afterAnimating, this, [this]()
        {
            if (m_window_ptr != nullptr && QRectF(mapToScene(QPointF(0, 0)), size()) != m_placed)
            {
                syncWindow();
            }
        });
    }

    if (change == ItemVisibleHasChanged || change == ItemSceneChange)
    {
        syncWindow();
    }
}

/*
 * Moves and resizes the native window with the item.
 *
 * Parameters:
 * - newGeometry: New geometry.
 * - oldGeometry: Previous geometry.
 */
void ServoView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    syncWindow();
}

/*
 * Creates the web view once QML has set the properties.
 */
void ServoView::componentComplete()
{
    QQuickItem::componentComplete();
    m_complete = true;

    // A popup gets its web view from Servo (adopt); a tab creates its own when it has an address
    if (!m_popup && !m_url.isEmpty())
    {
        createView();
    }
}

/*
 * Gives the keyboard back to the browser window when it is clicked.
 *
 * Parameters:
 * - watched_ptr: Browser window.
 * - event_ptr: Event.
 *
 * Returns: False (the event goes on).
 */
bool ServoView::eventFilter(QObject *watched_ptr, QEvent *event_ptr)
{
    if (event_ptr->type() == QEvent::MouseButtonPress && m_window_ptr != nullptr && GetFocus() == static_cast<HWND>(m_window_ptr))
    {
        SetFocus(static_cast<HWND>(m_parentWindow_ptr));
    }

    return QQuickItem::eventFilter(watched_ptr, event_ptr);
}

/*
 * Creates the native window (when the item is in a window).
 */
void ServoView::createWindow()
{
    if (m_window_ptr != nullptr || window() == nullptr)
    {
        return;
    }

    HWND parent = reinterpret_cast<HWND>(window()->winId());
    const QSize size = physicalSize();
    const QPointF origin = mapToScene(QPointF(0, 0)) * scale();
    HWND hwnd = CreateWindowExW(0, VIEW_CLASS, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                qRound(origin.x()), qRound(origin.y()), size.width(), size.height(),
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (hwnd == nullptr)
    {
        return;
    }

    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    m_window_ptr = hwnd;
    m_parentWindow_ptr = parent;
    syncWindow();
}

/*
 * Creates the web view (unless it is a popup waiting for Servo's web view).
 */
void ServoView::createView()
{
    if (m_view_ptr != nullptr || m_popup || !m_engine_ptr || window() == nullptr)
    {
        return;
    }

    void *hwnd = nativeWindow();

    if (hwnd == nullptr)
    {
        return;
    }

    const QSize size = physicalSize();
    m_view_ptr = m_engine_ptr->createView(this, hwnd, size, scale(), m_url.toString(QUrl::FullyEncoded));
    syncWindow();
}

/*
 * Places the native window over the item and shows or hides it.
 */
void ServoView::syncWindow()
{
    if (m_window_ptr == nullptr)
    {
        return;
    }

    HWND hwnd = static_cast<HWND>(m_window_ptr);
    const bool shown = isVisible() && window() != nullptr && window()->isVisible() && width() > 0 && height() > 0;

    if (!shown)
    {
        m_placed = QRectF(mapToScene(QPointF(0, 0)), size());
        ShowWindow(hwnd, SW_HIDE);

        if (m_view_ptr != nullptr)
        {
            vapr_view_set_visible(m_view_ptr, 0);
        }

        return;
    }

    const qreal dpr = scale();
    m_placed = QRectF(mapToScene(QPointF(0, 0)), size());
    const QPointF origin = m_placed.topLeft() * dpr;
    const QSize size = physicalSize();
    SetWindowPos(hwnd, HWND_TOP, qRound(origin.x()), qRound(origin.y()), size.width(), size.height(),
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    if (m_view_ptr != nullptr)
    {
        vapr_view_set_visible(m_view_ptr, 1);
        vapr_view_resize(m_view_ptr, static_cast<uint32_t>(size.width()), static_cast<uint32_t>(size.height()));
        vapr_view_set_scale(m_view_ptr, static_cast<float>(dpr));
        paintSoon();
    }
}

/*
 * Paints the newest frame (once per event loop round).
 */
void ServoView::paintSoon()
{
    if (m_paintQueued || m_view_ptr == nullptr)
    {
        return;
    }

    m_paintQueued = true;
    QTimer::singleShot(0, this, [this]()
    {
        m_paintQueued = false;

        if (m_view_ptr != nullptr)
        {
            vapr_view_paint(m_view_ptr);
        }
    });
}
