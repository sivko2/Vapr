#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <QStringList>
#include <QUrl>

struct VaprView;
class BrowserEngine;

// A web page in a Vapr tab: a native child window (inside the browser window)
// that Servo draws into, placed over this item's area. QML items cannot be
// drawn above it. Mouse and keyboard input of the child window go to Servo;
// browser shortcuts (Ctrl+T, F5, ...) are handed back to QML.
class ServoView : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(int loadProgress READ loadProgress NOTIFY loadingChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(qreal zoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomFactorChanged)
    Q_PROPERTY(bool popup READ popup WRITE setPopup NOTIFY popupChanged)
    Q_PROPERTY(ServoView *popupTarget READ popupTarget WRITE setPopupTarget NOTIFY popupTargetChanged)

public:
    /*
     * Creates the item (the web view follows when the item is in a window).
     *
     * Parameters:
     * - parent_ptr: Parent item.
     */
    explicit ServoView(QQuickItem *parent_ptr = nullptr);

    /*
     * Destroys the web view and its native window.
     */
    ~ServoView() override;

    // Property getters and setters
    QUrl url() const;
    void setUrl(const QUrl &url);
    QString title() const;
    bool loading() const;
    int loadProgress() const;
    bool canGoBack() const;
    bool canGoForward() const;
    qreal zoomFactor() const;
    void setZoomFactor(qreal zoom);
    bool popup() const;
    void setPopup(bool popup);
    ServoView *popupTarget() const;
    void setPopupTarget(ServoView *target_ptr);

    // Navigation and page actions used by the browser window
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void findText(const QString &text, bool backward = false);
    Q_INVOKABLE void exitFullScreen();
    Q_INVOKABLE void respondDialog(int dialogId, bool confirmed, const QString &text = QString());
    Q_INVOKABLE void respondSelect(int selectId, int index);

    /*
     * Gives the keyboard back to the browser window when a page has it, so a
     * QML text field can be typed into.
     */
    Q_INVOKABLE void releaseKeyboard();

    /*
     * Returns: Native child window (HWND) Servo draws into, created on demand.
     */
    void *nativeWindow();

    /*
     * Returns: Size of the native window in physical pixels.
     */
    QSize physicalSize() const;

    /*
     * Returns: Device pixels per item pixel.
     */
    qreal scale() const;

    /*
     * Takes the web view Servo made for a popup that opens in this item.
     *
     * Parameters:
     * - handle_ptr: Web view of the popup.
     */
    void adopt(VaprView *handle_ptr);

    // Engine events (called by BrowserEngine on the main thread)
    void engineUrlChanged(const QString &url);
    void engineTitleChanged(const QString &title);
    void engineLoadStatus(int status);
    void engineHistoryChanged(bool canGoBack, bool canGoForward);
    void engineCursorChanged(int cursor);
    void engineFullscreenChanged(bool fullscreen);
    void engineCrashed(const QString &reason);
    void engineNewFrame();
    void engineDialog(int dialogId, int kind, const QString &message, const QString &defaultText);
    void engineSelect(int selectId, const QString &options, int selected, int x, int y);

    /*
     * Asks the browser window for a tab that shows a popup of this page.
     *
     * Returns: The view of the new tab, or null when the popup is refused.
     */
    ServoView *requestPopup();

    // Native input (called by the child window's message handler)
    void nativeMouseMove(float x, float y);
    void nativeMouseButton(bool down, int button, float x, float y);
    void nativeMouseLeave();
    void nativeWheel(double dx, double dy, float x, float y, bool lines);
    void nativeKey(bool down, const QString &key, const QString &code, quint32 modifiers, bool repeat);
    bool nativeShortcut(int key, Qt::KeyboardModifiers modifiers);
    void nativeFocus(bool focused);

signals:
    // Property change signals
    void urlChanged();
    void titleChanged();
    void loadingChanged();
    void historyChanged();
    void zoomFactorChanged();
    void popupChanged();
    void popupTargetChanged();

    // A page opens a popup: the handler creates a tab and sets popupTarget to its view
    void popupRequested();
    // A page entered or left full screen
    void fullScreenRequested(bool on);
    // A page opened alert(), confirm() or prompt() (answer with respondDialog)
    void dialogRequested(int dialogId, int kind, const QString &message, const QString &defaultText);
    // A page opened a <select> list (answer with respondSelect); x, y in item pixels
    void selectRequested(int selectId, const QStringList &options, int selected, qreal x, qreal y);
    // A browser shortcut was pressed while the page had the keyboard ("Ctrl+T")
    void shortcutPressed(const QString &sequence);
    // The page process stopped
    void crashed(const QString &reason);

protected:
    /*
     * Creates, moves or hides the native window when the item changes.
     *
     * Parameters:
     * - change: Kind of change.
     * - value: Changed value.
     */
    void itemChange(ItemChange change, const ItemChangeData &value) override;

    /*
     * Moves and resizes the native window with the item.
     *
     * Parameters:
     * - newGeometry: New geometry.
     * - oldGeometry: Previous geometry.
     */
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

    /*
     * Creates the web view once QML has set the properties.
     */
    void componentComplete() override;

    /*
     * Gives the keyboard back to the browser window when it is clicked.
     *
     * Parameters:
     * - watched_ptr: Browser window.
     * - event_ptr: Event.
     *
     * Returns: False (the event goes on).
     */
    bool eventFilter(QObject *watched_ptr, QEvent *event_ptr) override;

private:
    /*
     * Creates the native window (when the item is in a window).
     */
    void createWindow();

    /*
     * Creates the web view (unless it is a popup waiting for Servo's web view).
     */
    void createView();

    /*
     * Places the native window over the item and shows or hides it.
     */
    void syncWindow();

    /*
     * Paints the newest frame (once per event loop round).
     */
    void paintSoon();

    // Engine that runs the web views
    QPointer<BrowserEngine> m_engine_ptr;
    // Web view (null until created)
    VaprView *m_view_ptr;
    // Native child window (HWND)
    void *m_window_ptr;
    // Native window of the browser window it lives in
    void *m_parentWindow_ptr;
    // Address shown or requested
    QUrl m_url;
    // Page title
    QString m_title;
    // True while a page loads
    bool m_loading;
    // Load progress in percent
    int m_progress;
    // History state
    bool m_canGoBack;
    bool m_canGoForward;
    // Page zoom
    qreal m_zoom;
    // True for a popup: Servo provides the web view (adopt)
    bool m_popup;
    // View of the tab a popup opens in (set by QML during popupRequested)
    QPointer<ServoView> m_popupTarget;
    // Scene position and size the native window was last placed at
    QRectF m_placed;
    // True when a paint is already queued
    bool m_paintQueued;
    // True once QML has finished creating the item
    bool m_complete;
};
