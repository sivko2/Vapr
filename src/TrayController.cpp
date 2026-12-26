#include "TrayController.h"

#include <QIcon>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>

// Icon of the tray entry
static const char *const TRAY_ICON = ":/qt/qml/Vapr/resources/icons/vapr.svg";
// Time a notification stays visible, in milliseconds
static const int NOTIFICATION_DURATION_MS = 2000;

/*
 * Creates the tray icon and its menu.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
TrayController::TrayController(QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_icon_ptr(new QSystemTrayIcon(QIcon(QString::fromLatin1(TRAY_ICON)), this))
    , m_menu_ptr(new QMenu())
    , m_notification_timer_ptr(new QTimer(this))
{
    // Windows ignores the duration given to showMessage, so the notification
    // is taken back with an empty one
    m_notification_timer_ptr->setSingleShot(true);
    m_notification_timer_ptr->setInterval(NOTIFICATION_DURATION_MS);
    connect(m_notification_timer_ptr, &QTimer::timeout, this, [this]()
    {
        m_icon_ptr->showMessage(QString(), QString(), QSystemTrayIcon::NoIcon, 0);
    });

    retranslate();
    m_icon_ptr->setContextMenu(m_menu_ptr);
    m_icon_ptr->setToolTip(QStringLiteral("Vapr - Private Browser"));

    connect(m_icon_ptr, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason)
    {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
        {
            emit openRequested();
        }
    });
}

/*
 * Removes the tray icon.
 */
TrayController::~TrayController()
{
    m_icon_ptr->hide();
    delete m_menu_ptr;
}

/*
 * Shows the tray icon.
 */
void TrayController::show()
{
    m_icon_ptr->show();
}

/*
 * Shows a notification near the system tray for two seconds.
 *
 * Parameters:
 * - title: Title.
 * - text: Message.
 */
void TrayController::notify(const QString &title, const QString &text)
{
    m_icon_ptr->showMessage(title, text, m_icon_ptr->icon(), NOTIFICATION_DURATION_MS);
    m_notification_timer_ptr->start();
}

/*
 * Updates the tooltip.
 *
 * Parameters:
 * - text: Tooltip text.
 */
void TrayController::setToolTip(const QString &text)
{
    m_icon_ptr->setToolTip(text);
}

/*
 * Builds the menu again after the language changed.
 */
void TrayController::retranslate()
{
    m_menu_ptr->clear();
    m_menu_ptr->addAction(tr("Open Vapr"), this, &TrayController::openRequested);
    m_menu_ptr->addAction(tr("New tab"), this, &TrayController::newSessionRequested);
    m_menu_ptr->addSeparator();
    m_menu_ptr->addAction(tr("Settings"), this, &TrayController::settingsRequested);
    m_menu_ptr->addAction(tr("Help"), this, &TrayController::helpRequested);
    m_menu_ptr->addAction(tr("About"), this, &TrayController::aboutRequested);
    m_menu_ptr->addSeparator();
    m_menu_ptr->addAction(tr("Exit"), this, &TrayController::exitRequested);
}
