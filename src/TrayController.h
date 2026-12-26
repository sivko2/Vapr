#pragma once

#include <QObject>

class QMenu;
class QSystemTrayIcon;
class QTimer;

// System tray icon of Vapr. After the intro, Vapr lives in the tray; the
// tray menu opens the main window, a new tab and the dialogs.
class TrayController : public QObject
{
    Q_OBJECT

public:
    /*
     * Creates the tray icon and its menu.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit TrayController(QObject *parent_ptr = nullptr);

    /*
     * Removes the tray icon.
     */
    ~TrayController() override;

    /*
     * Shows the tray icon.
     */
    Q_INVOKABLE void show();

    /*
     * Shows a notification near the system tray for two seconds.
     *
     * Parameters:
     * - title: Title.
     * - text: Message.
     */
    Q_INVOKABLE void notify(const QString &title, const QString &text);

    /*
     * Updates the tooltip.
     *
     * Parameters:
     * - text: Tooltip text.
     */
    Q_INVOKABLE void setToolTip(const QString &text);

    /*
     * Builds the menu again after the language changed.
     */
    void retranslate();

signals:
    // The main window should be shown
    void openRequested();
    // A new tab should be opened (in a new private window when none is open)
    void newSessionRequested();
    // The settings window should be shown
    void settingsRequested();
    // The help window should be shown
    void helpRequested();
    // The about dialog should be shown
    void aboutRequested();
    // The exit dialog should be shown
    void exitRequested();

private:
    // Tray icon
    QSystemTrayIcon *m_icon_ptr;
    // Context menu
    QMenu *m_menu_ptr;
    // Takes the notification back when its time is over
    QTimer *m_notification_timer_ptr;
};
